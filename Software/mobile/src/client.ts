// Talks to the mask's HTTP API (Docs/spec/console-api.md). No page code here, so
// the same client serves the app, demo mode and the tests.

export interface Reply { status: number; body: string }
export type Transport = (method: 'GET' | 'POST', url: string, form: Record<string, string> | undefined, timeoutMs: number) => Promise<Reply>;

export interface Info { device: string; board: string; boardName: string; fw: string; build: number; features: string[] }

export type DeckState = 'idle' | 'starting' | 'playing' | 'paused';

export interface Status {
  state: DeckState;
  source: 'sd' | 'radio' | null;
  title: string;
  pos: number;
  dur: number;
  volume: number;
  sd: boolean;
  lastSource: string;
  rssi: number | null;
  battery: { percent: number | null; mv: number | null; state: string };
}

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
    state, source, title,
    pos: num(d.pos, 0),
    dur: num(d.dur, 0),
    volume: Math.min(100, Math.max(0, num(d.volume, 0))),
    sd: d.sd === true,
    lastSource: str(d.last_source),
    rssi: typeof d.rssi === 'number' && d.rssi < 0 ? d.rssi : null,
    battery: { percent: pct >= 0 ? pct : null, mv: mv > 0 ? mv : null, state: str(d.batt_state) },
  };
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

  private async call(method: 'GET' | 'POST', path: string, form?: Record<string, string>, timeoutMs = 8000): Promise<string> {
    const r = await this.send(method, this.base + path, form, timeoutMs);
    if (r.status < 200 || r.status >= 300) throw new MaskError(r.body.trim() || `The mask answered ${r.status}`, r.status);
    return r.body;
  }
  private async json(path: string, timeoutMs?: number): Promise<unknown> {
    const body = await this.call('GET', path, undefined, timeoutMs);
    try { return JSON.parse(body); } catch { throw new MaskError('The mask sent an unreadable answer', 0); }
  }

  async info(timeoutMs?: number): Promise<Info> { return parseInfo(await this.json('/api/info', timeoutMs)); }
  async status(): Promise<Status> { return parseStatus(await this.json('/api/status')); }

  /** Play, pause or resume, whichever the current state calls for. */
  async toggle(state: DeckState): Promise<void> {
    if (state === 'starting') return;
    await this.call('POST', state === 'idle' ? '/api/play-last' : '/api/pause', {});
  }
  async stop(): Promise<void> { await this.call('POST', '/api/stop', {}); }
  async next(): Promise<void> { await this.call('POST', '/api/next', {}); }
  async prev(): Promise<void> { await this.call('POST', '/api/prev', {}); }
  async setVolume(percent: number): Promise<void> {
    await this.call('POST', '/api/volume', { v: String(Math.round(Math.min(100, Math.max(0, percent)))) });
  }
}

export const DEFAULT_ADDRESSES = ['http://echoes.local', 'http://192.168.4.1'];

/** Asks every address at once and returns the first that is really a mask. */
export async function findMask(addresses: string[], send: Transport, timeoutMs = 6000): Promise<{ client: MaskClient; info: Info }> {
  const unique = [...new Set(addresses)];
  try {
    return await Promise.any(unique.map(async (a) => {
      const client = new MaskClient(a, send);
      return { client, info: await client.info(timeoutMs) };
    }));
  } catch {
    throw new MaskError('No mask answered', 0);
  }
}
