import './style.css';
import { App as Phone } from '@capacitor/app';
import { DEFAULT_ADDRESSES, MaskClient, findMask, normaliseAddress, type Info, type RadioHold, type Status, type Transport } from './client';
import { DEMO_ADDRESS, createDemo, type Demo } from './demo';
import { version } from '../package.json';
import { ask, el, reason, toast, type App } from './dom';
import { setupFiles } from './files';
import { setupLights } from './lights';
import { mismatch, whyNot, type Feature } from './support';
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
let board: Info | null = null;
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

// `npm run dev` only: ?build=65&psram=true shows how the app treats another mask.
const devBoard = () => (import.meta.env.DEV
  ? Object.fromEntries([...new URLSearchParams(location.search)].map(([k, v]) => [k, JSON.parse(v)])) as Record<string, unknown> : {});

const label = (base: string) => (base === DEMO_ADDRESS ? 'demo' : base.replace('http://', ''));

function connected(c: MaskClient, info: Info) {
  client = c; status = null; failures = 0; busy = false; session += 1;
  el('link').textContent = c.base === DEMO_ADDRESS ? 'Demo mode, no mask connected' : `Connected at ${label(c.base)}`;
  el('board').textContent = info.boardName;
  el('firmware').textContent = info.fw === 'demo' ? 'Demo' : `${info.fw}, build ${info.build}`;
  renderSupport(info);
  files.reset();
  openTab('player');
  show(true);
  void poll();
  void loadHold(c, info);
}

const FEATURES: Record<Feature, string> = {
  sleep: 'Sleep from the app',
  radioHold: 'Keep Wi-Fi on',
  bluetoothControl: 'Control over Bluetooth',
};

function renderSupport(info: Info) {
  board = info;
  const warning = mismatch(info);
  el('mismatch').hidden = !warning;
  el('mismatch').textContent = warning ?? '';
  el<HTMLInputElement>('count').max = String(info.maxLeds);
  el<HTMLButtonElement>('sleep').disabled = whyNot(info, 'sleep') !== null;
  el('support').replaceChildren(...(Object.keys(FEATURES) as Feature[]).map((f) => {
    const row = document.createElement('div'), name = document.createElement('dt'), answer = document.createElement('dd');
    name.textContent = FEATURES[f];
    answer.textContent = whyNot(info, f) ?? 'Yes';
    row.append(name, answer);
    return row;
  }));
}

// Below 3.55 V the firmware ignores the setting until the battery is back at 3.70 V.
const HOLD_NOTES: Record<RadioHold, string> = {
  save: '',
  playing: 'On a very low battery, the 5-minute limit comes back until it recovers.',
  always: 'The mask stays awake and its battery drains much faster. On a very low battery, the 5-minute limit comes back until it recovers.',
};

async function loadHold(c: MaskClient, info: Info) {
  const mine = session, select = el<HTMLSelectElement>('hold');
  const missing = whyNot(info, 'radioHold');
  el('hold-row').hidden = missing === null;
  select.disabled = missing !== null;
  select.value = 'save'; // what a mask without the setting does
  el('hold-note').textContent = missing ?? '';
  if (missing) return;
  const hold = await c.radioHold().catch(() => null);
  if (mine !== session || !hold) return;
  el('hold-row').hidden = false;
  select.value = hold;
  el('hold-note').textContent = HOLD_NOTES[hold];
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
  if (client && board) void loadHold(client, board);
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
el('demo').addEventListener('click', () => { demo = createDemo(Date.now, devBoard()); void search([DEMO_ADDRESS], demo.transport, false); });
function disconnect(message: string) {
  session += 1; client = null; clearTimeout(timer);
  el('link').textContent = message;
  show(false);
}
el('disconnect').addEventListener('click', () => disconnect('Not connected'));
el('sleep').addEventListener('click', async () => {
  if (await ask({ title: 'Put the mask to sleep?', text: 'The music stops and the app disconnects. Press the button on the mask to wake it.', yes: 'Sleep' }) === null) return;
  if (await act((c) => c.sleep())) disconnect('The mask is asleep. Press its button, then search again.');
});
el('version').textContent = version;
el('manual').addEventListener('submit', (event) => {
  event.preventDefault();
  try { void search([normaliseAddress(el<HTMLInputElement>('address').value)], nativeTransport); }
  catch (e) { toast(reason(e)); }
});
document.addEventListener('visibilitychange', () => { if (document.hidden) clearTimeout(timer); else schedule(0); });

searchAll();
