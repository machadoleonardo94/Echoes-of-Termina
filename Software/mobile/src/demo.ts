import { joinPath, parentPath, type Transport } from './client';

// A pretend mask with the real API's shapes, for trying the app without a board.
export const DEMO_ADDRESS = 'http://demo.invalid';

const PROTECTED = ['/Echoes', '/Echoes/Music', '/Echoes/Lightshows', '/Echoes/logs'];
const AUDIO = /\.(mp3|aac|m4a|wav|flac|raw)$/i;

export interface Demo { transport: Transport; addFile(dir: string, name: string, size: number): void }

export function createDemo(now: () => number = Date.now, board: Record<string, unknown> = {}): Demo {
  const files = new Map<string, number | null>([ // null marks a folder
    ['/Echoes', null], ['/Echoes/Music', null], ['/Echoes/Lightshows', null], ['/Echoes/logs', null],
    ['/Echoes/Music/Koji Kondo', null], ['/Echoes/Music/Koji Kondo/Song of Storms.mp3', 2914816],
    ['/Echoes/Music/Clock Town.mp3', 4413440], ['/Echoes/Music/Black Swan.mp3', 5242880], ['/Echoes/Music/Ashes of the Ninth.mp3', 4718592],
    ['/Echoes/Lightshows/Black Swan.echoes', 65536], ['/Echoes/logs/2026-12-22.txt', 9216],
  ]);
  const lights = { count: 28, bright: 33, anim: 2, layout: 1, budget: 1000 };
  let hold = 'save', track = '', playing = false, volume = 32, pos = 0, since = now(), last = '/Echoes/Music/Clock Town.mp3';
  const dur = 184;
  const position = () => (playing ? (pos + (now() - since) / 1000) % dur : pos);
  const keep = () => { pos = position(); since = now(); };
  const reply = (body = 'OK', status = 200) => ({ status, body });
  const idle = () => reply('nothing is playing', 409);
  const start = (path: string) => { track = last = path; playing = true; pos = 0; since = now(); };
  const stop = () => { track = ''; playing = false; pos = 0; };
  const under = (path: string, dir: string) => path === dir || path.startsWith(`${dir}/`);
  const songs = () => [...files.keys()].filter((p) => parentPath(p) === parentPath(track) && AUDIO.test(p)).sort();
  const step = (by: number) => {
    if (!playing) return idle();
    const list = songs();
    start(list[(list.indexOf(track) + by + list.length) % list.length] ?? track);
    return reply();
  };

  const transport: Transport = async (method, url, form = {}) => {
    const { pathname, searchParams } = new URL(url);
    const path = form.path ?? '';
    switch (`${method} ${pathname}`) {
      case 'GET /api/info':
        return reply(JSON.stringify({ device: 'echoes-of-termina', board: 'demo', board_name: 'Demo mask', fw: 'demo', build: 67, protocol: 1, psram: false, max_leds: 200, features: ['wifi', 'bt', 'sd', 'led'], ...board }));
      case 'GET /api/status':
        return reply(JSON.stringify({
          sd: true, playing, track, pos: Math.floor(position()), dur: track ? dur : 0,
          volume, last_source: 'show', rssi: -58, batt_mv: 3910, batt_pct: 71, batt_state: 'discharging',
          leds: lights.count, bright: lights.bright, anim: lights.anim, layout: lights.layout, budget: lights.budget,
          budget_min: 300, budget_max: 2000, ma: Math.min(lights.budget, Math.round(lights.count * 0.6 * lights.bright)),
          radio: { active: false, paused: false, starting: false },
        }));
      case 'GET /api/net': return reply(JSON.stringify({ state: 'sta', radio_hold: hold }));
      case 'POST /api/net/radio': hold = form.hold ?? hold; return reply();
      case 'POST /api/play-last': if (track) return reply('the card player is already loaded', 409); start(last); return reply('{"queued":true}', 202);
      case 'POST /api/play': if (!files.get(path)) return reply('Audio file not found', 404); start(path); return reply();
      case 'POST /api/pause': if (!track) return idle(); keep(); playing = !playing; return reply();
      case 'POST /api/stop': case 'POST /api/power/sleep': stop(); return reply();
      case 'POST /api/next': return step(1);
      case 'POST /api/prev': return step(-1);
      case 'POST /api/volume': volume = Number(form.v ?? volume); return reply();
      case 'POST /api/leds': for (const k of Object.keys(lights) as (keyof typeof lights)[]) if (form[k] !== undefined) lights[k] = Number(form[k]); return reply();
      case 'POST /api/leds/test': case 'POST /api/leds/layout-test': return reply();
      case 'GET /api/files': {
        const dir = searchParams.get('path') ?? '/';
        if (dir !== '/' && files.get(dir) !== null) return reply('Not a directory', 404);
        const entries = [...files].filter(([p]) => parentPath(p) === dir).map(([p, size]) => ({
          name: p.split('/').pop(), path: p, isDir: size === null, size: size ?? 0, playable: size !== null && AUDIO.test(p), locked: PROTECTED.includes(p),
        }));
        return reply(JSON.stringify({ path: dir, parent: parentPath(dir), entries }));
      }
      case 'POST /api/mkdir': if (files.has(path)) return reply('mkdir failed', 500); files.set(path, null); return reply();
      case 'POST /api/delete': case 'POST /api/rmdir':
        if (PROTECTED.includes(path)) return reply('Forbidden', 403);
        if ([...files.keys()].some((p) => p !== path && under(p, path))) return reply('Remove failed (folder not empty?)', 500);
        if (under(track, path)) stop();
        files.delete(path); return reply();
      case 'POST /api/rename': {
        const from = form.from ?? '', to = form.to ?? '';
        if (PROTECTED.includes(from)) return reply('Forbidden', 403);
        if (to.startsWith(`${from}/`)) return reply('Cannot move a folder into itself', 400);
        if (!files.has(from)) return reply('Source not found', 404);
        if (files.has(to) && to.toLowerCase() !== from.toLowerCase()) return reply('Destination already exists', 409);
        if (under(track, from)) stop();
        for (const [p, size] of [...files]) if (under(p, from)) { files.delete(p); files.set(to + p.slice(from.length), size); }
        return reply();
      }
      default: return reply('Not found', 404);
    }
  };
  return { transport, addFile: (dir, name, size) => { files.set(joinPath(dir, name), size); } };
}
