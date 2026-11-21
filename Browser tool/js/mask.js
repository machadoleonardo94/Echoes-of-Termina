/*
 * LED canvas: the 28-zone Majora mask, drawn from the same DXF as the desktop
 * editor with the same eye-anchor alignment for the background artwork.
 *
 * Click a zone to select it; drag across zones to paint a selection; shift-click
 * to add or remove one. The mask lights up from the evaluated show state while
 * the playhead moves.
 */

const DXF_EYE_L = [0, 0];
const DXF_EYE_R = [146.33, 0.04];
const IMG_EYE_L = [321.8, 372.6];
const IMG_EYE_R = [555.8, 372.1];

export class MaskView {
  constructor(canvas, { imageUrl = 'assets/majoras.png', onSelection = null } = {}) {
    this.canvas = canvas;
    this.ctx = canvas.getContext('2d');
    this.onSelection = onSelection;
    this.zones = [];
    this.state = new Map();
    this.selection = new Set();
    this.hover = null;
    this.showLabels = true;
    this.image = null;
    this._bg = document.createElement('canvas');
    this._bgCtx = this._bg.getContext('2d');
    this._paths = new Map();
    this._fit = { scale: 1, cx: 0, cy: 0, w: 0, h: 0 };
    this._dpr = Math.min(2, window.devicePixelRatio || 1);

    this._bind();
    this.resize();

    if (imageUrl) {
      const img = new Image();
      img.onload = () => {
        this.image = img;
        this._rebuildBackground();
        this.draw();
      };
      img.src = imageUrl;
    }
  }

  setZones(zones) {
    this.zones = zones;
    this._rebuildBackground();
    this.draw();
  }

  setState(state) {
    this.state = state || new Map();
    this.draw();
  }

  setSelection(selection) {
    this.selection = selection;
    this.draw();
  }

  setLabels(visible) {
    this.showLabels = visible;
    this.draw();
  }

  resize() {
    const rect = this.canvas.getBoundingClientRect();
    const w = Math.max(120, rect.width);
    const h = Math.max(120, rect.height);
    this._dpr = Math.min(2, window.devicePixelRatio || 1);
    this.canvas.width = Math.round(w * this._dpr);
    this.canvas.height = Math.round(h * this._dpr);
    this._w = w;
    this._h = h;
    this._fit = this._computeFit(w, h);
    this._rebuildBackground();
    this.draw();
  }

  _computeFit(w, h) {
    if (!this.zones.length) return { scale: 1, cx: 0, cy: 0, w, h };
    const xs = this.zones.flatMap((z) => [z.xmin, z.xmax]);
    const ys = this.zones.flatMap((z) => [z.ymin, z.ymax]);
    const cx = (Math.min(...xs) + Math.max(...xs)) / 2;
    const cy = (Math.min(...ys) + Math.max(...ys)) / 2;
    const bw = Math.max(1, Math.max(...xs) - Math.min(...xs));
    const bh = Math.max(1, Math.max(...ys) - Math.min(...ys));
    const pad = Math.min(w, h) * 0.032;
    const scale = Math.min((w - pad * 2) / bw, (h - pad * 2) / bh);
    return { scale, cx, cy, w, h };
  }

  _toScreen(x, y) {
    const { scale, cx, cy } = this._fit;
    return [this._w / 2 + (x - cx) * scale, this._h / 2 + (y - cy) * scale];
  }

  _rebuildBackground() {
    const { _bg, _bgCtx: g, _w: w, _h: h, _dpr: dpr } = this;
    _bg.width = Math.round(w * dpr);
    _bg.height = Math.round(h * dpr);
    g.setTransform(dpr, 0, 0, dpr, 0, 0);
    g.clearRect(0, 0, w, h);

    const grad = g.createRadialGradient(w * 0.5, h * 0.45, 10, w * 0.5, h * 0.5, Math.max(w, h) * 0.72);
    grad.addColorStop(0, '#1a2029');
    grad.addColorStop(0.65, '#11151b');
    grad.addColorStop(1, '#0b0e12');
    g.fillStyle = grad;
    g.fillRect(0, 0, w, h);

    if (this.image && this.zones.length) {
      const [lx, ly] = this._toScreen(...DXF_EYE_L);
      const [rx, ry] = this._toScreen(...DXF_EYE_R);
      const screenSep = Math.hypot(rx - lx, ry - ly);
      const imgSep = Math.hypot(IMG_EYE_R[0] - IMG_EYE_L[0], IMG_EYE_R[1] - IMG_EYE_L[1]);
      if (imgSep > 0) {
        const s = screenSep / imgSep;
        const tx = lx - IMG_EYE_L[0] * s;
        const ty = ly - IMG_EYE_L[1] * s;
        g.globalAlpha = 0.88;
        g.drawImage(this.image, tx, ty, this.image.width * s, this.image.height * s);
        g.globalAlpha = 1;
      }
      // Mute the artwork so the LEDs remain the brightest thing on screen.
      g.fillStyle = 'rgba(8,11,16,0.42)';
      g.fillRect(0, 0, w, h);
    }

    g.strokeStyle = 'rgba(120,150,180,0.10)';
    g.lineWidth = 1;
    const steps = 6;
    for (let i = 1; i < steps; i++) {
      const y = (h / steps) * i;
      g.beginPath();
      g.moveTo(0, y + 0.5);
      g.lineTo(w, y + 0.5);
      g.stroke();
    }
  }

