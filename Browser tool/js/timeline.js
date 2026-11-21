/*
 * Timeline: waveform, cue markers and a draggable playhead.
 *
 * The view is a [start, end] window rather than a giant scrollable canvas, so
 * long shows stay cheap: wheel zooms around the cursor, Alt/middle-drag pans,
 * double-click fits the whole track.
 */

import { formatTime } from './model.js';

const PAD = 14;

const COLORS = {
  SET: '#f0b429',
  FADE: '#fb7185',
  RAMP: '#38bdf8',
};

export class Timeline {
  constructor(canvas, {
    onSeek, onSelect, onHover,
    scrollTrack = null, scrollThumb = null, waveGain = 0.55,
  } = {}) {
    this.canvas = canvas;
    this.ctx = canvas.getContext('2d');
    this.onSeek = onSeek;
    this.onSelect = onSelect;
    this.onHover = onHover;
    this.scrollTrack = scrollTrack;
    this.scrollThumb = scrollThumb;
    this.waveGain = Math.max(0.2, Math.min(1, Number(waveGain) || 0.55));

    this.duration = 120000;
    this.peaks = null;
    this.commands = [];
    this.selectedId = null;
    this.hovered = null;
    this.playhead = 0;
    this.playing = false;
    this.view = { start: 0, end: 120000 };
    this._dpr = Math.min(2, window.devicePixelRatio || 1);
    this._drag = null;

    this._bind();
    this._bindScrollbar();
    this.resize();
  }

  setWaveGain(value) {
    this.waveGain = Math.max(0.2, Math.min(1, Number(value) || 0.55));
    this.draw();
  }

  setData({ duration, peaks, commands }) {
    const changed = Math.abs((duration ?? this.duration) - this.duration) > 1;
    this.duration = Math.max(1000, duration ?? this.duration);
    this.peaks = peaks ?? this.peaks;
    this.commands = commands ?? this.commands;
    if (changed) this.fit();
    else this._clampView();
    this.draw();
  }

  setCommands(commands) {
    this.commands = commands;
    this.draw();
  }

  setPlayhead(ms, follow = false) {
    this.playhead = Math.max(0, Math.min(ms, this.duration));
    if (follow && this.playing) {
      const span = this.view.end - this.view.start;
      if (this.playhead > this.view.end) {
        this.view.start = Math.max(0, this.playhead - span * 0.82);
        this.view.end = this.view.start + span;
        this._clampView();
      } else if (this.playhead < this.view.start) {
        this.view.start = Math.max(0, this.playhead - span * 0.18);
        this.view.end = this.view.start + span;
        this._clampView();
      }
    }
    this.draw();
  }

  setPlaying(playing) {
    this.playing = playing;
    this.draw();
  }

  setSelected(id) {
    this.selectedId = id;
    this.draw();
  }

  fit() {
    this.view = { start: 0, end: this.duration };
    this.draw();
  }

  zoom(factor, anchorMs = (this.view.start + this.view.end) / 2) {
    const span = this.view.end - this.view.start;
    let next = span / factor;
    next = Math.max(1000, Math.min(this.duration, next));
    const ratio = span ? (anchorMs - this.view.start) / span : 0.5;
    let start = anchorMs - next * ratio;
    start = Math.max(0, Math.min(this.duration - next, start));
    this.view = { start, end: start + next };
    this.draw();
  }

  pan(deltaMs) {
    const span = this.view.end - this.view.start;
    let start = this.view.start + deltaMs;
    start = Math.max(0, Math.min(this.duration - span, start));
    this.view = { start, end: start + span };
    this.draw();
  }

  resize() {
    const rect = this.canvas.getBoundingClientRect();
    const w = Math.max(320, rect.width);
    const h = Math.max(160, rect.height);
    this._dpr = Math.min(2, window.devicePixelRatio || 1);
    this.canvas.width = Math.round(w * this._dpr);
    this.canvas.height = Math.round(h * this._dpr);
    this._w = w;
    this._h = h;
    this._clampView();
    this.draw();
  }

