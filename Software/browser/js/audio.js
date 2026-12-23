/*
 * Audio engine: decode a local track, draw its envelope, run the transport,
 * and synthesise a royalty-free demo loop so the editor is usable before the
 * user has picked a song.
 *
 * Web Audio can *decode* MP3/AAC/WAV/FLAC/Opus, but it cannot *encode* MP3.
 * The export path therefore keeps an MP3 source untouched and falls back to
 * 16-bit WAV for anything else; see encodeWav().
 */

export class AudioEngine {
  constructor() {
    this.ctx = null;
    this.buffer = null;
    this.source = null;
    this.playing = false;
    this.offset = 0;
    this.startedAt = 0;
    this.virtualStart = 0;
    this.virtualDuration = 120000;
    this.onEnded = null;
  }

  ensureContext() {
    if (!this.ctx) {
      const Ctx = window.AudioContext || window.webkitAudioContext;
      if (!Ctx) throw new Error('This browser has no Web Audio support.');
      this.ctx = new Ctx();
    }
    return this.ctx;
  }

  async decodeFile(file) {
    const ctx = this.ensureContext();
    const raw = await file.arrayBuffer();
    try {
      return await ctx.decodeAudioData(raw.slice(0));
    } catch {
      throw new Error(
        `The browser could not decode "${file.name}". ` +
        'Try MP3, WAV, AAC/M4A, FLAC or OGG — or convert it to MP3 first.'
      );
    }
  }

  setBuffer(buffer) {
    this.stopSource();
    this.buffer = buffer;
    this.offset = 0;
    this.playing = false;
  }

  get durationMs() {
    return this.buffer ? this.buffer.duration * 1000 : this.virtualDuration;
  }

  get positionMs() {
    if (!this.playing) return this.offset;
    if (this.buffer) {
      return Math.min(this.durationMs, this.offset + (performance.now() - this.startedAt));
    }
    return Math.min(this.durationMs, performance.now() - this.virtualStart);
  }

  async play(fromMs = this.offset) {
    const ctx = this.ensureContext();
    // A suspended context must not block the transport: autoplay policies and
    // headless audio devices can leave resume() pending. The playhead runs on
    // performance.now(); audio follows as soon as the context allows.
    if (ctx.state === 'suspended') ctx.resume().catch(() => {});
    const from = Math.max(0, Math.min(fromMs, this.durationMs - 1));
    this.stopSource();
    this.offset = from;
    this.playing = true;
    if (this.buffer) {
      const src = ctx.createBufferSource();
      src.buffer = this.buffer;
      src.connect(ctx.destination);
      src.onended = () => {
        if (this.source !== src) return;
        this.source = null;
        this.playing = false;
        this.offset = this.durationMs;
        this.onEnded?.();
      };
      this.source = src;
      this.startedAt = performance.now();
      src.start(0, from / 1000);
    } else {
      this.virtualStart = performance.now() - from;
    }
  }

  pause() {
    if (!this.playing) return;
    this.offset = this.positionMs;
    this.playing = false;
    this.stopSource();
  }

  seek(ms) {
    const to = Math.max(0, Math.min(ms, this.durationMs));
    if (this.playing) this.play(to);
    else this.offset = to;
  }

  stopSource() {
    const src = this.source;
    this.source = null;
    if (src) {
      try { src.onended = null; src.stop(); } catch { /* already stopped */ }
      try { src.disconnect(); } catch { /* already disconnected */ }
    }
  }

  /** Peak + RMS envelope, n buckets across the whole track. */
  computePeaks(n = 2600) {
    if (!this.buffer) return null;
    const channels = this.buffer.numberOfChannels;
    const total = this.buffer.length;
    const data = [];
    for (let c = 0; c < channels; c++) data.push(this.buffer.getChannelData(c));
    const peak = new Float32Array(n);
    const rms = new Float32Array(n);
    const per = total / n;

    for (let b = 0; b < n; b++) {
      const start = Math.floor(b * per);
      const end = Math.min(total, Math.floor((b + 1) * per));
      let p = 0;
      let sum = 0;
      let count = 0;
      for (let i = start; i < end; i++) {
        for (let c = 0; c < channels; c++) {
          const v = data[c][i];
          const a = v < 0 ? -v : v;
          if (a > p) p = a;
          sum += v * v;
          count++;
        }
      }
      peak[b] = Math.min(1, p);
      rms[b] = count ? Math.sqrt(sum / count) : 0;
    }
    return { peak, rms };
  }

  /* ── Demo loop ──────────────────────────────────────────────────────────── */