  draw() {
    const ctx = this.ctx;
    const { _w: w, _h: h, _dpr: dpr } = this;
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    ctx.clearRect(0, 0, w, h);
    if (this._bg.width) ctx.drawImage(this._bg, 0, 0, w, h);

    this._paths.clear();
    const selected = this.selection;
    const hover = this.hover;

    for (const z of this.zones) {
      const rgb = this.state.get ? this.state.get(z.id) : this.state[z.id];
      const lit = rgb && (rgb[0] + rgb[1] + rgb[2] > 0);
      const isSel = selected.has(z.id);
      const isHover = hover === z.id;
      // Selecting a whole-cue range can light every zone; printing all 28
      // badges then is noise. Show them when the selection is small or the
      // Numbers toggle is on.
      const showLabel = this.showLabels || isHover || (isSel && selected.size <= 8);

      ctx.save();
      if (z.type === 'circle') {
        const [cx, cy] = this._toScreen(z.cx, z.cy);
        const r = Math.max(3, z.r * this._fit.scale);
        const path = new Path2D();
        path.arc(cx, cy, r, 0, Math.PI * 2);
        this._paths.set(z.id, { kind: 'circle', cx, cy, r });

        if (lit) {
          ctx.shadowColor = `rgba(${rgb[0]},${rgb[1]},${rgb[2]},0.9)`;
          ctx.shadowBlur = 16;
          ctx.fillStyle = `rgba(${rgb[0]},${rgb[1]},${rgb[2]},0.92)`;
          ctx.fill(path);
          ctx.shadowBlur = 0;
          ctx.strokeStyle = `rgba(255,255,255,0.55)`;
          ctx.lineWidth = 1;
          ctx.stroke(path);
        } else {
          ctx.fillStyle = 'rgba(26,34,45,0.52)';
          ctx.fill(path);
          ctx.strokeStyle = 'rgba(118,148,178,0.34)';
          ctx.lineWidth = 1;
          ctx.stroke(path);
        }

        if (isSel) {
          ctx.strokeStyle = '#ffd166';
          ctx.lineWidth = 2;
          ctx.beginPath();
          ctx.arc(cx, cy, r + 4, 0, Math.PI * 2);
          ctx.stroke();
        } else if (isHover) {
          ctx.strokeStyle = 'rgba(255,255,255,0.55)';
          ctx.lineWidth = 1.5;
          ctx.beginPath();
          ctx.arc(cx, cy, r + 3, 0, Math.PI * 2);
          ctx.stroke();
        }

        if (showLabel) this._label(z.id, cx, cy + r + 9, rgb, isSel);
      } else {
        const pts = z.points.map(([x, y]) => this._toScreen(x, y));
        const path = new Path2D();
        pts.forEach(([x, y], i) => (i ? path.lineTo(x, y) : path.moveTo(x, y)));
        if (z.closed) path.closePath();
        this._paths.set(z.id, { kind: 'poly', pts });

        if (lit) {
          ctx.shadowColor = `rgba(${rgb[0]},${rgb[1]},${rgb[2]},0.8)`;
          ctx.shadowBlur = 14;
          ctx.fillStyle = `rgba(${rgb[0]},${rgb[1]},${rgb[2]},0.42)`;
          ctx.fill(path);
          ctx.shadowBlur = 0;
          ctx.strokeStyle = `rgba(${rgb[0]},${rgb[1]},${rgb[2]},1)`;
          ctx.lineWidth = 2;
          ctx.stroke(path);
        } else {
          ctx.fillStyle = 'rgba(26,34,45,0.42)';
          ctx.fill(path);
          ctx.strokeStyle = 'rgba(118,148,178,0.32)';
          ctx.lineWidth = 1;
          ctx.stroke(path);
        }

        if (isSel) {
          ctx.strokeStyle = '#ffd166';
          ctx.lineWidth = 2.5;
          ctx.stroke(path);
        } else if (isHover) {
          ctx.strokeStyle = 'rgba(255,255,255,0.55)';
          ctx.lineWidth = 1.5;
          ctx.stroke(path);
        }

        if (showLabel) {
          const [cx, cy] = this._toScreen(z.cx, z.cy);
          this._label(z.id, cx, cy, rgb, isSel);
        }
      }
      ctx.restore();
    }
  }

