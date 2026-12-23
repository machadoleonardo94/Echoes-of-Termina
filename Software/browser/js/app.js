/*
 * Echoes Studio — browser prototype of the desktop lightshow editor.
 *
 * What is wired here:
 *   - load/decode an audio track (Web Audio) and draw its envelope
 *   - 28-zone mask on the same DXF + artwork as the PySide6 editor
 *   - SET / FADE / RAMP authoring, multi-track projects, merged export
 *   - .echoes parse/serialise round-trip, undo/redo, WAV fallback export
 *   - release firmware fetch + SHA-256 verification
 *
 * What is deliberately not wired: device discovery, Wi-Fi upload and USB
 * flashing. README.md explains why those are an architecture decision rather
 * than a missing function call.
 */

import {
  NUM_LEDS, emptyProject, parseProject, serializeProject, serializeMerged,
  mergeCommands, evaluate, parseTime, formatTime, parseLedSpec, ledSpec,
  hexToRgb, rgbToHex, makeSet, makeFade, makeRamp, newId,
} from './model.js';
import { loadZones } from './dxf.js';
import { MaskView } from './mask.js';
import { Timeline } from './timeline.js';
import { AudioEngine, encodeWav } from './audio.js';

const $ = (sel, root = document) => root.querySelector(sel);
const $$ = (sel, root = document) => [...root.querySelectorAll(sel)];
const range = (a, b) => Array.from({ length: b - a + 1 }, (_, i) => a + i);

const SWATCHES = ['#ff7a1a', '#ffd166', '#2ee6ff', '#7cf29a', '#fb7185', '#b45cff', '#ffffff', '#000000'];
const AUDIO_EXTS = new Set(['.mp3', '.aac', '.m4a', '.wav', '.flac']);

const prefs = {
  get(key, fallback) {
    try {
      const value = localStorage.getItem(key);
      return value === null ? fallback : value;
    } catch {
      return fallback;
    }
  },
  set(key, value) {
    try { localStorage.setItem(key, String(value)); } catch { /* file:// or private mode */ }
  },
};

const S = {
  project: emptyProject(),
  audio: new AudioEngine(),
  audioFile: null,
  audioName: '',
  peaks: null,
  duration: 120000,
  zones: [],
  selection: new Set(),
  selectedId: null,
  draftType: 'SET',
  playhead: 0,
  playing: false,
  follow: true,
  dirty: false,
  history: [],
  future: [],
  fwManifest: null,
};

let mask;
let timeline;
let toastTimer = 0;

/* ── Boot ─────────────────────────────────────────────────────────────────── */

async function init() {
  bindChrome();
  buildSwatches();

  mask = new MaskView($('#maskCanvas'), {
    imageUrl: 'assets/majoras.png',
    onSelection: (selection) => {
      S.selection = selection;
      syncSelectionUI();
    },
  });

  const savedWave = Math.max(20, Math.min(100, Number(prefs.get('echoes.waveGain', 55)) || 55));
  $('#waveGain').value = String(savedWave);

  timeline = new Timeline($('#timeline'), {
    onSeek: (ms) => seek(ms),
    onSelect: (cmd) => selectCommand(cmd.id),
    onHover: () => {},
    scrollTrack: $('#timelineScroll'),
    scrollThumb: $('#timelineThumb'),
    waveGain: savedWave / 100,
  });

  bindCueColourPicker();
  mask.setLabels(false);
  try {
    S.zones = await loadZones('assets/echoes_outline.dxf');
    mask.setZones(S.zones);
  } catch (err) {
    toast(err.message, 'error', 6000);
  }

  const ro = new ResizeObserver(() => {
    mask?.resize();
    timeline?.resize();
  });
  ro.observe($('.mask-stage'));
  ro.observe($('.timeline-card'));

  loadInspectorFromDraft();
  renderAll();
  initCueSplitter();
  syncPlayButton();

  if (new URLSearchParams(location.search).has('demo')) {
    await loadDemo();
  }

  // Small debug surface for the bench: lets a CDP/manual session address a
  // zone by number without duplicating the canvas transform.
  window.echoesStudio = {
    state: S,
    mask,
    timeline,
    zoneScreen(id) {
      const zone = S.zones.find((z) => z.id === id);
      if (!zone) return null;
      const [x, y] = mask._toScreen(zone.cx, zone.cy);
      const r = mask.canvas.getBoundingClientRect();
      return [r.left + x, r.top + y];
    },
  };

  requestAnimationFrame(loop);
}

/* ── Chrome / global controls ─────────────────────────────────────────────── */

