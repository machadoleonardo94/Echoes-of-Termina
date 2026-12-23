import './style.css';
import { App as Phone } from '@capacitor/app';
import { DEFAULT_ADDRESSES, MaskClient, findMask, normaliseAddress, type Info, type RadioHold, type Status, type Transport } from './client';
import { DEMO_ADDRESS, createDemo, type Demo } from './demo';
import { el, reason, toast, type App } from './dom';
import { setupFiles } from './files';
import { setupLights } from './lights';
import { nativeTransport } from './transport';

const POLL_MS = 2000;
const LOST_AFTER = 3;
const SAVED = 'echoes.address';
const SAVED_IP = 'echoes.ip'; // echoes.local does not always resolve on Android
const PLAY = 'M7 4v16l13-8z';
const PAUSE = 'M6 4h4v16H6zM14 4h4v16h-4z';

let client: MaskClient | null = null;
let status: Status | null = null;
let timer = 0;
let failures = 0;
let busy = false;
let paused = false;
let demo: Demo | null = null;
let volumeHold = 0; // ignore the mask's volume until this time, so the slider does not jump back
let session = 0;    // a reply that belongs to an older connection is dropped

const clock = (s: number) => `${Math.floor(s / 60)}:${String(Math.floor(s % 60)).padStart(2, '0')}`;

function show(connected: boolean) {
  el('connected').hidden = !connected;
  el('search').hidden = connected;
  el('tabs').hidden = !connected;
  renderMini();
}

// Playback stays in reach on the other tabs, but only while something is loaded.
function renderMini() {
  const show = client !== null && status !== null && status.state !== 'idle' && tab !== 'player';
  el('mini').hidden = !show;
  document.body.classList.toggle('with-mini', show);
}

type Tab = 'player' | 'files' | 'lights';
let tab: Tab = 'player';
function openTab(to: Tab) {
  tab = to;
  for (const t of ['player', 'files', 'lights']) el(`tab-${t}`).hidden = t !== to;
  for (const b of document.querySelectorAll<HTMLElement>('[data-tab]')) {
    if (b.dataset.tab === to) b.setAttribute('aria-current', 'page'); else b.removeAttribute('aria-current');
  }
  el('page').textContent = { player: 'Player', files: 'Files', lights: 'Lights' }[to];
  renderMini();
  window.scrollTo(0, 0);
  if (to === 'files') files.open();
}

function render() {
  if (!status) return;
  const s = status;
  const source = s.source === 'radio' ? 'Web radio' : 'SD card';
  el('source').textContent = { idle: 'Stopped', starting: 'Starting…', playing: `Playing from ${source}`, paused: `Paused, ${source}` }[s.state];
  el('title').textContent = s.title || 'Nothing playing';
  const timed = s.source === 'sd' && s.dur > 0;
  el('progress').hidden = !timed;
  if (timed) {
    el('fill').style.width = `${Math.min(100, (s.pos / s.dur) * 100)}%`;
    el('pos').textContent = clock(s.pos);
    el('dur').textContent = clock(s.dur);
  }
  const playing = s.state === 'playing';
  for (const [button, icon] of [['toggle', 'toggle-icon'], ['mini-toggle', 'mini-icon']] as const) {
    el(button).setAttribute('aria-label', playing ? 'Pause' : 'Play');
    el(icon).setAttribute('d', playing ? PAUSE : PLAY);
    el<HTMLButtonElement>(button).disabled = busy || s.state === 'starting';
  }
  el<HTMLButtonElement>('stop').disabled = el<HTMLButtonElement>('mini-stop').disabled = busy || s.state === 'idle';
  el('mini-state').textContent = { idle: '', starting: 'Starting…', playing: 'Playing', paused: 'Paused' }[s.state];
  el('mini-title').textContent = s.title;
  renderMini();
  const tracks = playing && s.source === 'sd';
  el<HTMLButtonElement>('prev').disabled = busy || !tracks;
  el<HTMLButtonElement>('next').disabled = busy || !tracks;
  if (Date.now() > volumeHold) {
    el<HTMLInputElement>('volume').value = String(s.volume);
    el('volume-text').textContent = `${s.volume}%`;
  }
  const b = s.battery;
  const charge = b.percent !== null ? `${b.percent}%` : b.mv !== null ? `${(b.mv / 1000).toFixed(2)} V` : 'Unknown';
  const low = b.percent !== null && b.percent <= 15 && b.state !== 'charging';
  el('battery').textContent = charge;
  el('battery').classList.toggle('low', low);
  el('battery-note').textContent = b.state && b.state !== 'unknown' ? b.state[0]!.toUpperCase() + b.state.slice(1) : '';
  el('low').hidden = !low;
  el('signal').textContent = s.rssi === null ? 'Unknown' : s.rssi >= -60 ? 'Good' : s.rssi >= -72 ? 'Fair' : 'Weak';
  el('signal-note').textContent = s.rssi === null ? '' : `${s.rssi} dBm`;
  el('sd').textContent = s.sd ? 'Ready' : 'Not found';
  files.mark();
  lights.render(s);
}

function schedule(delay = POLL_MS) {
  clearTimeout(timer);
  if (client && !paused && !document.hidden) timer = window.setTimeout(poll, delay);
}

// The firmware stops and sleeps at 3.55 V, and then ignores its button until charged.
const LOW_MV = 3620;
const lostText = () => (status?.battery.mv && status.battery.mv <= LOW_MV
  ? "Lost the mask. Its battery was almost empty; charge it, then press its button."
  : 'Lost the mask. Still trying; press its button if it is asleep.');