  _label(id, x, y, rgb, selected) {
    const ctx = this.ctx;
    const lit = rgb && (rgb[0] + rgb[1] + rgb[2] > 0);
    const text = String(id);
    ctx.save();
    ctx.font = '600 9px "Cascadia Code", Consolas, monospace';
    const w = ctx.measureText(text).width + 8;
    ctx.fillStyle = selected ? 'rgba(60,45,10,0.9)' : 'rgba(0,0,0,0.58)';
    ctx.beginPath();
    ctx.roundRect(x - w / 2, y - 7, w, 13, 3);
    ctx.fill();
    ctx.fillStyle = selected ? '#ffd166' : lit ? 'rgba(255,255,255,0.92)' : 'rgba(150,175,198,0.72)';
    ctx.textAlign = 'center';
    ctx.textBaseline = 'middle';
    ctx.fillText(text, x, y + 0.5);
    ctx.restore();
  }

  _hit(x, y) {
    for (const z of this.zones) {
      const p = this._paths.get(z.id);
      if (!p) continue;
      if (p.kind === 'circle') {
        if (Math.hypot(x - p.cx, y - p.cy) <= p.r + 4) return z.id;
      } else if (pointInPoly(x, y, p.pts)) {
        return z.id;
      }
    }
    return null;
  }

  _local(ev) {
    const r = this.canvas.getBoundingClientRect();
    return [ev.clientX - r.left, ev.clientY - r.top];
  }

  _apply(id, mode) {
    if (id == null) {
      if (mode === 'replace' && this.selection.size) {
        this.selection.clear();
        this.onSelection?.(this.selection);
        this.draw();
      }
      return;
    }
    if (mode === 'remove') this.selection.delete(id);
    else this.selection.add(id);
    this.onSelection?.(this.selection);
    this.draw();
  }

  _bind() {
    this.canvas.style.touchAction = 'none';
    this.canvas.addEventListener('pointerdown', (ev) => {
      if (ev.button !== 0) return;
      ev.preventDefault();
      this.canvas.setPointerCapture(ev.pointerId);
      const [x, y] = this._local(ev);
      const hit = this._hit(x, y);
      this._down = { x, y, hit, moved: false };
      if (hit == null) {
        this._mode = 'replace';
        this._apply(null, 'replace');
        return;
      }
      if (ev.shiftKey || ev.metaKey || ev.ctrlKey) this._mode = this.selection.has(hit) ? 'remove' : 'add';
      else this._mode = this.selection.has(hit) ? 'remove' : 'add';
      this._apply(hit, this._mode);
    });

    this.canvas.addEventListener('pointermove', (ev) => {
      const [x, y] = this._local(ev);
      if (this._down) {
        if (!this._down.moved && Math.hypot(x - this._down.x, y - this._down.y) > 4) this._down.moved = true;
        if (this._down.moved) {
          const hit = this._hit(x, y);
          if (hit != null && this._mode !== 'replace') this._apply(hit, this._mode === 'remove' ? 'remove' : 'add');
        }
        return;
      }
      const hit = this._hit(x, y);
      if (hit !== this.hover) {
        this.hover = hit;
        this.canvas.style.cursor = hit ? 'pointer' : 'default';
        this.draw();
      }
    });

    const up = (ev) => {
      if (this._down) {
        this._down = null;
        try { this.canvas.releasePointerCapture(ev.pointerId); } catch { /* already released */ }
      }
    };
    this.canvas.addEventListener('pointerup', up);
    this.canvas.addEventListener('pointercancel', up);
    this.canvas.addEventListener('pointerleave', () => {
      if (this.hover != null) {
        this.hover = null;
        this.draw();
      }
    });
  }
}

function pointInPoly(x, y, pts) {
  let inside = false;
  for (let i = 0, j = pts.length - 1; i < pts.length; j = i++) {
    const [xi, yi] = pts[i];
    const [xj, yj] = pts[j];
    if ((yi > y) !== (yj > y) && x < ((xj - xi) * (y - yi)) / (yj - yi) + xi) inside = !inside;
  }
  return inside;
}