function bindChrome() {
  $('#projectName').addEventListener('input', (e) => {
    S.project.name = e.target.value;
    markDirty();
  });
  $('#projectName').addEventListener('blur', (e) => {
    if (!e.target.value.trim()) {
      S.project.name = 'Untitled';
      e.target.value = 'Untitled';
    }
    updateTitle();
  });

  $('#btnOpenAudio').addEventListener('click', () => $('#fileAudio').click());
  $('#btnPickAudio').addEventListener('click', () => $('#fileAudio').click());
  $('#btnOpenScript').addEventListener('click', () => $('#fileScript').click());
  $('#fileAudio').addEventListener('change', (e) => {
    const file = e.target.files?.[0];
    if (file) loadAudio(file);
    e.target.value = '';
  });
  $('#fileScript').addEventListener('change', (e) => {
    const file = e.target.files?.[0];
    if (file) loadScript(file);
    e.target.value = '';
  });

  $('#btnDemo').addEventListener('click', loadDemo);
  $('#btnSave').addEventListener('click', saveProject);
  $('#btnExport').addEventListener('click', () => $('#exportDialog').showModal());
  $('#btnFirmware').addEventListener('click', openFirmware);
  $('#btnFirmware2').addEventListener('click', openFirmware);
  $('#btnHelp').addEventListener('click', () => $('#helpDialog').showModal());
  $('#btnHelpClose').addEventListener('click', () => $('#helpDialog').close());
  $('#btnFwClose').addEventListener('click', () => $('#firmwareDialog').close());

  $('#btnPlay').addEventListener('click', togglePlay);
  $('#btnStop').addEventListener('click', stop);
  $('#btnFollow').addEventListener('click', () => {
    S.follow = !S.follow;
    $('#btnFollow').classList.toggle('on', S.follow);
  });
  $('#btnFit').addEventListener('click', () => timeline.fit());
  $('#btnZoomIn').addEventListener('click', () => timeline.zoom(1.45, S.playhead));
  $('#btnZoomOut').addEventListener('click', () => timeline.zoom(1 / 1.45, S.playhead));
  $('#waveGain').addEventListener('input', (e) => {
    const value = Number(e.target.value);
    timeline?.setWaveGain(value / 100);
    prefs.set('echoes.waveGain', value);
  });

  $('#btnSelectAll').addEventListener('click', () => setSelection(range(1, NUM_LEDS)));
  $('#btnSelectNone').addEventListener('click', () => setSelection([]));
  $('#btnLabels').addEventListener('click', () => {
    const on = !$('#btnLabels').classList.contains('on');
    $('#btnLabels').classList.toggle('on', on);
    mask.setLabels(on);
  });

  $('#typeTabs').addEventListener('click', (e) => {
    const btn = e.target.closest('.seg');
    if (btn) setType(btn.dataset.type);
  });

  $('#btnTimeNow').addEventListener('click', () => {
    $('#fieldTime').value = formatTime(S.playhead, 3);
  });
  $('#btnDurOne').addEventListener('click', () => {
    $('#fieldDuration').value = formatTime(1000, 3);
  });
  $('#btnDurFour').addEventListener('click', () => {
    $('#fieldDuration').value = formatTime(4000, 3);
  });
  $('#btnUseSelection').addEventListener('click', () => {
    $('#fieldSpec').value = S.selection.size ? ledSpec([...S.selection]) : '*';
    syncSelectionUI();
  });

  $('#btnAdd').addEventListener('click', addCue);
  $('#btnApply').addEventListener('click', applyCue);
  $('#btnDelete').addEventListener('click', () => deleteCue());
  $('#btnClearTrack').addEventListener('click', clearTrack);

  $('#colorA').addEventListener('input', () => updateColorUI());
  $('#colorB').addEventListener('input', () => updateColorUI());

  $('#exportDialog').addEventListener('click', (e) => {
    if (e.target === e.currentTarget) e.currentTarget.close();
  });
  $('#firmwareDialog').addEventListener('click', (e) => {
    if (e.target === e.currentTarget) e.currentTarget.close();
  });
  $('#helpDialog').addEventListener('click', (e) => {
    if (e.target === e.currentTarget) e.currentTarget.close();
  });

  $('#expProject').addEventListener('click', () => {
    $('#exportDialog').close();
    saveProject();
  });
  $('#expMerged').addEventListener('click', () => {
    $('#exportDialog').close();
    saveMerged();
  });
  $('#expAudio').addEventListener('click', () => {
    $('#exportDialog').close();
    saveAudio();
  });
  $('#expFolder').addEventListener('click', () => {
    $('#exportDialog').close();
    exportFolder();
  });
  $('#btnExportFolder').addEventListener('click', exportFolder);
  $('#btnSaveMerged').addEventListener('click', saveMerged);

  $('#fwFile').addEventListener('change', verifyLocalFirmware);

  document.addEventListener('keydown', onKey);
  window.addEventListener('beforeunload', (e) => {
    if (!S.dirty) return;
    e.preventDefault();
    e.returnValue = '';
  });

  bindDrop();
}

function bindDrop() {
  const overlay = $('#dropOverlay');
  let depth = 0;
  window.addEventListener('dragenter', (e) => {
    if (![...e.dataTransfer.types].includes('Files')) return;
    e.preventDefault();
    depth++;
    overlay.hidden = false;
  });
  window.addEventListener('dragover', (e) => {
    if ([...e.dataTransfer.types].includes('Files')) e.preventDefault();
  });
  window.addEventListener('dragleave', (e) => {
    if (!depth) return;
    depth = Math.max(0, depth - 1);
    if (!depth) overlay.hidden = true;
  });
  window.addEventListener('drop', (e) => {
    e.preventDefault();
    depth = 0;
    overlay.hidden = true;
    const file = e.dataTransfer.files?.[0];
    if (!file) return;
    const name = file.name.toLowerCase();
    if (name.endsWith('.echoes') || name.endsWith('.txt')) loadScript(file);
    else loadAudio(file);
  });
}

function initCueSplitter() {
  const splitter = $('#cueSplitter');
  const center = $('.center-col');
  const cues = $('.cues-card');
  if (!splitter || !center || !cues) return;

  const apply = (height) => {
    const max = Math.max(180, center.clientHeight - 240);
    const value = Math.max(180, Math.min(max, Number(height) || 300));
    center.style.setProperty('--cues-h', `${value}px`);
    return value;
  };

  apply(Number(prefs.get('echoes.cuesHeight', 300)));

  let drag = null;
  splitter.addEventListener('pointerdown', (ev) => {
    if (ev.button !== 0) return;
    ev.preventDefault();
    drag = { y: ev.clientY, h: cues.getBoundingClientRect().height };
    splitter.setPointerCapture(ev.pointerId);
    splitter.classList.add('dragging');
  });
  splitter.addEventListener('pointermove', (ev) => {
    if (!drag) return;
    apply(drag.h - (ev.clientY - drag.y));
  });
  const end = (ev) => {
    if (!drag) return;
    drag = null;
    splitter.classList.remove('dragging');
    try { splitter.releasePointerCapture(ev.pointerId); } catch { /* ignore */ }
    const current = parseFloat(getComputedStyle(center).getPropertyValue('--cues-h')) || 300;
    prefs.set('echoes.cuesHeight', current);
  };
  splitter.addEventListener('pointerup', end);
  splitter.addEventListener('pointercancel', end);

  window.addEventListener('resize', () => {
    const current = parseFloat(getComputedStyle(center).getPropertyValue('--cues-h')) || 300;
    apply(current);
  });
}

