/*
 * Echoes script model — parser, serialiser and evaluator for .echoes shows.
 *
 * This is a direct port of Executable/echoes/core/script_engine.py so the
 * browser tool and the desktop editor agree on what a show means.
 *
 * Command grammar (one per line, timestamp against the audio):
 *   0:07.226  SET  150 150 0        4,11
 *   0:07.327  FADE 150 150 0 80     4,11
 *   0:13.599  RAMP 0:03 0 0 255 255 0 0 *
 *
 * LED specs are 1-based: "*", "7", "7-12", "4,11", "1-3,6,8-10".
 */

export const NUM_LEDS = 28;

/* ── Time ─────────────────────────────────────────────────────────────────── */

const TIME_RE = /^(\d+):([0-5]\d)(?:\.(\d{1,3}))?$/;

export function parseTime(text) {
  const m = TIME_RE.exec(String(text ?? '').trim());
  if (!m) return null;
  const ms = m[3] ? Number(m[3].padEnd(3, '0')) : 0;
  return (Number(m[1]) * 60 + Number(m[2])) * 1000 + ms;
}

export function formatTime(ms, digits = 2) {
  ms = Math.max(0, Math.round(ms));
  const total = Math.floor(ms / 1000);
  const clock = `${Math.floor(total / 60)}:${String(total % 60).padStart(2, '0')}`;
  if (digits <= 0) return clock;
  const frac = String(ms % 1000).padStart(3, '0').slice(0, digits);
  return `${clock}.${frac}`;
}

export function formatClock(ms) {
  return formatTime(ms, 2);
}

/* ── LED specs ────────────────────────────────────────────────────────────── */

export function parseLedSpec(text, count = NUM_LEDS) {
  const raw = String(text ?? '').trim();
  if (raw === '*') return Array.from({ length: count }, (_, i) => i + 1);
  const out = new Set();
  for (const part of raw.split(',')) {
    const piece = part.trim();
    const range = /^(\d+)-(\d+)$/.exec(piece);
    const single = /^(\d+)$/.exec(piece);
    if (range) {
      const a = Number(range[1]);
      const b = Number(range[2]);
      if (!(1 <= a && a <= b && b <= count)) return null;
      for (let n = a; n <= b; n++) out.add(n);
    } else if (single) {
      const n = Number(single[1]);
      if (!(1 <= n && n <= count)) return null;
      out.add(n);
    } else {
      return null;
    }
  }
  return out.size ? [...out].sort((a, b) => a - b) : null;
}

export function ledSpec(leds, count = NUM_LEDS) {
  const sorted = [...new Set(leds)].filter((n) => n >= 1 && n <= count).sort((a, b) => a - b);
  if (!sorted.length) return '';
  if (sorted.length === count) return '*';
  const parts = [];
  let start = sorted[0];
  let end = sorted[0];
  for (const n of sorted.slice(1)) {
    if (n === end + 1) {
      end = n;
    } else {
      parts.push(start === end ? String(start) : `${start}-${end}`);
      start = end = n;
    }
  }
  parts.push(start === end ? String(start) : `${start}-${end}`);
  return parts.join(',');
}

/* ── Commands ─────────────────────────────────────────────────────────────── */

let _uid = 0;
export const newId = () => `c${Date.now().toString(36)}${(_uid++).toString(36)}`;

export function makeSet(t, leds, [r, g, b]) {
  return { id: newId(), type: 'SET', t, leds: [...leds], r, g, b };
}
export function makeFade(t, leds, [r, g, b], pct) {
  return { id: newId(), type: 'FADE', t, leds: [...leds], r, g, b, pct };
}
export function makeRamp(t, leds, [r0, g0, b0], [r1, g1, b1], dur) {
  return {
    id: newId(), type: 'RAMP', t, leds: [...leds],
    r: r0, g: g0, b: b0, r2: r1, g2: g1, b2: b1, dur,
  };
}

export function cloneCommand(c) {
  return { ...c, leds: [...c.leds] };
}

const clamp255 = (v) => Math.max(0, Math.min(255, Math.round(Number(v) || 0)));

/* ── Project parse / serialise ────────────────────────────────────────────── */

const HEADER_RE = /^\[([^\]]+)\]\s*(.*)$/;

export function emptyProject(name = 'Untitled') {
  return {
    name,
    preamble: [],
    tracks: [{ name: 'Main', label: '', commands: [] }],
    active: 0,
  };
}

