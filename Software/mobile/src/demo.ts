import type { Transport } from './client';

// A pretend mask with the real API's shapes, for trying the app without a board.
export const DEMO_ADDRESS = 'http://demo.invalid';

export function demoTransport(now: () => number = Date.now): Transport {
  const tracks = ['Clock Town.mp3', 'Black Swan.mp3', 'Ashes of the Ninth.mp3'];
  const dur = 184;
  let index = 0, loaded = false, playing = false, volume = 32, pos = 0, since = now();
  const position = () => (playing ? (pos + (now() - since) / 1000) % dur : pos);
  const hold = () => { pos = position(); since = now(); };
  const ok = (body = 'OK', status = 200) => ({ status, body });
  const live = () => ok('nothing is playing', 409);
  const step = (by: number) => { index = (index + by + tracks.length) % tracks.length; pos = 0; since = now(); return ok(); };

  return async (method, url, form) => {
    const path = new URL(url).pathname;
    switch (`${method} ${path}`) {
      case 'GET /api/info':
        return ok(JSON.stringify({ device: 'echoes-of-termina', board: 'demo', board_name: 'Demo mask', fw: 'demo', build: 66, features: ['wifi', 'sd', 'led'] }));
      case 'GET /api/status':
        return ok(JSON.stringify({
          sd: true, playing, track: loaded ? `/Echoes/Music/${tracks[index]}` : '', pos: Math.floor(position()), dur: loaded ? dur : 0,
          volume, last_source: 'show', rssi: -58, batt_mv: 3910, batt_pct: 71, batt_state: 'discharging',
          radio: { active: false, paused: false, starting: false },
        }));
      case 'POST /api/play-last':
        if (loaded) return ok('the card player is already loaded', 409);
        loaded = playing = true; pos = 0; since = now();
        return ok('{"queued":true,"source":"show"}', 202);
      case 'POST /api/pause':
        if (!loaded) return live();
        hold(); playing = !playing; return ok();
      case 'POST /api/stop': loaded = playing = false; pos = 0; return ok();
      case 'POST /api/next': return playing ? step(1) : live();
      case 'POST /api/prev': return playing ? step(-1) : live();
      case 'POST /api/volume': volume = Number(form?.v ?? volume); return ok();
      default: return ok('Not found', 404);
    }
  };
}