function bindCueColourPicker() {
  const picker = $('#cueColorPicker');
  const list = $('#cueList');
  if (!picker || !list) return;

  list.addEventListener('dblclick', (ev) => {
    const chip = ev.target.closest('.cue-chip');
    if (!chip) return;
    const row = chip.closest('.cue-row');
    const cue = findCommand(row?.dataset.id);
    if (!cue) return;
    ev.preventDefault();
    ev.stopPropagation();

    // Capture the anchor before selecting: selectCommand re-renders the list.
    const rect = chip.getBoundingClientRect();
    const slot = chip.dataset.slot === 'b' && cue.type === 'RAMP' ? 'b' : 'a';

    if (S.selectedId !== cue.id) selectCommand(cue.id, { seekTo: false });

    picker.value = rgbToHex(slot === 'b' ? [cue.r2, cue.g2, cue.b2] : [cue.r, cue.g, cue.b]);
    picker.dataset.id = cue.id;
    picker.dataset.slot = slot;

    // The native picker anchors to the input; park it next to the chip so it
    // does not open in the top-left corner of the page.
    picker.style.left = `${Math.max(8, rect.left)}px`;
    picker.style.top = `${Math.min(window.innerHeight - 8, rect.bottom + 4)}px`;

    if (typeof picker.showPicker === 'function') {
      try {
        picker.showPicker();
        return;
      } catch { /* fall through to click() */ }
    }
    picker.click();
  });

  picker.addEventListener('change', () => {
    const cue = findCommand(picker.dataset.id);
    if (!cue) return;
    const [r, g, b] = hexToRgb(picker.value);
    const slot = picker.dataset.slot === 'b' && cue.type === 'RAMP' ? 'b' : 'a';
    commit(() => {
      if (slot === 'b') {
        cue.r2 = r; cue.g2 = g; cue.b2 = b;
      } else {
        cue.r = r; cue.g = g; cue.b = b;
      }
    });
    if (S.selectedId === cue.id) {
      loadInspectorFromCommand(cue);
      renderAll();
    }
    toast('Cue colour updated', 'ok');
  });
}

/* ── Palette ──────────────────────────────────────────────────────────────── */

function buildSwatches() {
  const wrap = $('#swatches');
  wrap.innerHTML = '';
  for (const hex of SWATCHES) {
    const b = document.createElement('button');
    b.className = 'swatch';
    b.style.background = hex;
    b.title = `${hex} — click sets A, shift-click sets B`;
    b.addEventListener('click', (e) => {
      if (e.shiftKey) setColor('B', hex);
      else setColor('A', hex);
    });
    wrap.appendChild(b);
  }
  updateColorUI();
}

function setColor(which, hex) {
  if (which === 'A') $('#colorA').value = hex;
  else $('#colorB').value = hex;
  updateColorUI();
}

function updateColorUI() {
  const a = $('#colorA').value;
  const b = $('#colorB').value;
  $('#dotA').style.background = a;
  $('#dotB').style.background = b;
  $('#hexA').textContent = a;
  $('#hexB').textContent = b;
  $$('.swatch').forEach((el, i) => {
    el.classList.toggle('sel-a', SWATCHES[i] === a);
    el.classList.toggle('sel-b', SWATCHES[i] === b);
  });
}

/* ── Project / render ─────────────────────────────────────────────────────── */

function activeTrack() {
  return S.project.tracks[S.project.active] ?? S.project.tracks[0];
}

function allCommands() {
  return mergeCommands(S.project);
}

function slug() {
  const s = (S.project.name || 'echoes')
    .toLowerCase()
    .replace(/[^a-z0-9]+/g, '-')
    .replace(/^-+|-+$/g, '');
  return s || 'echoes';
}

function syncDuration() {
  const last = allCommands().reduce((m, c) => Math.max(m, c.t + (c.type === 'RAMP' ? c.dur : 0)), 0);
  S.duration = S.audio.buffer ? S.audio.durationMs : Math.max(120000, last + 5000);
  S.audio.virtualDuration = S.duration;
  if (S.playhead > S.duration) S.playhead = S.duration;
  $('#timeTotal').textContent = formatTime(S.duration, 2);
  return S.duration;
}

function renderAll() {
  const nameInput = $('#projectName');
  if (document.activeElement !== nameInput) nameInput.value = S.project.name;
  syncDuration();
  renderTracks();
  renderCueList();
  renderInspectorState();
  updateStats();
  syncSelectionUI();

  const cmds = activeTrack().commands;
  if (Math.abs(timeline.duration - S.duration) > 1) {
    timeline.setData({ duration: S.duration, peaks: S.peaks, commands: cmds });
  } else {
    timeline.setCommands(cmds);
  }
  timeline.setSelected(S.selectedId);
  timeline.setPlayhead(S.playhead);
  updateVisuals();
  updateTitle();
}

function renderTracks() {
  const wrap = $('#trackTabs');
  wrap.innerHTML = '';
  S.project.tracks.forEach((track, i) => {
    const tab = document.createElement('button');
    tab.className = `track-tab${i === S.project.active ? ' on' : ''}`;
    tab.title = track.label ? `${track.label} — double-click to rename` : 'Double-click to rename';
    const name = document.createElement('span');
    name.textContent = track.name;
    tab.appendChild(name);

    if (i === S.project.active && S.project.tracks.length > 1) {
      const x = document.createElement('span');
      x.className = 'tab-x';
      x.textContent = '×';
      x.title = 'Delete this track';
      x.addEventListener('click', (e) => {
        e.stopPropagation();
        deleteTrack(i);
      });
      tab.appendChild(x);
    }

    tab.addEventListener('click', () => {
      if (S.project.active === i) return;
      S.project.active = i;
      S.selectedId = null;
      loadInspectorFromDraft();
      renderAll();
      timeline.setCommands(activeTrack().commands);
    });
    tab.addEventListener('dblclick', (e) => {
      e.preventDefault();
      renameTrack(i);
    });
    wrap.appendChild(tab);
  });

  const add = document.createElement('button');
  add.className = 'track-add';
  add.textContent = '+';
  add.title = 'Add a track';
  add.addEventListener('click', addTrack);
  wrap.appendChild(add);

  const active = wrap.querySelector('.track-tab.on');
  active?.scrollIntoView({ block: 'nearest', inline: 'nearest' });
}

