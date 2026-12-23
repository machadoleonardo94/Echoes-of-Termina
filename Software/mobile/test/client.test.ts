import { describe, expect, it } from 'vitest';
import { MaskClient, findMask, normaliseAddress, parseInfo, parseStatus, trackTitle, type Transport } from '../src/client';
import { DEMO_ADDRESS, demoTransport } from '../src/demo';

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
    const c = new MaskClient(DEMO_ADDRESS, demoTransport(() => t));
    await expect(c.next()).rejects.toThrow('nothing is playing');
    await c.toggle((await c.status()).state);
    t = 5000;
    expect(await c.status()).toMatchObject({ state: 'playing', pos: 5, title: 'Clock Town' });
    await c.toggle('playing');
    t = 60000;
    expect(await c.status()).toMatchObject({ state: 'paused', pos: 5 });
    await c.toggle('paused');
    await c.next();
    expect(await c.status()).toMatchObject({ state: 'playing', title: 'Black Swan', pos: 0 });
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
