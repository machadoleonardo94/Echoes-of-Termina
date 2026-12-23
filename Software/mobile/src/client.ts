import { whyNot, type Feature } from './support';

// Talks to the mask's HTTP API (Docs/spec/console-api.md). No page code here, so
// the same client serves the app, demo mode and the tests.

export interface Reply { status: number; body: string }
export type Transport = (method: 'GET' | 'POST', url: string, form: Record<string, string> | undefined, timeoutMs: number) => Promise<Reply>;

export interface Info { device: string; board: string; boardName: string; fw: string; build: number; protocol: number; psram: boolean; maxLeds: number; features: string[] }

export type DeckState = 'idle' | 'starting' | 'playing' | 'paused';

export interface Status {
  state: DeckState;
  source: 'sd' | 'radio' | null;
  title: string;
  track: string;
  pos: number;
  dur: number;
  volume: number;
  sd: boolean;
  ip: string;
  lastSource: string;
  rssi: number | null;
  battery: { percent: number | null; mv: number | null; state: string };
  lights: Lights;
}

export interface Lights { count: number; bright: number; anim: number; layout: number; budget: number; budgetMin: number; budgetMax: number; ma: number }
export type LightChange = Partial<Record<'count' | 'bright' | 'anim' | 'layout' | 'budget', number>>;

export interface Entry { name: string; path: string; isDir: boolean; size: number; playable: boolean; locked: boolean }
export interface Folder { path: string; parent: string | null; entries: Entry[] }

export const RADIO_HOLDS = ['save', 'playing', 'always'] as const;
export type RadioHold = (typeof RADIO_HOLDS)[number];

export class MaskError extends Error {
  constructor(message: string, readonly status: number) { super(message); }
}

const num = (v: unknown, fallback: number) => (typeof v === 'number' && Number.isFinite(v) ? v : fallback);
const str = (v: unknown) => (typeof v === 'string' ? v : '');
const obj = (v: unknown): Record<string, unknown> => (v !== null && typeof v === 'object' ? (v as Record<string, unknown>) : {});

export function trackTitle(path: string): string {
  const name = path.split('/').pop() ?? '';
  return name.replace(/\.[^.]+$/, '');
}

export function parseInfo(raw: unknown): Info {
  const d = obj(raw);
  if (d.device !== 'echoes-of-termina') throw new MaskError('That address is not an Echoes mask', 0);
  return {
    device: 'echoes-of-termina',
    board: str(d.board),
    boardName: str(d.board_name) || str(d.board),
    fw: str(d.fw),
    build: num(d.build, 0),
    protocol: num(d.protocol, 1),
    psram: d.psram === true,
    maxLeds: num(d.max_leds, 200),
    features: Array.isArray(d.features) ? d.features.filter((f): f is string => typeof f === 'string') : [],
  };
}

// Same reading of the status as web/portal.html: the radio wins while it is active,
// and a loaded track that is not running is paused.
export function parseStatus(raw: unknown): Status {
  const d = obj(raw);
  const radio = obj(d.radio);
  const track = str(d.track);
  let state: DeckState = 'idle';
  let source: Status['source'] = null;
  let title = '';
  if (radio.starting === true) {
    state = 'starting'; source = 'radio'; title = str(radio.station) || 'Web radio';
  } else if (radio.active === true) {
    state = radio.paused === true ? 'paused' : 'playing'; source = 'radio';
    title = str(radio.title) || str(radio.station) || 'Web radio';
  } else if (d.playing === true || track) {
    state = d.playing === true ? 'playing' : 'paused'; source = 'sd';
    title = trackTitle(track) || 'SD card';
  }
  // Builds before 65 send no batt_* fields; -1 means "no sample yet".
  const pct = num(d.batt_pct, -1);
  const mv = num(d.batt_mv, 0);
  return {
    state, source, title, track,
    pos: num(d.pos, 0),
    dur: num(d.dur, 0),
    volume: Math.min(100, Math.max(0, num(d.volume, 0))),
    sd: d.sd === true,
    ip: /^\d+(\.\d+){3}$/.test(str(d.ip)) ? str(d.ip) : '',
    lastSource: str(d.last_source),
    rssi: typeof d.rssi === 'number' && d.rssi < 0 ? d.rssi : null,
    battery: { percent: pct >= 0 ? pct : null, mv: mv > 0 ? mv : null, state: str(d.batt_state) },
    lights: {
      count: num(d.leds, 0), bright: num(d.bright, 0), anim: num(d.anim, 0), layout: num(d.layout, 0),
      budget: num(d.budget, 1000), budgetMin: num(d.budget_min, 300), budgetMax: num(d.budget_max, 2000), ma: num(d.ma, 0),
    },
  };
}