function renderCueList() {
  const list = $('#cueList');
  const cmds = activeTrack().commands;
  list.innerHTML = '';
  $('#cueCount').textContent = String(cmds.length);

  if (!cmds.length) {
    const empty = document.createElement('div');
    empty.className = 'cue-empty';
    empty.innerHTML = 'No cues in this track yet.<br>Select zones, pick a type, and add one.';
    list.appendChild(empty);
    return;
  }

  // A dense two-column grid: row-major so adjacent cues stay next to each
  // other, and more cues fit in the same vertical space.
  for (const c of cmds) list.appendChild(makeCueRow(c));

  const selected = list.querySelector('.cue-row.sel');
  if (selected) {
    const row = selected.getBoundingClientRect();
    const box = list.getBoundingClientRect();
    if (row.top < box.top) list.scrollTop -= box.top - row.top;
    else if (row.bottom > box.bottom) list.scrollTop += row.bottom - box.bottom;
  }
}

function makeCueRow(c) {
  const row = document.createElement('div');
  row.className = `cue-row${c.id === S.selectedId ? ' sel' : ''}`;
  row.dataset.id = c.id;

  const time = document.createElement('span');
  time.className = 'cue-time';
  time.textContent = formatTime(c.t, 2);

  const type = document.createElement('span');
  type.className = `cue-type ${c.type}`;
  type.textContent = c.type;

  const colors = document.createElement('span');
  colors.className = 'cue-colors';

  const chipA = document.createElement('button');
  chipA.type = 'button';
  chipA.className = 'cue-chip';
  chipA.dataset.slot = 'a';
  chipA.style.background = rgbToHex([c.r, c.g, c.b]);
  chipA.title = 'Double-click to change colour A';
  colors.appendChild(chipA);

  if (c.type === 'RAMP') {
    const chipB = document.createElement('button');
    chipB.type = 'button';
    chipB.className = 'cue-chip';
    chipB.dataset.slot = 'b';
    chipB.style.background = rgbToHex([c.r2, c.g2, c.b2]);
    chipB.title = 'Double-click to change target colour B';
    colors.appendChild(chipB);
  }

  const main = document.createElement('span');
  main.className = 'cue-main';
  const spec = document.createElement('span');
  spec.className = 'cue-spec';
  spec.textContent = ledSpec(c.leds);
  main.appendChild(spec);

  const effect = document.createElement('span');
  effect.className = 'cue-effect';
  effect.textContent = c.type === 'RAMP'
    ? formatTime(c.dur, 2)
    : c.type === 'FADE'
      ? `${c.pct}%/s`
      : '—';

  const count = document.createElement('span');
  count.className = 'cue-count';
  count.textContent = String(c.leds.length);
  count.title = `${c.leds.length} LED${c.leds.length === 1 ? '' : 's'}`;

  const del = document.createElement('button');
  del.className = 'cue-del';
  del.textContent = '×';
  del.title = 'Delete cue';
  del.addEventListener('click', (e) => {
    e.stopPropagation();
    deleteCue(c.id);
  });

  row.append(time, type, colors, main, effect, count, del);
  row.addEventListener('click', (ev) => {
    // A colour chip is a double-click target; selecting on the first click
    // would rebuild the list before the browser can emit dblclick.
    if (ev.target.closest('.cue-chip')) return;
    selectCommand(c.id);
  });
  return row;
}

function renderInspectorState() {
  const sel = findCommand(S.selectedId);
  $('#inspectorTitle').textContent = sel ? 'Edit cue' : 'New cue';
  $('#inspectorTag').textContent = sel ? `${sel.type} · ${formatTime(sel.t, 2)}` : 'at playhead';
  $('#btnApply').disabled = !sel;
  $('#btnDelete').disabled = !sel;
  $('#btnAdd').textContent = 'Add cue at playhead';
  $('#rowDuration').hidden = S.draftType !== 'RAMP';
  $('#rowPct').hidden = S.draftType !== 'FADE';
  $$('#typeTabs .seg').forEach((b) => {
    const on = b.dataset.type === S.draftType;
    b.classList.toggle('on', on);
    b.setAttribute('aria-selected', String(on));
  });
  $('#inspectorHint').textContent = sel
    ? 'Apply writes the form back to this cue; changing type rewrites it.'
    : 'Pick zones on the mask, choose a type, then add. Empty LEDs targets all 28.';
}

function updateStats() {
  $('#statDuration').textContent = formatTime(S.duration, 2);
  $('#statCues').textContent = String(S.project.tracks.reduce((n, t) => n + t.commands.length, 0));
  $('#statAudio').textContent = S.audioName || 'none';
  $('#statAudio').title = S.audioName || 'No track loaded';
  $('#statTracks').textContent = `${S.project.tracks.length} track${S.project.tracks.length === 1 ? '' : 's'}`;
  $('#audioBadge').textContent = S.audioName || 'NO AUDIO';
  $('#audioBadge').classList.toggle('loaded', Boolean(S.audio.buffer));
  $('#audioBadge').title = S.audioName || 'No audio loaded';
  $('#startBar').hidden = Boolean(S.audio.buffer);
}

function updateVisuals() {
  const state = evaluate(allCommands(), S.playhead);
  mask.setState(state);
  $('#timeNow').textContent = formatTime(S.playhead, 2);
  let lit = 0;
  for (const c of state.values()) {
    if (c[0] + c[1] + c[2] > 0) lit++;
  }
  $('#statLit').textContent = lit ? String(lit) : '—';
}

function updateTitle() {
  document.title = `${S.project.name || 'Untitled'} — Echoes Studio`;
  $('#dirtyDot').hidden = !S.dirty;
}

function syncSelectionUI() {
  const n = S.selection.size;
  const spec = n && n < NUM_LEDS ? ledSpec([...S.selection]) : '*';
  $('#selectionLabel').textContent = n === 0 || n === NUM_LEDS ? 'All LEDs' : spec;
  $('#selectionLabel').title = n === 0 ? 'Empty selection targets all 28 LEDs' : `${n} zone${n === 1 ? '' : 's'}`;
  const field = $('#fieldSpec');
  if (!S.selectedId && document.activeElement !== field) field.value = spec;
  $('#specHint').textContent = n === 0
    ? 'Empty selection targets all 28 LEDs.'
    : n === NUM_LEDS
      ? 'All 28 LEDs selected.'
      : `${n} zone${n === 1 ? '' : 's'} selected — ${spec}.`;
}

function setSelection(ids) {
  S.selection = new Set(ids);
  mask.setSelection(S.selection);
  syncSelectionUI();
}

/* ── Inspector ────────────────────────────────────────────────────────────── */

