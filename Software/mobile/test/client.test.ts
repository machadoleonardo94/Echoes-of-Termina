import { mismatch, whyNot } from '../src/support';
import { describe, expect, it } from 'vitest';
import { MaskClient, findMask, nameProblem, normaliseAddress, parseFolder, parseInfo, parseStatus, splitName, trackTitle, type Transport } from '../src/client';
import { DEMO_ADDRESS, createDemo } from '../src/demo';

// Captured from the V1 8 MB board on 2026-12-22 (builds 66 and 64).
const B66 = JSON.parse('{"ip":"192.168.0.32","net":"sta","sd":true,"playing":false,"show":false,"pos":0,"dur":0,"heap":117248,"max_block":110580,"uptime_s":5,"rail_mv":3676,"batt_mv":3676,"batt_pct":32,"batt_state":"unknown","rssi":-64,"track":"","last_source":"show","volume":32,"radio":{"active":false,"paused":false,"starting":false,"url":"","station":"","title":"","error":""}}');
const B64 = JSON.parse('{"sd":true,"playing":false,"pos":0,"dur":0,"rail_mv":3656,"rssi":-63,"track":"","last_source":"show","volume":32,"radio":{"active":false,"paused":false,"starting":false}}');

describe('status', () => {
  it('reads an idle board', () => {
    expect(parseStatus(B66)).toMatchObject({ state: 'idle', source: null, volume: 32, battery: { percent: 32, state: 'unknown' } });
  });
  it('copes with build 64, which sends no battery fields', () => {
    expect(parseStatus(B64).battery).toEqual({ percent: null, mv: null, state: '' });
  });
  it('treats a loaded track that is not running as paused', () => {
    const track = '/Echoes/Music/Midnight.mp3';
    expect(parseStatus({ ...B66, playing: true, track })).toMatchObject({ state: 'playing', source: 'sd', title: 'Midnight' });
    expect(parseStatus({ ...B66, track })).toMatchObject({ state: 'paused', source: 'sd' });
  });
  it('prefers the radio', () => {
    expect(parseStatus({ ...B66, radio: { active: true, paused: true, station: 'Lofi' } })).toMatchObject({ state: 'paused', source: 'radio', title: 'Lofi' });
    expect(parseStatus({ ...B66, radio: { starting: true } }).state).toBe('starting');
  });
  it('survives junk', () => { expect(parseStatus(null).state).toBe('idle'); });
  it('keeps dots inside a track name', () => { expect(trackTitle('/a/Mr. Blue.mp3')).toBe('Mr. Blue'); });
});

describe('addresses', () => {
  it('accepts what people type', () => {
    expect(normaliseAddress(' 192.168.0.32 ')).toBe('http://192.168.0.32');
    expect(normaliseAddress('http://echoes.local/control')).toBe('http://echoes.local');
  });
  it('rejects the rest', () => {
    for (const bad of ['', 'ftp://x', 'https://x', 'http://a:b@x', 'http://']) expect(() => normaliseAddress(bad)).toThrow();
  });
});

describe('finding the mask', () => {
  const info = JSON.stringify({ device: 'echoes-of-termina', board: 'echoes-v1-n8', build: 66 });
  it('skips dead addresses and other devices', async () => {
    const send: Transport = async (_m, url) => {
      if (url.startsWith('http://dead')) throw new Error('timeout');
      return { status: 200, body: url.startsWith('http://router') ? '{"device":"router"}' : info };
    };
    expect((await findMask(['http://dead', 'http://router', 'http://mask'], send)).client.base).toBe('http://mask');
    await expect(findMask(['http://dead', 'http://router'], send)).rejects.toThrow('No mask answered');
  });
  it('refuses a device that is not a mask', () => { expect(() => parseInfo({ device: 'router' })).toThrow(); });
});