// The firmware refuses to move or delete these; older builds do not say so in the listing.
const SYSTEM_FOLDERS = ['/Echoes', '/Echoes/Music', '/Echoes/Lightshows', '/Echoes/logs'];

export const joinPath = (dir: string, name: string) => `${dir === '/' ? '' : dir}/${name}`;
export const parentPath = (path: string) => path.slice(0, path.lastIndexOf('/')) || '/';

export function parseFolder(raw: unknown): Folder {
  const d = obj(raw);
  const path = str(d.path) || '/';
  const parent = str(d.parent);
  const entries = (Array.isArray(d.entries) ? d.entries : []).map(obj).map((e): Entry => ({
    name: str(e.name), path: str(e.path), isDir: e.isDir === true, size: num(e.size, 0),
    playable: e.playable === true, locked: e.locked === true || SYSTEM_FOLDERS.includes(str(e.path)),
  })).filter((e) => e.name && e.path);
  entries.sort((a, b) => Number(b.isDir) - Number(a.isDir) || a.name.localeCompare(b.name, undefined, { sensitivity: 'base', numeric: true }));
  return { path, parent: parent && parent !== path ? parent : null, entries };
}

/** Why the card (FAT) or the firmware would refuse this name, or null when it is fine. */
export function nameProblem(name: string): string | null {
  if (!name.trim()) return 'Enter a name';
  if (/[\\/:*?"<>|\u0000-\u001f]/.test(name)) return 'A name cannot contain \\ / : * ? " < > |';
  if (name.includes('..')) return 'A name cannot contain two dots in a row';
  if (/[ .]$/.test(name) || name.startsWith(' ')) return 'A name cannot start with a space, or end with a space or a dot';
  if (new TextEncoder().encode(name).length > 200) return 'That name is too long';
  return null;
}

/** Splits "Song.mp3" so a rename cannot lose the extension by accident. */
export function splitName(name: string): { stem: string; ext: string } {
  const dot = name.lastIndexOf('.');
  return dot > 0 ? { stem: name.slice(0, dot), ext: name.slice(dot) } : { stem: name, ext: '' };
}

// Accepts what a person types: "192.168.0.32", "echoes.local/", "http://host:8080".
export function normaliseAddress(input: string): string {
  const text = input.trim();
  if (!text) throw new MaskError('Enter an address', 0);
  let url: URL;
  try { url = new URL(/^[a-z]+:\/\//i.test(text) ? text : `http://${text}`); }
  catch { throw new MaskError('That is not a valid address', 0); }
  if (url.protocol !== 'http:' || url.username || url.password) throw new MaskError('Use a plain http:// address', 0);
  return url.origin;
}

export class MaskClient {
  constructor(readonly base: string, private readonly send: Transport) {}

  private tail: Promise<unknown> = Promise.resolve();
  private board: Info | null = null;

  /** Refuses here, with the reason, what this board or build cannot do. */
  private need(feature: Feature) {
    const reason = this.board && whyNot(this.board, feature);
    if (reason) throw new MaskError(reason, 0);
  }

  // One request at a time: the mask serves a single client per loop pass, and a slow
  // folder listing must not make a queued tap time out.
  private call(method: 'GET' | 'POST', path: string, form?: Record<string, string>, timeoutMs?: number): Promise<string> {
    const run = this.tail.then(() => this.request(method, path, form, timeoutMs));
    this.tail = run.catch(() => undefined);
    return run;
  }
  private async request(method: 'GET' | 'POST', path: string, form?: Record<string, string>, timeoutMs = 8000): Promise<string> {
    const r = await this.send(method, this.base + path, form, timeoutMs);
    if (r.status < 200 || r.status >= 300) throw new MaskError(r.body.trim() || `The mask answered ${r.status}`, r.status);
    return r.body;
  }
  private async json(path: string, timeoutMs?: number): Promise<unknown> {
    const body = await this.call('GET', path, undefined, timeoutMs);
    try { return JSON.parse(body); } catch { throw new MaskError('The mask sent an unreadable answer', 0); }
  }

  async info(timeoutMs?: number): Promise<Info> { return (this.board = parseInfo(await this.json('/api/info', timeoutMs))); }
  async status(): Promise<Status> { return parseStatus(await this.json('/api/status')); }

  /** Play, pause or resume, whichever the current state calls for. */
  async toggle(state: DeckState): Promise<void> {
    if (state === 'starting') return;
    await this.call('POST', state === 'idle' ? '/api/play-last' : '/api/pause', {});
  }
  async play(path: string): Promise<void> { await this.call('POST', '/api/play', { path }); }
  /** The mask stops the music, answers, and leaves the network until its button is pressed. */
  async sleep(): Promise<void> { this.need('sleep'); await this.call('POST', '/api/power/sleep', {}); }
  async stop(): Promise<void> { await this.call('POST', '/api/stop', {}); }
  async next(): Promise<void> { await this.call('POST', '/api/next', {}); }
  async prev(): Promise<void> { await this.call('POST', '/api/prev', {}); }
  async setVolume(percent: number): Promise<void> {
    await this.call('POST', '/api/volume', { v: String(Math.round(Math.min(100, Math.max(0, percent)))) });
  }

  async setLights(change: LightChange): Promise<void> {
    const most = this.board?.maxLeds;
    if (most && (change.count ?? 0) > most) throw new MaskError(`This mask can drive up to ${most} LEDs`, 0);
    await this.call('POST', '/api/leds', Object.fromEntries(Object.entries(change).map(([k, v]) => [k, String(Math.round(v))])));
  }
  async testLight(): Promise<void> { await this.call('POST', '/api/leds/test', {}); }
  async testLayout(): Promise<void> { await this.call('POST', '/api/leds/layout-test', {}); }

  async folder(path: string): Promise<Folder> {
    const body = await this.call('GET', `/api/files?path=${encodeURIComponent(path)}`, undefined, 20000);
    try { return parseFolder(JSON.parse(body)); } catch { throw new MaskError('The mask sent an unreadable answer', 0); }
  }
  async makeFolder(path: string): Promise<void> { await this.call('POST', '/api/mkdir', { path }); }
  async move(from: string, to: string): Promise<void> { await this.call('POST', '/api/rename', { from, to }); }
  async remove(entry: Entry): Promise<void> { await this.call('POST', entry.isDir ? '/api/rmdir' : '/api/delete', { path: entry.path }); }
  uploadUrl(dir: string, name: string, size: number): string {
    return `${this.base}/api/upload?dir=${encodeURIComponent(dir)}&size=${size}&name=${encodeURIComponent(name)}`;
  }

  /** null when the firmware is older than build 67 and has no such setting. */
  async radioHold(): Promise<RadioHold | null> {
    const v = obj(await this.json('/api/net')).radio_hold;
    return RADIO_HOLDS.find((h) => h === v) ?? null;
  }
  async setRadioHold(hold: RadioHold): Promise<void> { this.need('radioHold'); await this.call('POST', '/api/net/radio', { hold }); }
}

export const DEFAULT_ADDRESSES = ['http://echoes.local', 'http://192.168.4.1'];

const SEARCH_ROUNDS = 4;

/** Asks every address at once and returns the first that is really a mask. */
export async function findMask(addresses: string[], send: Transport, timeoutMs = 6000): Promise<{ client: MaskClient; info: Info }> {
  const unique = [...new Set(addresses)];
  // Seen on a real mask: a weak link can swallow 12 s of attempts before it answers.
  for (let round = 0; round < SEARCH_ROUNDS; round += 1) {
    try {
      return await Promise.any(unique.map(async (a) => {
        const client = new MaskClient(a, send);
        return { client, info: await client.info(timeoutMs) };
      }));
    } catch { /* nobody answered this round */ }
  }
  throw new MaskError('No mask answered', 0);
}