  _bindScrollbar() {
    const track = this.scrollTrack;
    const thumb = this.scrollThumb;
    if (!track || !thumb) return;

    let drag = null;
    const end = (ev) => {
      if (!drag) return;
      drag = null;
      thumb.classList.remove('dragging');
      try { thumb.releasePointerCapture(ev.pointerId); } catch { /* ignore */ }
    };

    track.addEventListener('pointerdown', (ev) => {
      if (ev.button !== 0) return;
      ev.preventDefault();
      const rect = track.getBoundingClientRect();
      if (ev.target === thumb) {
        drag = { x: ev.clientX, start: this.view.start };
        thumb.setPointerCapture(ev.pointerId);
        thumb.classList.add('dragging');
        return;
      }
      const ratio = Math.max(0, Math.min(1, (ev.clientX - rect.left) / rect.width));
      let start = ratio * this.duration - this._span / 2;
      start = Math.max(0, Math.min(this.duration - this._span, start));
      this.view = { start, end: start + this._span };
      this.draw();
    });

    thumb.addEventListener('pointermove', (ev) => {
      if (!drag) return;
      const rect = track.getBoundingClientRect();
      const delta = ((ev.clientX - drag.x) / rect.width) * this.duration;
      let start = Math.max(0, Math.min(this.duration - this._span, drag.start + delta));
      this.view = { start, end: start + this._span };
      this.draw();
    });
    thumb.addEventListener('pointerup', end);
    thumb.addEventListener('pointercancel', end);
  }

  _updateScrollbar() {
    if (!this.scrollTrack || !this.scrollThumb) return;
    const full = this._span >= this.duration - 1;
    this.scrollTrack.classList.toggle('is-fit', full);
    if (full) return;
    const startPct = (this.view.start / this.duration) * 100;
    const widthPct = Math.min(100 - startPct, Math.max(3, (this._span / this.duration) * 100));
    this.scrollThumb.style.left = `${startPct}%`;
    this.scrollThumb.style.width = `${widthPct}%`;
  }

  _clampView() {
    const span = Math.min(this.duration, Math.max(1000, this.view.end - this.view.start));
    let start = Math.max(0, Math.min(this.view.start, this.duration - span));
    this.view = { start, end: start + span };
  }

  get _span() {
    return Math.max(1, this.view.end - this.view.start);
  }

  get _innerW() {
    return Math.max(10, this._w - PAD * 2);
  }

  _x(t) {
    return PAD + ((t - this.view.start) / this._span) * this._innerW;
  }

  _t(x) {
    return this.view.start + ((x - PAD) / this._innerW) * this._span;
  }

  /* ── Drawing ─────────────────────────────────────────────────────────────── */

  draw() {
    const ctx = this.ctx;
    const { _w: w, _h: h, _dpr: dpr } = this;
    if (!w || !h) return;
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    ctx.clearRect(0, 0, w, h);
    ctx.fillStyle = '#101419';
    ctx.fillRect(0, 0, w, h);

    const waveTop = 36;
    const waveBottom = h - 68;
    const waveH = Math.max(30, waveBottom - waveTop);
    const mid = waveTop + waveH / 2;
    const laneY = h - 38;
    const laneTop = laneY - 20;

    this._drawGrid(ctx, w, h, waveTop, waveBottom);
    this._drawWave(ctx, w, mid, waveH);
    this._drawMarkers(ctx, h, laneTop, laneY);
    this._drawPlayhead(ctx, h, laneY);
    this._updateScrollbar();
  }