async function poll() {
  const c = client, mine = session;
  if (!c || busy || paused) return;
  try {
    const s = await c.status();
    if (mine !== session || paused) return;
    status = s;
    if (s.ip) localStorage.setItem(SAVED_IP, `http://${s.ip}`);
    if (failures > 0) el('link').textContent = `Connected at ${label(c.base)}`;
    failures = 0;
    render();
  } catch {
    if (mine !== session) return;
    failures += 1;
    if (failures >= LOST_AFTER) el('link').textContent = lostText();
  }
  schedule(failures >= LOST_AFTER ? POLL_MS * 3 : POLL_MS);
}

async function act(run: (c: MaskClient) => Promise<void>, settleMs = 300): Promise<boolean> {
  const c = client, mine = session;
  if (!c || busy || paused) return false;
  busy = true;
  clearTimeout(timer);
  render();
  let ok = true;
  try { await run(c); } catch (e) { ok = false; if (mine === session) toast(reason(e)); }
  busy = false;
  if (mine === session) { render(); schedule(settleMs); }
  return ok && mine === session;
}

const app: App = {
  client: () => client,
  status: () => status,
  demo: () => client?.base === DEMO_ADDRESS,
  act,
  pausePolling: (on) => { paused = on; if (on) clearTimeout(timer); else schedule(0); },
};
const files = setupFiles(app, (dir, name, size) => demo?.addFile(dir, name, size));
const lights = setupLights(app);

const label = (base: string) => (base === DEMO_ADDRESS ? 'demo' : base.replace('http://', ''));

function connected(c: MaskClient, info: Info) {
  client = c; status = null; failures = 0; busy = false; session += 1;
  el('link').textContent = c.base === DEMO_ADDRESS ? 'Demo mode, no mask connected' : `Connected at ${label(c.base)}`;
  el('board').textContent = info.boardName;
  el('firmware').textContent = info.fw === 'demo' ? 'Demo' : `${info.fw}, build ${info.build}`;
  files.reset();
  openTab('player');
  show(true);
  void poll();
  void loadHold(c);
}

async function loadHold(c: MaskClient) {
  const mine = session;
  el('hold-row').hidden = true;
  const hold = await c.radioHold().catch(() => null);
  if (mine !== session || !hold) return;
  el('hold-row').hidden = false;
  el<HTMLSelectElement>('hold').value = hold;
  el('hold-note').hidden = hold !== 'always';
}

async function search(addresses: string[], send: Transport, remember = true) {
  const mine = ++session;
  client = null;
  clearTimeout(timer);
  show(false);
  el('link').textContent = 'Looking for the mask…';
  el<HTMLButtonElement>('retry').disabled = true;
  try {
    const found = await findMask(addresses, send);
    if (mine !== session) return;
    if (remember) localStorage.setItem(SAVED, found.client.base);
    connected(found.client, found.info);
  } catch (e) {
    if (mine === session) el('link').textContent = reason(e);
  } finally {
    el<HTMLButtonElement>('retry').disabled = false;
  }
}

function searchAll() {
  const saved = localStorage.getItem(SAVED);
  const ip = localStorage.getItem(SAVED_IP);
  void search([saved, ip, ...DEFAULT_ADDRESSES].filter((a) => a !== null), nativeTransport);
}

for (const id of ['toggle', 'mini-toggle']) el(id).addEventListener('click', () => void act((c) => c.toggle(status?.state ?? 'idle'), 1200));
for (const id of ['stop', 'mini-stop']) el(id).addEventListener('click', () => void act((c) => c.stop()));
el('mini-open').addEventListener('click', () => openTab('player'));
el('next').addEventListener('click', () => void act((c) => c.next(), 800));
el('prev').addEventListener('click', () => void act((c) => c.prev(), 800));

el('hold').addEventListener('change', async () => {
  const hold = el<HTMLSelectElement>('hold').value as RadioHold;
  if (await act((c) => c.setRadioHold(hold))) toast('Saved on the mask');
  if (client) void loadHold(client);
});
for (const b of document.querySelectorAll<HTMLElement>('[data-tab]')) b.addEventListener('click', () => openTab(b.dataset.tab as Tab));

void Phone.addListener('backButton', () => {
  const dialog = document.querySelector<HTMLDialogElement>('dialog[open]');
  if (dialog) dialog.close();
  else if (client && tab === 'files' && files.back()) return;
  else if (client && tab !== 'player') openTab('player');
  else void Phone.minimizeApp();
});

let volumeTimer = 0;
el<HTMLInputElement>('volume').addEventListener('input', () => {
  const v = Number(el<HTMLInputElement>('volume').value);
  el('volume-text').textContent = `${v}%`;
  volumeHold = Date.now() + 4000;
  clearTimeout(volumeTimer);
  const c = client, mine = session;
  volumeTimer = window.setTimeout(() => {
    if (c && mine === session) c.setVolume(v).catch((e: unknown) => { volumeHold = 0; toast(reason(e)); });
  }, 250);
});

el('retry').addEventListener('click', searchAll);
el('demo').addEventListener('click', () => { demo = createDemo(); void search([DEMO_ADDRESS], demo.transport, false); });
el('disconnect').addEventListener('click', () => {
  session += 1; client = null; clearTimeout(timer);
  el('link').textContent = 'Not connected';
  show(false);
});
el('manual').addEventListener('submit', (event) => {
  event.preventDefault();
  try { void search([normaliseAddress(el<HTMLInputElement>('address').value)], nativeTransport); }
  catch (e) { toast(reason(e)); }
});
document.addEventListener('visibilitychange', () => { if (document.hidden) clearTimeout(timer); else schedule(0); });

searchAll();