  /**
   * A 24-second, 120 BPM loop in A minor, synthesised sample-by-sample.
   *
   * This is deliberately not an OfflineAudioContext graph: offline rendering
   * depends on the audio thread, and in a headless/bench environment the
   * promise can sit unresolved. Plain arithmetic is deterministic, finishes
   * in a few hundred milliseconds, and needs only createBuffer().
   */
  makeDemo() {
    const ctx = this.ensureContext();
    const sr = 48000;
    const frames = sr * 24;
    const buffer = ctx.createBuffer(2, frames, sr);
    const L = buffer.getChannelData(0);
    const R = buffer.getChannelData(1);

    const bars = [
      { root: 110.00, chord: [110.00, 130.81, 164.81] }, // Am
      { root: 110.00, chord: [110.00, 130.81, 164.81] },
      { root: 87.31, chord: [87.31, 110.00, 130.81] },   // F
      { root: 87.31, chord: [87.31, 110.00, 130.81] },
      { root: 130.81, chord: [130.81, 164.81, 196.00] }, // C
      { root: 130.81, chord: [130.81, 164.81, 196.00] },
      { root: 98.00, chord: [98.00, 123.47, 146.83] },   // G
      { root: 98.00, chord: [98.00, 123.47, 146.83] },
      { root: 110.00, chord: [110.00, 130.81, 164.81] }, // Am
      { root: 87.31, chord: [87.31, 110.00, 130.81] },   // F
      { root: 130.81, chord: [130.81, 164.81, 196.00] }, // C
      { root: 98.00, chord: [98.00, 123.47, 146.83] },   // G
    ];

    const rng = mulberry32(0xEC40E5);
    let prevNoise = 0;
    let bassPhase = 0;
    let peak = 0;

    for (let i = 0; i < frames; i++) {
      const t = i / sr;
      const bar = Math.floor(t / 2);
      const bt = t - bar * 2;
      const { root, chord } = bars[bar % bars.length];
      let v = 0;

      // Pad: three detuned sines, slow attack / release inside the bar.
      const padEnv = Math.min(1, bt / 0.32) * Math.min(1, Math.max(0, (1.98 - bt) / 0.18));
      if (padEnv > 0) {
        for (let k = 0; k < 3; k++) {
          v += Math.sin(2 * Math.PI * chord[k] * t + k * 0.55) * 0.042 * padEnv;
        }
      }

      // Bass: eighth-note pulse, octave lift on the sixth eighth.
      const step = Math.min(7, Math.floor(bt / 0.25));
      const stepT = bt - step * 0.25;
      if (stepT < 0.24) {
        const f = step === 6 ? root * 2 : root;
        bassPhase += f / sr;
        const saw = 2 * (bassPhase % 1) - 1;
        v += saw * 0.115 * Math.exp(-stepT * 7) * (step % 2 ? 0.72 : 1);
      }

      // Kick every half second; pitch drops from 130 Hz to 45 Hz.
      const beatT = t - Math.floor(t / 0.5) * 0.5;
      if (beatT < 0.2) {
        const phase = 45 * beatT + (85 * (1 - Math.exp(-26 * beatT))) / 26;
        v += Math.sin(2 * Math.PI * phase) * Math.exp(-beatT * 15) * 0.42;
        v += (rng() * 2 - 1) * Math.exp(-beatT * 90) * 0.06;
      }

      // Snare on beats 2 and 4.
      const beatIndex = Math.floor(t / 0.5);
      if (beatIndex % 4 === 1 || beatIndex % 4 === 3) {
        const dt = t - beatIndex * 0.5;
        if (dt < 0.15) {
          const n = rng() * 2 - 1;
          v += n * Math.exp(-dt * 27) * 0.17;
          v += Math.sin(2 * Math.PI * 185 * dt) * Math.exp(-dt * 34) * 0.07;
        }
      }

      // Hats every sixteenth-ish; a one-sample difference is a cheap high-pass.
      const hatT = t - Math.floor(t / 0.25) * 0.25;
      if (hatT < 0.04) {
        const n = rng() * 2 - 1;
        const hp = n - prevNoise;
        prevNoise = n;
        v += hp * Math.exp(-hatT * 95) * 0.055;
      }

      // Lead arpeggio from bar 4 onward.
      if (bar >= 4) {
        const idx = Math.floor(bt / 0.5);
        const note = chord[idx % 3] * 2;
        const lt = bt - idx * 0.5;
        if (lt < 0.42) {
          const tri = 2 * Math.abs(2 * ((note * t) % 1) - 1) - 1;
          v += tri * Math.exp(-lt * 7) * 0.052;
        }
      }

      v = Math.tanh(v * 1.15) * 0.78;
      L[i] = v;
      R[i] = v;
      const a = v < 0 ? -v : v;
      if (a > peak) peak = a;
    }

    if (peak > 0.95) {
      const k = 0.95 / peak;
      for (let i = 0; i < frames; i++) {
        L[i] *= k;
        R[i] *= k;
      }
    }
    return buffer;
  }
}

function mulberry32(seed) {
  return function next() {
    seed |= 0;
    seed = (seed + 0x6D2B79F5) | 0;
    let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}

/* ── WAV encoding ─────────────────────────────────────────────────────────── */

export function encodeWav(buffer) {
  const channels = Math.min(2, buffer.numberOfChannels);
  const frames = buffer.length;
  const sampleRate = buffer.sampleRate;
  const bytes = 44 + frames * channels * 2;
  const ab = new ArrayBuffer(bytes);
  const view = new DataView(ab);
  const writeStr = (off, s) => { for (let i = 0; i < s.length; i++) view.setUint8(off + i, s.charCodeAt(i)); };

  writeStr(0, 'RIFF');
  view.setUint32(4, bytes - 8, true);
  writeStr(8, 'WAVE');
  writeStr(12, 'fmt ');
  view.setUint32(16, 16, true);
  view.setUint16(20, 1, true);
  view.setUint16(22, channels, true);
  view.setUint32(24, sampleRate, true);
  view.setUint32(28, sampleRate * channels * 2, true);
  view.setUint16(32, channels * 2, true);
  view.setUint16(34, 16, true);
  writeStr(36, 'data');
  view.setUint32(40, frames * channels * 2, true);

  const chans = [];
  for (let c = 0; c < channels; c++) chans.push(buffer.getChannelData(c));
  let off = 44;
  for (let i = 0; i < frames; i++) {
    for (let c = 0; c < channels; c++) {
      const v = Math.max(-1, Math.min(1, chans[c][i]));
      view.setInt16(off, v < 0 ? v * 0x8000 : v * 0x7fff, true);
      off += 2;
    }
  }
  return new Blob([ab], { type: 'audio/wav' });
}