  _drawGrid(ctx, w, h, waveTop, waveBottom) {
    const pxPerMs = this._innerW / this._span;
    const candidates = [100, 200, 500, 1000, 2000, 5000, 10000, 15000, 30000, 60000, 120000, 300000, 600000];
    const step = candidates.find((s) => s * pxPerMs >= 82) || candidates[candidates.length - 1];
    const minor = step / 5;
    const first = Math.ceil(this.view.start / step) * step;

    ctx.save();
    ctx.font = '500 10px "Cascadia Code", Consolas, monospace';
    ctx.textBaseline = 'middle';

    for (let t = first; t <= this.view.end + 1; t += step) {
      const x = this._x(t);
      if (x < PAD - 1 || x > w - PAD + 1) continue;

      // Minor ticks
      for (let m = 1; m < 5; m++) {
        const mt = t - step + m * minor;
        if (mt < this.view.start) continue;
        const mx = this._x(mt);
        ctx.strokeStyle = 'rgba(120,150,180,0.05)';
        ctx.beginPath();
        ctx.moveTo(mx, waveTop - 4);
        ctx.lineTo(mx, h - 6);
        ctx.stroke();
      }

      ctx.strokeStyle = 'rgba(120,150,180,0.13)';
      ctx.beginPath();
      ctx.moveTo(x, 22);
      ctx.lineTo(x, h - 6);
      ctx.stroke();

      ctx.fillStyle = 'rgba(150,175,198,0.55)';
      ctx.textAlign = 'center';
      ctx.fillText(formatTime(t, 0), x, 11);
    }
    ctx.restore();
  }

  _drawWave(ctx, w, mid, waveH) {
    if (!this.peaks) {
      ctx.save();
      ctx.strokeStyle = 'rgba(120,150,180,0.20)';
      ctx.setLineDash([5, 5]);
      ctx.beginPath();
      ctx.moveTo(PAD, mid);
      ctx.lineTo(w - PAD, mid);
      ctx.stroke();
      ctx.setLineDash([]);
      ctx.fillStyle = 'rgba(150,175,198,0.42)';
      ctx.font = '500 11px "Segoe UI", system-ui, sans-serif';
      ctx.textAlign = 'center';
      ctx.fillText('No audio loaded — drop a track here or load the demo', w / 2, mid - 16);
      ctx.restore();
      return;
    }

    const n = this.peaks.peak.length;
    // waveGain is the fraction of the lane the waveform may occupy: 1.0 means
    // +/- half the lane, so the default 0.55 reads at just over half height.
    const amp = waveH * 0.5 * this.waveGain;
    const x0 = Math.max(PAD, 0);
    const x1 = Math.min(w - PAD, w);

    // RMS body: top edge left → right, bottom edge right → left.
    ctx.beginPath();
    for (let x = x0; x <= x1; x++) {
      const t = this._t(x);
      const i = Math.max(0, Math.min(n - 1, Math.floor((t / this.duration) * n)));
      const v = this.peaks.rms[i] * amp;
      if (x === x0) ctx.moveTo(x, mid - v);
      else ctx.lineTo(x, mid - v);
    }
    for (let x = x1; x >= x0; x--) {
      const t = this._t(x);
      const i = Math.max(0, Math.min(n - 1, Math.floor((t / this.duration) * n)));
      ctx.lineTo(x, mid + this.peaks.rms[i] * amp);
    }
    ctx.closePath();
    ctx.fillStyle = 'rgba(56,189,248,0.13)';
    ctx.fill();

    // Peak outline: one vertical stroke per pixel column, lightly smoothed so
    // a drum transient reads as a peak rather than a solid wall.
    ctx.beginPath();
    for (let x = x0; x <= x1; x++) {
      const t = this._t(x);
      const i = Math.max(0, Math.min(n - 1, Math.floor((t / this.duration) * n)));
      const p0 = this.peaks.peak[Math.max(0, i - 1)];
      const p1 = this.peaks.peak[i];
      const p2 = this.peaks.peak[Math.min(n - 1, i + 1)];
      const v = (p0 * 0.2 + p1 * 0.62 + p2 * 0.18) * amp;
      ctx.moveTo(x, mid - v);
      ctx.lineTo(x, mid + v);
    }
    ctx.strokeStyle = 'rgba(96,190,225,0.62)';
    ctx.lineWidth = 1;
    ctx.stroke();

    ctx.strokeStyle = 'rgba(120,150,180,0.16)';
    ctx.beginPath();
    ctx.moveTo(PAD, mid + 0.5);
    ctx.lineTo(w - PAD, mid + 0.5);
    ctx.stroke();
  }