function findCommand(id) {
  if (!id) return null;
  for (const track of S.project.tracks) {
    const c = track.commands.find((x) => x.id === id);
    if (c) return c;
  }
  return null;
}

function setType(type) {
  S.draftType = type;
  renderInspectorState();
}

function loadInspectorFromCommand(c) {
  S.draftType = c.type;
  $('#fieldTime').value = formatTime(c.t, 3);
  $('#fieldDuration').value = formatTime(c.type === 'RAMP' ? c.dur : 1000, 3);
  $('#fieldPct').value = String(c.type === 'FADE' ? c.pct : 50);
  $('#fieldSpec').value = ledSpec(c.leds);
  $('#colorA').value = rgbToHex([c.r, c.g, c.b]);
  if (c.type === 'RAMP') $('#colorB').value = rgbToHex([c.r2, c.g2, c.b2]);
  updateColorUI();
  renderInspectorState();
}

function loadInspectorFromDraft() {
  $('#fieldTime').value = formatTime(S.playhead, 3);
  $('#fieldDuration').value = formatTime(1000, 3);
  $('#fieldPct').value = '50';
  $('#fieldSpec').value = S.selection.size ? ledSpec([...S.selection]) : '*';
  renderInspectorState();
}

function readForm() {
  const specText = $('#fieldSpec').value.trim();
  let leds = null;
  if (!specText) leds = range(1, NUM_LEDS);
  else leds = parseLedSpec(specText);
  if (!leds) return { error: 'LED spec must be *, 7, 7-12 or a list such as 4,11.', field: '#fieldSpec' };

  const timeText = $('#fieldTime').value.trim();
  const t = timeText ? parseTime(timeText) : S.selectedId ? null : S.playhead;
  if (t === null || t === undefined) return { error: 'Time must look like 0:07.226.', field: '#fieldTime' };

  const type = S.draftType;
  const a = hexToRgb($('#colorA').value);
  const b = hexToRgb($('#colorB').value);
  const out = { type, t, leds, a, b };

  if (type === 'RAMP') {
    const dur = parseTime($('#fieldDuration').value.trim());
    if (dur === null || dur <= 0) return { error: 'Duration must be positive, e.g. 0:01.500.', field: '#fieldDuration' };
    out.dur = dur;
  }
  if (type === 'FADE') {
    const pct = Number($('#fieldPct').value);
    if (!Number.isInteger(pct) || pct < 1 || pct > 99) return { error: 'Decay must be a whole number from 1 to 99.', field: '#fieldPct' };
    out.pct = pct;
  }
  return out;
}

function buildCommand(id = newId()) {
  const f = readForm();
  if (f.error) return f;
  let cmd;
  if (f.type === 'SET') cmd = makeSet(f.t, f.leds, f.a);
  else if (f.type === 'FADE') cmd = makeFade(f.t, f.leds, f.a, f.pct);
  else cmd = makeRamp(f.t, f.leds, f.a, f.b, f.dur);
  cmd.id = id;
  return cmd;
}

function addCue() {
  const cmd = buildCommand();
  if (cmd.error) {
    toast(cmd.error, 'error');
    $(cmd.field)?.classList.add('invalid');
    return;
  }
  $('.invalid')?.classList.remove('invalid');
  const track = activeTrack();
  commit(() => {
    track.commands.push(cmd);
    track.commands.sort((a, b) => a.t - b.t);
  });
  S.selectedId = cmd.id;
  S.playhead = cmd.t;
  loadInspectorFromCommand(cmd);
  seek(cmd.t);
  renderAll();
  toast(`${cmd.type} added at ${formatTime(cmd.t, 2)}`, 'ok');
}

function applyCue() {
  const current = findCommand(S.selectedId);
  if (!current) return;
  const next = buildCommand(current.id);
  if (next.error) {
    toast(next.error, 'error');
    $(next.field)?.classList.add('invalid');
    return;
  }
  $('.invalid')?.classList.remove('invalid');
  const track = S.project.tracks.find((t) => t.commands.some((c) => c.id === current.id));
  commit(() => {
    const idx = track.commands.findIndex((c) => c.id === current.id);
    track.commands[idx] = next;
    track.commands.sort((a, b) => a.t - b.t);
  });
  S.playhead = next.t;
  loadInspectorFromCommand(next);
  seek(next.t);
  renderAll();
  toast('Cue updated', 'ok');
}

function deleteCue(id = S.selectedId) {
  if (!id) return;
  const track = S.project.tracks.find((t) => t.commands.some((c) => c.id === id));
  if (!track) return;
  commit(() => {
    track.commands = track.commands.filter((c) => c.id !== id);
  });
  if (S.selectedId === id) {
    S.selectedId = null;
    loadInspectorFromDraft();
    renderAll();
  }
  toast('Cue deleted');
}

function clearTrack() {
  const track = activeTrack();
  if (!track.commands.length) return;
  if (!confirm(`Remove all ${track.commands.length} cues from "${track.name}"?`)) return;
  commit(() => { track.commands = []; });
  S.selectedId = null;
  loadInspectorFromDraft();
  renderAll();
}

function selectCommand(id, { seekTo = true } = {}) {
  const c = findCommand(id);
  if (!c) return;
  S.selectedId = id;
  S.selection = new Set(c.leds);
  mask.setSelection(S.selection);
  loadInspectorFromCommand(c);
  renderAll();
  if (seekTo) seek(c.t);
}

/* ── Tracks ───────────────────────────────────────────────────────────────── */

function addTrack() {
  let n = S.project.tracks.length + 1;
  const names = new Set(S.project.tracks.map((t) => t.name));
  while (names.has(`Track ${n}`)) n++;
  commit(() => {
    S.project.tracks.push({ name: `Track ${n}`, label: '', commands: [] });
    S.project.active = S.project.tracks.length - 1;
  });
  S.selectedId = null;
  loadInspectorFromDraft();
  renderAll();
  toast(`Added Track ${n}`);
}

function renameTrack(index) {
  const track = S.project.tracks[index];
  if (!track) return;
  const name = prompt('Track name', track.name);
  if (name === null) return;
  const clean = name.trim();
  if (!clean) return;
  commit(() => { track.name = clean; });
  renderAll();
}