describe('controls', () => {
  it('plays, pauses, resumes, skips and stops', async () => {
    let t = 0;
    const c = new MaskClient(DEMO_ADDRESS, createDemo(() => t).transport);
    await expect(c.next()).rejects.toThrow('nothing is playing');
    await c.toggle((await c.status()).state);
    t = 5000;
    expect(await c.status()).toMatchObject({ state: 'playing', pos: 5, title: 'Clock Town' });
    await c.toggle('playing');
    t = 60000;
    expect(await c.status()).toMatchObject({ state: 'paused', pos: 5 });
    await c.toggle('paused');
    await c.next();
    expect(await c.status()).toMatchObject({ state: 'playing', title: 'Ashes of the Ninth', pos: 0 });
    await c.stop();
    expect((await c.status()).state).toBe('idle');
  });
  it('sends volume in range and as a form', async () => {
    const sent: unknown[] = [];
    const c = new MaskClient('http://m', async (m, u, f) => { sent.push([m, u, f]); return { status: 200, body: 'OK' }; });
    await c.setVolume(140); await c.setVolume(41.6);
    expect(sent).toEqual([['POST', 'http://m/api/volume', { v: '100' }], ['POST', 'http://m/api/volume', { v: '42' }]]);
  });
  it("passes on the mask's own explanation", async () => {
    const c = new MaskClient('http://m', async () => ({ status: 409, body: 'no source has been selected yet' }));
    await expect(c.toggle('idle')).rejects.toThrow('no source has been selected yet');
  });
});

describe('files', () => {
  const client = () => new MaskClient(DEMO_ADDRESS, createDemo(() => 0).transport);
  const names = async (c: MaskClient, p: string) => (await c.folder(p)).entries.map((e) => e.name);

  it('lists folders first, then names in order, and locks system folders', async () => {
    const c = client();
    expect(await names(c, '/Echoes/Music')).toEqual(['Koji Kondo', 'Ashes of the Ninth.mp3', 'Black Swan.mp3', 'Clock Town.mp3']);
    expect((await c.folder('/')).parent).toBeNull();
    expect((await c.folder('/Echoes')).entries.every((e) => e.locked)).toBe(true);
    // Build 64 sent no "locked" field.
    expect(parseFolder({ path: '/', entries: [{ name: 'Echoes', path: '/Echoes', isDir: true }] }).entries[0]?.locked).toBe(true);
  });
  it('creates, moves, renames and deletes', async () => {
    const c = client();
    await c.makeFolder('/Echoes/Music/New');
    await c.move('/Echoes/Music/Black Swan.mp3', '/Echoes/Music/New/Swan & co.mp3');
    const [song] = (await c.folder('/Echoes/Music/New')).entries;
    expect(song).toMatchObject({ name: 'Swan & co.mp3', playable: true });
    const folder = (await c.folder('/Echoes/Music')).entries.find((e) => e.name === 'New')!;
    await expect(c.remove(folder)).rejects.toThrow('not empty');
    await c.remove(song!);
    await c.remove(folder);
    expect(await names(c, '/Echoes/Music')).not.toContain('New');
  });
  it('plays a chosen file and stops when it is deleted', async () => {
    const c = client();
    await c.play('/Echoes/Music/Black Swan.mp3');
    const s = await c.status();
    expect(s).toMatchObject({ state: 'playing', title: 'Black Swan', track: '/Echoes/Music/Black Swan.mp3' });
    await c.remove((await c.folder('/Echoes/Music')).entries.find((e) => e.path === s.track)!);
    expect((await c.status()).state).toBe('idle');
  });
  it('refuses names the card cannot hold', () => {
    for (const bad of ['', '  ', 'a/b', 'what?', 'x..y', 'end.', ' start', 'a'.repeat(201)]) expect(nameProblem(bad), bad).not.toBeNull();
    for (const good of ['Song (remix) [2023].mp3', 'Tiësto.flac', "Saria's Song"]) expect(nameProblem(good), good).toBeNull();
  });
  it('splits the extension', () => {
    expect(splitName('Mr. Blue.mp3')).toEqual({ stem: 'Mr. Blue', ext: '.mp3' });
    expect(splitName('.hidden')).toEqual({ stem: '.hidden', ext: '' });
  });
  it('escapes upload names', () => {
    expect(client().uploadUrl('/Echoes/Music', 'a & b.mp3', 5)).toBe('http://demo.invalid/api/upload?dir=%2FEchoes%2FMusic&size=5&name=a%20%26%20b.mp3');
  });
});