  _drawMarkers(ctx, h, laneTop, laneY) {
    const selected = this.commands.find((c) => c.id === this.selectedId);
    const hovered = this.commands.find((c) => c.id === this.hovered);

    for (const c of this.commands) {
      const x = this._x(c.t);
      if (x < PAD - 10 || x > this._w - PAD + 10) continue;
      const color = COLORS[c.type] || '#f0b429';
      const isSel = c.id === this.selectedId;
      const isHover = c.id === this.hovered;

      ctx.save();
      ctx.strokeStyle = color;
      ctx.globalAlpha = isSel ? 1 : isHover ? 0.95 : 0.72;
      ctx.lineWidth = isSel ? 2 : 1;
      ctx.beginPath();
      ctx.moveTo(x + 0.5, laneTop);
      ctx.lineTo(x + 0.5, laneY + 4);
      ctx.stroke();

      ctx.fillStyle = color;
      ctx.beginPath();
      if (isSel) {
        const r = 6;
        ctx.moveTo(x, laneTop - r);
        ctx.lineTo(x + r, laneTop);
        ctx.lineTo(x, laneTop + r);
        ctx.lineTo(x - r, laneTop);
      } else {
        const r = 4;
        ctx.moveTo(x, laneTop - r);
        ctx.lineTo(x + r, laneTop);
        ctx.lineTo(x, laneTop + r);
        ctx.lineTo(x - r, laneTop);
      }
      ctx.closePath();
      ctx.fill();

      if (isSel) {
        ctx.strokeStyle = '#ffffff';
        ctx.globalAlpha = 0.9;
        ctx.lineWidth = 1.2;
        ctx.stroke();
      }
      ctx.restore();
    }

    // Lane baseline
    ctx.strokeStyle = 'rgba(120,150,180,0.14)';
    ctx.beginPath();
    ctx.moveTo(PAD, laneY + 0.5);
    ctx.lineTo(this._w - PAD, laneY + 0.5);
    ctx.stroke();

    // Selection label
    const labelCmd = hovered || selected;
    if (labelCmd) {
      const x = this._x(labelCmd.t);
      const text = `${labelCmd.type}  ${formatTime(labelCmd.t, 2)}`;
      ctx.save();
      ctx.font = '600 10px "Cascadia Code", Consolas, monospace';
      const tw = ctx.measureText(text).width;
      const bw = tw + 14;
      const bx = Math.max(PAD, Math.min(this._w - PAD - bw, x - bw / 2));
      const by = laneY + 8;
      ctx.fillStyle = 'rgba(8,11,16,0.92)';
      ctx.strokeStyle = COLORS[labelCmd.type] || '#f0b429';
      ctx.lineWidth = 1;
      ctx.beginPath();
      ctx.roundRect(bx, by, bw, 17, 4);
      ctx.fill();
      ctx.stroke();
      ctx.fillStyle = '#e8eef5';
      ctx.textAlign = 'center';
      ctx.textBaseline = 'middle';
      ctx.fillText(text, bx + bw / 2, by + 9);
      ctx.restore();
    }
  }

  _drawPlayhead(ctx, h, laneY) {
    const x = this._x(this.playhead);
    if (x < PAD - 2 || x > this._w - PAD + 2) return;

    ctx.save();
    ctx.shadowColor = 'rgba(255,209,102,0.8)';
    ctx.shadowBlur = 8;
    ctx.strokeStyle = '#ffd166';
    ctx.lineWidth = 1.5;
    ctx.beginPath();
    ctx.moveTo(x, 18);
    ctx.lineTo(x, laneY + 8);
    ctx.stroke();
    ctx.shadowBlur = 0;

    ctx.fillStyle = '#ffd166';
    ctx.beginPath();
    ctx.moveTo(x - 5, 18);
    ctx.lineTo(x + 5, 18);
    ctx.lineTo(x, 25);
    ctx.closePath();
    ctx.fill();

    const text = formatTime(this.playhead, 2);
    ctx.font = '600 10px "Cascadia Code", Consolas, monospace';
    const tw = ctx.measureText(text).width + 12;
    const bx = Math.max(2, Math.min(this._w - tw - 2, x - tw / 2));
    ctx.fillStyle = 'rgba(255,209,102,0.94)';
    ctx.beginPath();
    ctx.roundRect(bx, 1, tw, 16, 4);
    ctx.fill();
    ctx.fillStyle = '#1a1408';
    ctx.textAlign = 'center';
    ctx.textBaseline = 'middle';
    ctx.fillText(text, bx + tw / 2, 9);
    ctx.restore();
  }