function deleteTrack(index) {
  const track = S.project.tracks[index];
  if (!track) return;
  if (S.project.tracks.length === 1) {
    toast('A project needs at least one track.', 'error');
    return;
  }
  if (!confirm(`Delete "${track.name}" and its ${track.commands.length} cues?`)) return;
  commit(() => {
    S.project.tracks.splice(index, 1);
    S.project.active = Math.max(0, Math.min(index, S.project.tracks.length - 1));
  });
  S.selectedId = null;
  loadInspectorFromDraft();
  renderAll();
}

/* ── Transport ────────────────────────────────────────────────────────────── */

async function togglePlay() {
  if (S.playing) pause();
  else await play();
}

async function play() {
  if (S.playhead >= S.duration - 2) seek(0);
  try {
    await S.audio.play(S.playhead);
  } catch (err) {
    toast(err.message || String(err), 'error');
    return;
  }
  S.playing = true;
  syncPlayButton();
  timeline.setPlaying(true);
}

function pause() {
  S.playhead = Math.min(S.duration, S.audio.positionMs);
  S.audio.pause();
  S.playing = false;
  syncPlayButton();
  timeline.setPlaying(false);
  timeline.setPlayhead(S.playhead);
  updateVisuals();
}

function stop() {
  pause();
  seek(0);
}

function seek(ms) {
  S.playhead = Math.max(0, Math.min(ms, S.duration));
  if (S.playing) S.audio.seek(S.playhead);
  timeline.setPlayhead(S.playhead);
  updateVisuals();
  if (!S.selectedId && document.activeElement !== $('#fieldTime')) {
    $('#fieldTime').value = formatTime(S.playhead, 3);
  }
}

function syncPlayButton() {
  $('.icon-play').hidden = S.playing;
  $('.icon-pause').hidden = !S.playing;
  $('#btnPlay').setAttribute('aria-label', S.playing ? 'Pause' : 'Play');
}

function loop() {
  if (S.playing) {
    const pos = S.audio.positionMs;
    if (pos >= S.duration - 1) {
      S.playhead = S.duration;
      pause();
      S.playhead = S.duration;
      timeline.setPlayhead(S.duration);
      updateVisuals();
    } else {
      S.playhead = pos;
      timeline.setPlayhead(pos, S.follow);
      updateVisuals();
    }
  }
  requestAnimationFrame(loop);
}

/* ── Audio loading ────────────────────────────────────────────────────────── */

async function loadAudio(file) {
  const badge = $('#audioBadge');
  badge.textContent = 'DECODING…';
  badge.classList.remove('loaded');
  try {
    const buffer = await S.audio.decodeFile(file);
    const wasPlaying = S.playing;
    if (wasPlaying) pause();
    S.audio.setBuffer(buffer);
    S.audioFile = file;
    S.audioName = file.name;
    S.peaks = S.audio.computePeaks(3200);
    S.playhead = 0;
    S.audio.seek(0);
    syncDuration();
    timeline.setData({ duration: S.duration, peaks: S.peaks, commands: activeTrack().commands });
    timeline.fit();
    renderAll();
    toast(`Loaded ${file.name} · ${formatTime(S.duration, 2)}`, 'ok');
  } catch (err) {
    toast(err.message || String(err), 'error', 7000);
    badge.textContent = S.audioName || 'NO AUDIO';
    badge.classList.toggle('loaded', Boolean(S.audio.buffer));
  }
}

async function loadDemo() {
  const badge = $('#audioBadge');
  badge.textContent = 'RENDERING…';
  badge.classList.remove('loaded');
  try {
    const buffer = await S.audio.makeDemo();
    if (S.playing) pause();
    S.audio.setBuffer(buffer);
    S.audioFile = null;
    S.audioName = 'Majora — demo loop';
    S.peaks = S.audio.computePeaks(3200);
    S.project = emptyProject('Majora — demo loop');
    buildDemoShow(S.project.tracks[0]);
    S.selectedId = null;
    S.playhead = 0;
    S.audio.seek(0);
    S.history = [];
    S.future = [];
    S.dirty = false;
    loadInspectorFromDraft();
    syncDuration();
    timeline.setData({ duration: S.duration, peaks: S.peaks, commands: activeTrack().commands });
    timeline.fit();
    renderAll();
    toast('Demo loaded — 24 s, 120 BPM', 'ok');
  } catch (err) {
    toast(err.message || String(err), 'error', 7000);
    badge.textContent = S.audioName || 'NO AUDIO';
    badge.classList.toggle('loaded', Boolean(S.audio.buffer));
  }
}

function buildDemoShow(track) {
  const palette = ['#b45cff', '#ff7a1a', '#2ee6ff', '#ffd166', '#7cf29a', '#ff4d6d'];
  const all = range(1, NUM_LEDS);
  const circles = range(1, 16);
  const eyes = [27, 28];
  const spikes = range(17, 26);
  const add = (t, type, leds, a, b, dur, pct) => {
    const rgb = hexToRgb(a);
    if (type === 'SET') track.commands.push(makeSet(t, leds, rgb));
    else if (type === 'FADE') track.commands.push(makeFade(t, leds, rgb, pct));
    else track.commands.push(makeRamp(t, leds, rgb, hexToRgb(b), dur));
  };

  add(0, 'SET', all, '#000000');
  add(0, 'SET', eyes, palette[1]);
  add(0, 'SET', circles, palette[2]);
  add(400, 'RAMP', eyes, palette[1], palette[3], 1200);
  add(700, 'SET', spikes, palette[0]);
  add(900, 'RAMP', circles, palette[2], palette[5], 900);

  for (let bar = 0; bar < 12; bar++) {
    const t = bar * 2000 + 120;
    const c1 = palette[bar % palette.length];
    const c2 = palette[(bar + 2) % palette.length];
    add(t, 'RAMP', circles, c1, c2, 1400);
    add(t + 180, 'SET', eyes, c2);
    add(t + 460, 'SET', spikes, c1);
    add(t + 980, 'FADE', eyes, c2, null, null, 62);
    add(t + 1180, 'FADE', spikes, c1, null, null, 76);
    if (bar >= 4) add(t + 1500, 'SET', [17, 18, 19, 20, 21, 22, 23, 24, 25, 26], c2);
    if (bar >= 8) add(t + 740, 'RAMP', all, c1, '#ffffff', 380);
  }
  add(22000, 'RAMP', all, '#ffffff', '#000000', 2000);
  track.commands.sort((a, b) => a.t - b.t);
}