describe('lights and radio', () => {
  it('reads and changes them', async () => {
    const c = new MaskClient(DEMO_ADDRESS, createDemo(() => 0).transport);
    await c.setLights({ bright: 50, anim: 1 });
    expect((await c.status()).lights).toMatchObject({ bright: 50, anim: 1, layout: 1, count: 28, budgetMin: 300 });
    await c.setRadioHold('playing');
    expect(await c.radioHold()).toBe('playing');
  });
  it('reports no radio setting on older firmware', async () => {
    expect(await new MaskClient('http://m', async () => ({ status: 200, body: '{"state":"sta"}' })).radioHold()).toBeNull();
  });
  it('sends one request at a time and survives a failure', async () => {
    let open = 0, most = 0, n = 0;
    const c = new MaskClient('http://m', async () => {
      most = Math.max(most, ++open); await new Promise((r) => setTimeout(r, 1)); open -= 1;
      if (++n === 1) throw new Error('drop');
      return { status: 200, body: 'OK' };
    });
    const all = await Promise.allSettled([c.stop(), c.next(), c.prev()]);
    expect(all.map((r) => r.status)).toEqual(['rejected', 'fulfilled', 'fulfilled']);
    expect(most).toBe(1);
  });
});

describe('weak links', () => {
  const info = { status: 200, body: '{"device":"echoes-of-termina","board":"b","fw":"1","build":67,"features":[]}' };
  it('asks again when the first round is lost, then gives up', async () => {
    let n = 0;
    const found = await findMask(['http://m'], async () => { if (++n === 1) throw new Error('lost'); return info; });
    expect(found.client.base).toBe('http://m');
    n = 0;
    await expect(findMask(['http://m'], async () => { n += 1; throw new Error('lost'); })).rejects.toThrow('No mask answered');
    expect(n).toBe(4);
  });
  it('takes the address only when it is one', () => {
    expect(parseStatus({ ip: '192.168.0.32' }).ip).toBe('192.168.0.32');
    expect(parseStatus({ ip: '(none)' }).ip).toBe('');
  });
});

describe('what a mask can do', () => {
  const V1 = { device: 'echoes-of-termina', board: 'echoes-v1-n8', build: 67, protocol: 1, psram: false, max_leds: 200, features: ['wifi', 'bt', 'sd', 'led', 'ota'] };
  const mask = async (over: object) => {
    const sent: string[] = [];
    const c = new MaskClient('http://m', async (method, url) => { sent.push(`${method} ${url}`); return { status: 200, body: JSON.stringify({ ...V1, ...over }) }; });
    await c.info();
    sent.length = 0;
    return { c, sent };
  };
  it('ties the Wi-Fi setting to build 67 and sends nothing to an older mask', async () => {
    expect(whyNot(parseInfo(V1), 'radioHold')).toBeNull();
    expect(whyNot(parseInfo({ ...V1, build: 65 }), 'radioHold')).toBe('Needs firmware build 67 or newer. This mask has build 65.');
    const old = await mask({ build: 65, board: 'echoes-v1-n4' });
    await expect(old.c.setRadioHold('always')).rejects.toThrow('build 67');
    expect(old.sent).toEqual([]);
    await old.c.sleep();
    expect(old.sent).toEqual(['POST http://m/api/power/sleep']);
  });
  it('asks for PSRAM and then for firmware before Bluetooth control', () => {
    expect(whyNot(parseInfo(V1), 'bluetoothControl')).toContain('PSRAM');
    expect(whyNot(parseInfo({ ...V1, psram: true }), 'bluetoothControl')).toBe('Needs newer firmware.');
    expect(whyNot(parseInfo({ ...V1, psram: true, features: ['ble'] }), 'bluetoothControl')).toBeNull();
  });
  it('keeps the LED count inside what the board reports', async () => {
    const { c, sent } = await mask({ max_leds: 60 });
    await expect(c.setLights({ count: 61 })).rejects.toThrow('up to 60 LEDs');
    expect(sent).toEqual([]);
    await c.setLights({ count: 60 });
    expect(sent).toHaveLength(1);
  });
  it('warns when the app and mask are far apart', () => {
    expect(mismatch(parseInfo(V1))).toBeNull();
    expect(mismatch(parseInfo({ ...V1, build: 64 }))).toBeNull();
    expect(mismatch(parseInfo({ ...V1, build: 63 }))).toContain('Update the mask');
    expect(mismatch(parseInfo({ ...V1, protocol: 2 }))).toContain('Update the app');
  });
});