  /* ── Interaction ─────────────────────────────────────────────────────────── */

  _local(ev) {
    const r = this.canvas.getBoundingClientRect();
    return [ev.clientX - r.left, ev.clientY - r.top];
  }

  _markerAt(x, y) {
    if (y < this._h - 70) return null;
    let best = null;
    let bestDx = 7;
    for (const c of this.commands) {
      const dx = Math.abs(this._x(c.t) - x);
      if (dx < bestDx) {
        bestDx = dx;
        best = c;
      }
    }
    return best;
  }

  _bind() {
    this.canvas.style.touchAction = 'none';

    this.canvas.addEventListener('pointerdown', (ev) => {
      const [x, y] = this._local(ev);
      if (ev.button === 1 || ev.altKey) {
        ev.preventDefault();
        this._drag = { kind: 'pan', x, start: this.view.start, span: this._span };
        this.canvas.setPointerCapture(ev.pointerId);
        this.canvas.style.cursor = 'grabbing';
        return;
      }
      if (ev.button !== 0) return;
      const marker = this._markerAt(x, y);
      if (marker) {
        this.onSelect?.(marker);
        this.onSeek?.(marker.t);
        return;
      }
      this.canvas.setPointerCapture(ev.pointerId);
      this._drag = { kind: 'seek' };
      this.onSeek?.(Math.max(0, Math.min(this.duration, this._t(x))));
    });

    this.canvas.addEventListener('pointermove', (ev) => {
      const [x, y] = this._local(ev);
      if (this._drag?.kind === 'pan') {
        const dx = x - this._drag.x;
        let start = this._drag.start - (dx / this._innerW) * this._drag.span;
        start = Math.max(0, Math.min(this.duration - this._drag.span, start));
        this.view = { start, end: start + this._drag.span };
        this.draw();
        return;
      }
      if (this._drag?.kind === 'seek') {
        this.onSeek?.(Math.max(0, Math.min(this.duration, this._t(x))));
        return;
      }
      const marker = this._markerAt(x, y);
      if ((marker?.id || null) !== this.hovered) {
        this.hovered = marker?.id || null;
        this.onHover?.(marker || null, ev.clientX, ev.clientY);
        this.canvas.style.cursor = marker ? 'pointer' : 'crosshair';
        this.draw();
      } else if (marker) {
        this.onHover?.(marker, ev.clientX, ev.clientY);
      }
    });

    const end = (ev) => {
      this._drag = null;
      this.canvas.style.cursor = 'crosshair';
      try { this.canvas.releasePointerCapture(ev.pointerId); } catch { /* ignore */ }
    };
    this.canvas.addEventListener('pointerup', end);
    this.canvas.addEventListener('pointercancel', end);
    this.canvas.addEventListener('pointerleave', () => {
      if (this.hovered) {
        this.hovered = null;
        this.onHover?.(null);
        this.draw();
      }
    });

    this.canvas.addEventListener('wheel', (ev) => {
      ev.preventDefault();
      const [x] = this._local(ev);
      if (Math.abs(ev.deltaX) > Math.abs(ev.deltaY)) {
        this.pan((ev.deltaX / this._innerW) * this._span);
      } else if (ev.shiftKey) {
        this.pan((ev.deltaY / this._innerW) * this._span);
      } else {
        this.zoom(Math.exp(-ev.deltaY * 0.0014), this._t(x));
      }
    }, { passive: false });

    this.canvas.addEventListener('dblclick', () => this.fit());
  }
}