/* ── Scripts ──────────────────────────────────────────────────────────────── */

async function loadScript(file) {
  try {
    const text = await file.text();
    const parsed = parseProject(text);
    const project = {
      name: file.name.replace(/\.echoes$/i, ''),
      preamble: parsed.preamble,
      tracks: parsed.tracks,
      active: 0,
    };
    if (!project.tracks.length) project.tracks.push({ name: 'Main', label: '', commands: [] });
    S.project = project;
    S.selectedId = null;
    S.playhead = 0;
    S.history = [];
    S.future = [];
    S.dirty = false;
    loadInspectorFromDraft();
    syncDuration();
    timeline.setData({ duration: S.duration, peaks: S.peaks, commands: activeTrack().commands });
    timeline.fit();
    renderAll();
    if (parsed.errors.length) {
      toast(`Loaded with ${parsed.errors.length} issue${parsed.errors.length === 1 ? '' : 's'} — see console.`, 'error', 6000);
      console.warn('Echoes parse issues:', parsed.errors);
    } else {
      toast(`Loaded ${file.name}`, 'ok');
    }
  } catch (err) {
    toast(`Could not read ${file.name}: ${err.message}`, 'error');
  }
}

/* ── Save / export ────────────────────────────────────────────────────────── */

function download(name, blob) {
  const a = document.createElement('a');
  a.href = URL.createObjectURL(blob);
  a.download = name;
  document.body.appendChild(a);
  a.click();
  a.remove();
  setTimeout(() => URL.revokeObjectURL(a.href), 2000);
}

function saveProject() {
  const text = serializeProject(S.project);
  download(`${slug()}.echoes`, new Blob([text], { type: 'text/plain;charset=utf-8' }));
  S.dirty = false;
  $('#dirtyDot').hidden = true;
  toast('Project saved', 'ok');
}

function saveMerged() {
  const text = serializeMerged(S.project);
  download(`${slug}-mask.echoes`, new Blob([text], { type: 'text/plain;charset=utf-8' }));
  toast('Merged show saved', 'ok');
}

function audioPayload() {
  if (!S.audio.buffer) return null;
  if (S.audioFile) {
    const ext = (S.audioFile.name.match(/\.[^.]+$/) || [''])[0].toLowerCase();
    if (AUDIO_EXTS.has(ext)) return { name: `song${ext}`, blob: S.audioFile };
  }
  return { name: 'song.wav', blob: encodeWav(S.audio.buffer) };
}

function saveAudio() {
  const payload = audioPayload();
  if (!payload) {
    toast('No audio loaded.', 'error');
    return;
  }
  download(payload.name, payload.blob);
  toast(`Audio saved as ${payload.name}`, 'ok');
}

async function exportFolder() {
  const payload = audioPayload();
  const writes = [
    ['project.echoes', new Blob([serializeProject(S.project)], { type: 'text/plain' })],
    ['mask.echoes', new Blob([serializeMerged(S.project)], { type: 'text/plain' })],
  ];
  if (payload) writes.push([payload.name, payload.blob]);

  if (!window.showDirectoryPicker) {
    for (const [name, blob] of writes) download(name, blob);
    toast('Folder picker unavailable — downloaded the files instead.', 'error', 5000);
    return;
  }

  try {
    const root = await window.showDirectoryPicker({ mode: 'readwrite' });
    const dir = await root.getDirectoryHandle(slug(), { create: true });
    for (const [name, blob] of writes) {
      const handle = await dir.getFileHandle(name, { create: true });
      const stream = await handle.createWritable();
      await stream.write(blob);
      await stream.close();
    }
    toast(`Wrote ${writes.length} files to /${slug()}/`, 'ok', 5000);
  } catch (err) {
    if (err?.name === 'AbortError') return;
    toast(`Export failed: ${err.message || err}`, 'error');
  }
}

/* ── Firmware ─────────────────────────────────────────────────────────────── */

const FW_LABELS = {
  'echoes-v1': 'Echoes V1 · bench',
  'echoes-v1-n4': 'Echoes V1 · 4 MB dev',
  'echoes-v2': 'Echoes V2 · target',
};

// TODO(firmware, planned — not implemented in this prototype):
// /dist is reserved for executable release files; compiled firmware images will
// live under /firmware/<version>/<board>.bin with a latest.json manifest.
// The final panel will offer two entry points:
//   1. Choose a local .bin (works offline; verified by SHA-256)
//   2. Fetch the current image from the project's GitHub release page
// The device-side path will stage the app-only image to /firmware.bin through
// the existing portal (/api/stage-firmware + /api/reboot) and let
// updatefromSD() apply it at boot. This code still reads the older
// dist/v0.8.0-pre layout so the current prototype remains testable.
async function openFirmware() {
  const dialog = $('#firmwareDialog');
  if (!dialog.open) dialog.showModal();
  if (S.fwManifest) return;

  const list = $('#fwList');
  list.replaceChildren();
  const loading = document.createElement('p');
  loading.className = 'micro';
  loading.textContent = 'Loading release manifest…';
  list.appendChild(loading);

  try {
    const base = new URL('../dist/v0.8.0-pre/', location.href);
    const res = await fetch(new URL('SHA256SUMS.txt', base), { cache: 'no-cache' });
    if (!res.ok) throw new Error(`HTTP ${res.status}`);
    const text = await res.text();
    const rows = text.split('\n').map((line) => line.trim()).filter(Boolean).map((line) => {
      const m = /^([0-9a-f]{64})\s+(.+)$/i.exec(line);
      return m ? { hash: m[1].toLowerCase(), path: m[2] } : null;
    }).filter((r) => r && r.path.includes('firmware/') && r.path.endsWith('.bin'));

    if (!rows.length) throw new Error('No firmware images in the manifest.');
    S.fwManifest = { base, rows };
    renderFirmwareRows();
  } catch (err) {
    list.replaceChildren();
    const msg = document.createElement('p');
    msg.className = 'micro';
    msg.innerHTML = 'Release files were not found next to this tool. Serve the repository root, or verify a local image below.<br><br>';
    const detail = document.createElement('code');
    detail.textContent = String(err.message || err);
    msg.appendChild(detail);
    list.appendChild(msg);
  }
}