export function parseProject(text) {
  const lines = String(text ?? '').replace(/\r\n?/g, '\n').split('\n');
  const errors = [];
  const tracks = [];
  let preamble = [];
  let current = null;
  let sawHeader = false;

  for (let i = 0; i < lines.length; i++) {
    const lineNo = i + 1;
    const raw = lines[i];
    const header = HEADER_RE.exec(raw.trim());
    if (header) {
      sawHeader = true;
      current = { name: header[1].trim() || `Track ${tracks.length + 1}`, label: header[2].trim(), commands: [] };
      tracks.push(current);
      continue;
    }
    const hash = raw.indexOf('#');
    const active = (hash >= 0 ? raw.slice(0, hash) : raw).trim();
    if (!active) {
      if (!sawHeader) preamble.push(raw.trimEnd());
      continue;
    }
    if (!sawHeader) {
      // Comments before the first command are project preamble; anything else
      // starts an implicit single-track project.
      if (raw.trim().startsWith('#')) { preamble.push(raw.trimEnd()); continue; }
      current = { name: 'Main', label: '', commands: [] };
      tracks.push(current);
      sawHeader = true;
    }
    if (!current) {
      current = { name: 'Main', label: '', commands: [] };
      tracks.push(current);
      sawHeader = true;
    }

    const cmd = parseCommandLine(active, lineNo, errors);
    if (cmd) current.commands.push(cmd);
  }

  if (!tracks.length) tracks.push({ name: 'Main', label: '', commands: [] });
  for (const track of tracks) track.commands.sort((a, b) => a.t - b.t);
  return {
    name: 'Untitled',
    preamble: preamble.filter((l) => l.trim().length),
    tracks,
    active: 0,
    errors,
  };
}

function parseCommandLine(line, lineNo, errors) {
  const tokens = line.split(/\s+/);
  const t = parseTime(tokens[0]);
  if (t === null) {
    errors.push({ line: lineNo, message: `Invalid timestamp "${tokens[0]}" (expected M:SS)` });
    return null;
  }
  const type = (tokens[1] || '').toUpperCase();

  if (type === 'SET') {
    if (tokens.length < 6) {
      errors.push({ line: lineNo, message: 'SET requires: R G B LED-SPEC' });
      return null;
    }
    const rgb = tokens.slice(2, 5).map(Number);
    const leds = parseLedSpec(tokens[5]);
    if (rgb.some((v) => !Number.isInteger(v) || v < 0 || v > 255)) {
      errors.push({ line: lineNo, message: 'R G B must be integers in 0–255' });
      return null;
    }
    if (!leds) {
      errors.push({ line: lineNo, message: `Invalid LED spec "${tokens[5]}"` });
      return null;
    }
    return { id: newId(), type, t, leds, r: rgb[0], g: rgb[1], b: rgb[2] };
  }

  if (type === 'FADE') {
    if (tokens.length < 7) {
      errors.push({ line: lineNo, message: 'FADE requires: R G B PERCENT(1-99) LED-SPEC' });
      return null;
    }
    const rgb = tokens.slice(2, 5).map(Number);
    const pct = Number(tokens[5]);
    const leds = parseLedSpec(tokens[6]);
    if (rgb.some((v) => !Number.isInteger(v) || v < 0 || v > 255)) {
      errors.push({ line: lineNo, message: 'R G B must be integers in 0–255' });
      return null;
    }
    if (!Number.isInteger(pct) || pct < 1 || pct > 99) {
      errors.push({ line: lineNo, message: `PERCENT must be 1–99, got "${tokens[5]}"` });
      return null;
    }
    if (!leds) {
      errors.push({ line: lineNo, message: `Invalid LED spec "${tokens[6]}"` });
      return null;
    }
    return { id: newId(), type, t, leds, r: rgb[0], g: rgb[1], b: rgb[2], pct };
  }

  if (type === 'RAMP') {
    if (tokens.length < 10) {
      errors.push({ line: lineNo, message: 'RAMP requires: DURATION R0 G0 B0 R1 G1 B1 LED-SPEC' });
      return null;
    }
    const dur = parseTime(tokens[2]);
    const a = tokens.slice(3, 6).map(Number);
    const b = tokens.slice(6, 9).map(Number);
    const leds = parseLedSpec(tokens[9]);
    if (dur === null || dur <= 0) {
      errors.push({ line: lineNo, message: `Invalid duration "${tokens[2]}"` });
      return null;
    }
    if ([...a, ...b].some((v) => !Number.isInteger(v) || v < 0 || v > 255)) {
      errors.push({ line: lineNo, message: 'RGB values must be integers in 0–255' });
      return null;
    }
    if (!leds) {
      errors.push({ line: lineNo, message: `Invalid LED spec "${tokens[9]}"` });
      return null;
    }
    return {
      id: newId(), type, t, leds,
      r: a[0], g: a[1], b: a[2], r2: b[0], g2: b[1], b2: b[2], dur,
    };
  }

  errors.push({ line: lineNo, message: `Unknown command "${tokens[1] || ''}"` });
  return null;
}

