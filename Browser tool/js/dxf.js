/*
 * Minimal DXF reader for the 28-zone Majora mask layout.
 *
 * Reads only CIRCLE and LWPOLYLINE entities from echoes_outline.dxf and maps
 * their CAD handles onto LED numbers using the same strip order as
 * Executable/echoes/core/majoras_loader.py. Bulges are ignored for spikes,
 * exactly as the desktop canvas does, so the browser and desktop agree.
 */

const STRIP_ORDER = [
  ['100', 'left eye'],
  ['127', 'right eye'],
  ['124', 'bottom-right spike'],
  ['123', 'far-right spike'],
  ['122', 'right spike'],
  ['121', 'upper-right spike B'],
  ['120', 'upper-right spike A'],
  ['105', 'top spike'],
  ['104', 'upper-left spike'],
  ['103', 'left spike'],
  ['102', 'far-left spike'],
  ['101', 'bottom-left spike'],
  ['106', 'lower-left  col top'],
  ['113', 'lower-right col top'],
  ['114', 'lower-right col mid'],
  ['107', 'lower-left  col mid'],
  ['108', 'lower-left  col bot'],
  ['115', 'lower-right col bot'],
  ['125', 'mid-left'],
  ['126', 'mid-right'],
  ['116', 'upper-right col bot'],
  ['109', 'upper-left  col bot'],
  ['110', 'upper-left  col mid-lo'],
  ['117', 'upper-right col mid-lo'],
  ['118', 'upper-right col mid-hi'],
  ['111', 'upper-left  col mid-hi'],
  ['112', 'upper-left  col top'],
  ['119', 'upper-right col top'],
];

// V1 (bench boards): circles 1-16, left/top spikes 17-21, right/bottom 22-26,
// eyes 27-28. V2 starts at the left eye and runs around the strip.
const ORDER_V1 = [...STRIP_ORDER.slice(12), ...STRIP_ORDER.slice(7, 12), ...STRIP_ORDER.slice(2, 7), ...STRIP_ORDER.slice(0, 2)];
const ORDER_V2 = STRIP_ORDER;

function stripMap(order) {
  const map = new Map();
  order.forEach(([handle], i) => map.set(handle, i + 1));
  return map;
}

const MAP_V1 = stripMap(ORDER_V1);
const MAP_V2 = stripMap(ORDER_V2);

function readPairs(text) {
  const lines = text.replace(/\r\n?/g, '\n').split('\n');
  const pairs = [];
  for (let i = 0; i + 1 < lines.length; i += 2) {
    const code = Number.parseInt(lines[i].trim(), 10);
    if (!Number.isFinite(code)) continue;
    pairs.push([code, lines[i + 1].trim()]);
  }
  return pairs;
}

function readEntities(pairs) {
  const entities = [];
  let cur = null;
  for (const [code, raw] of pairs) {
    if (code === 0) {
      if (cur) entities.push(cur);
      cur = { type: raw, handle: '', flags: 0, xs: [], ys: [], r: null };
      continue;
    }
    if (!cur) continue;
    if (code === 5) cur.handle = raw;
    else if (code === 70) cur.flags = Number.parseInt(raw, 10) || 0;
    else if (code === 10) cur.xs.push(Number(raw));
    else if (code === 20) cur.ys.push(Number(raw));
    else if (code === 40) cur.r = Number(raw);
  }
  if (cur) entities.push(cur);
  return entities.filter((e) => e.type === 'CIRCLE' || e.type === 'LWPOLYLINE');
}

export function parseDxf(text, hardware = 'v1') {
  const map = hardware === 'v2' ? MAP_V2 : MAP_V1;
  const entities = readEntities(readPairs(text));
  const zones = [];

  for (const e of entities) {
    const id = map.get(e.handle);
    if (!id || !e.xs.length) continue;

    if (e.type === 'CIRCLE') {
      const [cx, cy] = [e.xs[0], e.ys[0]];
      const r = e.r ?? 5;
      zones.push({
        id, handle: e.handle, type: 'circle', cx, cy, r,
        xmin: cx - r, xmax: cx + r, ymin: cy - r, ymax: cy + r,
      });
    } else {
      const points = e.xs.map((x, i) => [x, e.ys[i]]);
      const cx = points.reduce((s, p) => s + p[0], 0) / points.length;
      const cy = points.reduce((s, p) => s + p[1], 0) / points.length;
      zones.push({
        id, handle: e.handle, type: 'poly', points,
        closed: Boolean(e.flags & 1),
        cx, cy,
        xmin: Math.min(...e.xs), xmax: Math.max(...e.xs),
        ymin: Math.min(...e.ys), ymax: Math.max(...e.ys),
      });
    }
  }

  if (!zones.length) throw new Error('No LED zones found in the DXF layout.');
  zones.sort((a, b) => a.id - b.id);
  return zones;
}

export async function loadZones(url, hardware = 'v1') {
  const res = await fetch(url, { cache: 'no-cache' });
  if (!res.ok) throw new Error(`Could not load ${url} (HTTP ${res.status})`);
  return parseDxf(await res.text(), hardware);
}
