import './style.css';
import { DEFAULT_ADDRESSES, MaskClient, MaskError, findMask, normaliseAddress, type Info, type Status, type Transport } from './client';
import { DEMO_ADDRESS, demoTransport } from './demo';
import { nativeTransport } from './transport';

const el = <T extends HTMLElement = HTMLElement>(id: string) => document.getElementById(id) as T;
const POLL_MS = 2000;
const LOST_AFTER = 3;
const SAVED = 'echoes.address';
const PLAY = 'M7 4v16l13-8z';
const PAUSE = 'M6 4h4v16H6zM14 4h4v16h-4z';

let client: MaskClient | null = null;
let status: Status | null = null;
let timer = 0;
let failures = 0;
let busy = false;
let volumeHold = 0; // ignore the mask's volume until this time, so the slider does not jump back
let session = 0;    // a reply that belongs to an older connection is dropped

const clock = (s: number) => `${Math.floor(s / 60)}:${String(Math.floor(s % 60)).padStart(2, '0')}`;

let toastTimer = 0;
function toast(message: string) {
  el('toast').textContent = message;
  el('toast').hidden = false;
  clearTimeout(toastTimer);
  toastTimer = window.setTimeout(() => { el('toast').hidden = true; }, 5000);
}
const reason = (e: unknown) => (e instanceof MaskError ? e.message : 'The mask did not answer');

function show(connected: boolean) {
  el('connected').hidden = !connected;
  el('search').hidden = connected;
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
  el('toggle').setAttribute('aria-label', playing ? 'Pause' : 'Play');
  el('toggle-icon').setAttribute('d', playing ? PAUSE : PLAY);
  el<HTMLButtonElement>('toggle').disabled = busy || s.state === 'starting';
  el<HTMLButtonElement>('stop').disabled = busy || s.state === 'idle';
  const tracks = playing && s.source === 'sd';
  el<HTMLButtonElement>('prev').disabled = busy || !tracks;
  el<HTMLButtonElement>('next').disabled = busy || !tracks;
  if (Date.now() > volumeHold) {
    el<HTMLInputElement>('volume').value = String(s.volume);
    el('volume-text').textContent = `${s.volume}%`;
  }
  const b = s.battery;
  const charge = b.percent !== null ? `${b.percent}%` : b.mv !== null ? `${(b.mv / 1000).toFixed(2)} V` : 'Unknown';
  el('battery').textContent = b.state && b.state !== 'unknown' ? `${charge}, ${b.state}` : charge;
  el('low').hidden = !(b.percent !== null && b.percent <= 15 && b.state !== 'charging');
  el('signal').textContent = s.rssi === null ? 'Unknown' : `${s.rssi >= -60 ? 'Good' : s.rssi >= -72 ? 'Fair' : 'Weak'} (${s.rssi} dBm)`;
  el('sd').textContent = s.sd ? 'Ready' : 'Not found';
}

function schedule(delay = POLL_MS) {
  clearTimeout(timer);
  if (client && !document.hidden) timer = window.setTimeout(poll, delay);
}

// One request at a time: the mask serves a single client per loop pass.
async function poll() {
  const c = client, mine = session;
  if (!c || busy) return;
  try {
    const s = await c.status();
    if (mine !== session) return;
    status = s;
    if (failures > 0) el('link').textContent = `Connected at ${label(c.base)}`;
    failures = 0;
    render();
  } catch {
    if (mine !== session) return;
    failures += 1;
    if (failures >= LOST_AFTER) el('link').textContent = 'Lost the mask. Still trying; press its button if it is asleep.';
  }
  schedule(failures >= LOST_AFTER ? POLL_MS * 3 : POLL_MS);
}

async function act(run: (c: MaskClient) => Promise<void>, settleMs = 300) {
  const c = client, mine = session;
  if (!c || busy) return;
  busy = true;
  clearTimeout(timer);
  render();
  try { await run(c); } catch (e) { if (mine === session) toast(reason(e)); }
  busy = false;
  if (mine === session) { render(); schedule(settleMs); }
}

const label = (base: string) => (base === DEMO_ADDRESS ? 'demo' : base.replace('http://', ''));

function connected(c: MaskClient, info: Info) {
  client = c; status = null; failures = 0; busy = false; session += 1;
  el('link').textContent = c.base === DEMO_ADDRESS ? 'Demo mode, no mask connected' : `Connected at ${label(c.base)}`;
  el('board').textContent = info.boardName;
  el('firmware').textContent = info.fw === 'demo' ? 'Demo' : `${info.fw}, build ${info.build}`;
  show(true);
  void poll();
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
  void search(saved ? [saved, ...DEFAULT_ADDRESSES] : DEFAULT_ADDRESSES, nativeTransport);
}

el('toggle').addEventListener('click', () => void act((c) => c.toggle(status?.state ?? 'idle'), 1200));
el('stop').addEventListener('click', () => void act((c) => c.stop()));
el('next').addEventListener('click', () => void act((c) => c.next(), 800));
el('prev').addEventListener('click', () => void act((c) => c.prev(), 800));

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
el('demo').addEventListener('click', () => void search([DEMO_ADDRESS], demoTransport(), false));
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