export function commandLine(c) {
  const spec = ledSpec(c.leds);
  const ts = formatTime(c.t, 3);
  if (c.type === 'SET') return `${ts}  SET  ${c.r} ${c.g} ${c.b}  ${spec}`;
  if (c.type === 'FADE') return `${ts}  FADE  ${c.r} ${c.g} ${c.b} ${c.pct}  ${spec}`;
  return `${ts}  RAMP  ${formatTime(c.dur, 3)} ${c.r} ${c.g} ${c.b}  ${c.r2} ${c.g2} ${c.b2}  ${spec}`;
}

export function serializeProject(project) {
  const out = [];
  const stamp = new Date().toISOString().slice(0, 10);
  out.push(`# Echoes of Termina — ${project.name}`);
  out.push(`# Saved ${stamp} with Echoes Studio (browser tool)`);
  for (const line of project.preamble || []) {
    if (line.trim() && !line.startsWith('# Echoes of Termina') && !line.startsWith('# Saved ')) out.push(line);
  }
  for (const track of project.tracks) {
    out.push('');
    out.push(track.label ? `[${track.name}] ${track.label}` : `[${track.name}]`);
    for (const c of track.commands) out.push(commandLine(c));
  }
  out.push('');
  return out.join('\n');
}

export function mergeCommands(project) {
  const merged = [];
  project.tracks.forEach((track, ti) => {
    for (const c of track.commands) merged.push({ c, ti });
  });
  merged.sort((a, b) => a.c.t - b.c.t || a.ti - b.ti);
  return merged.map((x) => x.c);
}

export function serializeMerged(project) {
  const merged = mergeCommands(project);
  const names = project.tracks.map((t) => t.name).join(', ');
  const out = [
    `# Echoes of Termina — ${project.name}`,
    `# Merged from ${project.tracks.length} track${project.tracks.length === 1 ? '' : 's'}: ${names}`,
    '# This is the flat stream the mask firmware plays.',
    '',
  ];
  for (const c of merged) out.push(commandLine(c));
  out.push('');
  return out.join('\n');
}

/* ── Evaluator ────────────────────────────────────────────────────────────── */

/**
 * Replay every command at or before `t` and return Map<led, [r,g,b]>.
 * Mirrors ScriptEngine.evaluate_at(): fades are geometric and truncated.
 */
export function evaluate(commands, t) {
  const state = new Map();
  for (const c of commands) {
    if (c.t > t) break;
    if (c.type === 'SET') {
      for (const led of c.leds) state.set(led, [c.r, c.g, c.b]);
    } else if (c.type === 'FADE') {
      const dt = (t - c.t) / 1000;
      const m = Math.pow((100 - c.pct) / 100, dt);
      for (const led of c.leds) {
        state.set(led, [Math.trunc(c.r * m), Math.trunc(c.g * m), Math.trunc(c.b * m)]);
      }
    } else {
      const end = c.t + c.dur;
      let rgb;
      if (t >= end) {
        rgb = [c.r2, c.g2, c.b2];
      } else {
        const k = Math.max(0, (t - c.t) / c.dur);
        rgb = [
          Math.trunc(c.r + (c.r2 - c.r) * k),
          Math.trunc(c.g + (c.g2 - c.g) * k),
          Math.trunc(c.b + (c.b2 - c.b) * k),
        ];
      }
      for (const led of c.leds) state.set(led, rgb);
    }
  }
  return state;
}

/* ── Colours ──────────────────────────────────────────────────────────────── */

export function hexToRgb(hex) {
  const m = /^#?([0-9a-f]{6})$/i.exec(String(hex).trim());
  if (!m) return [0, 0, 0];
  const n = parseInt(m[1], 16);
  return [(n >> 16) & 255, (n >> 8) & 255, n & 255];
}

export function rgbToHex([r, g, b]) {
  return `#${[r, g, b].map((v) => clamp255(v).toString(16).padStart(2, '0')).join('')}`;
}

export function withAlpha([r, g, b], a) {
  return `rgba(${r},${g},${b},${a})`;
}