function renderFirmwareRows() {
  const list = $('#fwList');
  list.replaceChildren();
  const { base, rows } = S.fwManifest;

  for (const row of rows) {
    const env = row.path.split('/')[1] || row.path;
    const name = FW_LABELS[env] || env;
    const url = new URL(row.path, base);

    const el = document.createElement('div');
    el.className = 'fw-row';

    const info = document.createElement('div');
    info.className = 'fw-name';
    const b = document.createElement('b');
    b.textContent = name;
    const p = document.createElement('span');
    p.textContent = row.path;
    info.append(b, p);

    const size = document.createElement('span');
    size.className = 'fw-size';
    size.textContent = '—';

    const sha = document.createElement('span');
    sha.className = 'fw-sha';
    sha.textContent = `${row.hash.slice(0, 10)}…`;
    sha.title = row.hash;

    const btn = document.createElement('button');
    btn.className = 'btn ghost small';
    btn.textContent = 'Download + verify';
    btn.addEventListener('click', async () => {
      btn.disabled = true;
      btn.textContent = 'Verifying…';
      try {
        const res = await fetch(url, { cache: 'no-cache' });
        if (!res.ok) throw new Error(`HTTP ${res.status}`);
        const buf = await res.arrayBuffer();
        const digest = await sha256(buf);
        if (digest !== row.hash) throw new Error(`SHA-256 mismatch (got ${digest.slice(0, 12)}…)`);
        download(`echoes-${env}-${row.hash.slice(0, 8)}.bin`, new Blob([buf], { type: 'application/octet-stream' }));
        toast(`${name}: verified ${row.hash.slice(0, 12)}…`, 'ok');
      } catch (err) {
        toast(`${name}: ${err.message || err}`, 'error', 7000);
      } finally {
        btn.disabled = false;
        btn.textContent = 'Download + verify';
      }
    });

    el.append(info, size, sha, btn);
    list.appendChild(el);

    fetch(url, { method: 'HEAD' }).then((r) => {
      const len = r.headers.get('content-length');
      if (len) size.textContent = formatBytes(Number(len));
    }).catch(() => {});
  }
}

async function verifyLocalFirmware() {
  const file = $('#fwFile').files?.[0];
  const out = $('#fwHash');
  if (!file) return;
  try {
    const buf = await file.arrayBuffer();
    const digest = await sha256(buf);
    const match = S.fwManifest?.rows.find((r) => r.hash === digest);
    out.hidden = false;
    out.textContent = `${file.name}\n${formatBytes(buf.byteLength)}\nSHA-256 ${digest}\n${match ? `matches ${match.path}` : 'not in this release manifest'}`;
  } catch (err) {
    out.hidden = false;
    out.textContent = String(err.message || err);
  }
}

async function sha256(buf) {
  if (!globalThis.crypto?.subtle) {
    throw new Error('SHA-256 needs a secure context — open this over http://localhost or https://.');
  }
  const digest = await crypto.subtle.digest('SHA-256', buf);
  return [...new Uint8Array(digest)].map((b) => b.toString(16).padStart(2, '0')).join('');
}

function formatBytes(n) {
  if (!Number.isFinite(n)) return '—';
  if (n < 1024) return `${n} B`;
  if (n < 1024 * 1024) return `${(n / 1024).toFixed(1)} KB`;
  return `${(n / 1024 / 1024).toFixed(2)} MB`;
}

/* ── Undo / history ───────────────────────────────────────────────────────── */

function commit(mutator) {
  const before = JSON.stringify(S.project);
  mutator();
  S.history.push(before);
  if (S.history.length > 80) S.history.shift();
  S.future.length = 0;
  markDirty();
  renderAll();
}

function undo() {
  if (!S.history.length) {
    toast('Nothing to undo');
    return;
  }
  S.future.push(JSON.stringify(S.project));
  applySnapshot(S.history.pop());
  toast('Undo');
}

function redo() {
  if (!S.future.length) {
    toast('Nothing to redo');
    return;
  }
  S.history.push(JSON.stringify(S.project));
  applySnapshot(S.future.pop());
  toast('Redo');
}

function applySnapshot(text) {
  try {
    const p = JSON.parse(text);
    if (!p?.tracks?.length) return;
    S.project = p;
    S.project.active = Math.max(0, Math.min(S.project.active || 0, S.project.tracks.length - 1));
    S.selectedId = null;
    S.playhead = Math.min(S.playhead, S.duration);
    loadInspectorFromDraft();
    renderAll();
    markDirty();
  } catch (err) {
    console.warn('Could not restore snapshot', err);
  }
}

function markDirty() {
  S.dirty = true;
  $('#dirtyDot').hidden = false;
  updateTitle();
}

/* ── Keyboard ─────────────────────────────────────────────────────────────── */

function onKey(e) {
  const inField = e.target.closest?.('input, textarea, select, [contenteditable]');
  if (inField) return;
  if (document.querySelector('dialog[open]')) return;

  if (e.code === 'Space') {
    e.preventDefault();
    togglePlay();
  } else if (e.key === 'ArrowLeft' || e.key === 'ArrowRight') {
    e.preventDefault();
    const step = e.shiftKey ? 5000 : 1000;
    seek(S.playhead + (e.key === 'ArrowRight' ? step : -step));
  } else if (e.key === 'Home') {
    e.preventDefault();
    seek(0);
  } else if (e.key === 'Delete' || e.key === 'Backspace') {
    if (S.selectedId) {
      e.preventDefault();
      deleteCue();
    }
  } else if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === 'z') {
    e.preventDefault();
    if (e.shiftKey) redo();
    else undo();
  } else if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === 'y') {
    e.preventDefault();
    redo();
  } else if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === 's') {
    e.preventDefault();
    saveProject();
  } else if (e.key === '?') {
    $('#helpDialog').showModal();
  }
}

/* ── Toast ────────────────────────────────────────────────────────────────── */

function toast(message, kind = '', duration = 3200) {
  const el = $('#toast');
  el.textContent = message;
  el.className = `toast show ${kind}`.trim();
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => {
    el.className = 'toast';
  }, duration);
}

/* ── Go ───────────────────────────────────────────────────────────────────── */

init().catch((err) => {
  console.error(err);
  toast(`Could not start: ${err.message}`, 'error', 9000);
});
