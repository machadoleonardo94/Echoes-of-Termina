// PREVIEW ONLY. Not part of the firmware.
//
// portal.html and control.html talk to the board through /api/*. When they are
// opened from disk there is no board, so this file answers those calls with
// plausible sample data and leaves the page fully rendered for copy review.
// Delete this file, and the marked <script src="mock.js"> line in each page,
// before merging into wifi_portal.h.

(function () {
  if (location.protocol !== 'file:') return;

  var realFetch = window.fetch ? window.fetch.bind(window) : null;
  var boot = Math.floor(Date.now() / 1000);
  var nextAlarm = boot + 3 * 3600 + 17 * 60;

  function pad(n) { return (n < 10 ? '0' : '') + n; }

  function stamp() {
    var d = new Date();
    return d.getFullYear() + '-' + pad(d.getMonth() + 1) + '-' + pad(d.getDate()) +
      ' ' + pad(d.getHours()) + ':' + pad(d.getMinutes()) + ':' + pad(d.getSeconds());
  }

  function json(body, status) {
    return new Response(JSON.stringify(body), {
      status: status || 200,
      headers: { 'Content-Type': 'application/json' }
    });
  }

  function text(body) {
    return new Response(body, { status: 200, headers: { 'Content-Type': 'text/plain' } });
  }

  var RADIO = {
    active: true,
    starting: false,
    station: 'Lofi Radio',
    title: 'Late night mix',
    paused: false,
    url: 'https://stream.lofi.radio/live.mp3',
    heap: 168000,
    buf_size: 24000,
    buf_free: 9000,
    buf_filled: 15000,
    favorites: ['https://stream.lofi.radio/live.mp3', 'https://stream.lush.example/ambient.mp3', '']
  };

  var STATUS = {
    ip: '192.168.1.42',
    sd: true,
    net: 'sta',
    track: '/Echoes/Music/Sandrone/Black Swan.mp3',
    playing: false,
    rail_mv: 3800,
    batt_mv: 3800,
    batt_pct: 55,
    batt_state: 'discharging',
    volume: 70,
    leds: 144,
    bright: 100,
    budget: 1000,
    cap: 176,
    eff: 176,
    ma: 960,
    anim: 2,
    layout: 0,
    last_source: 'radio',
    radio: { active: true, station: 'Lofi Radio', paused: false, url: RADIO.url }
  };

  var ALARM = {
    enabled: true,
    hour: 7,
    minute: 0,
    source: '/Echoes/Music/Sandrone/Black Swan.mp3',
    volume: 80
  };

  var CLOCK = {
    epoch: boot,
    tz_name: 'America/Sao_Paulo',
    source: 'ntp',
    synced: true,
    valid: true,
    local: stamp(),
    last_sync: boot - 3600,
    next_alarm: nextAlarm,
    alarm: ALARM
  };

  var FILES = {
    '/Echoes': [
      { name: 'Music', path: '/Echoes/Music', isDir: true },
      { name: 'Lightshows', path: '/Echoes/Lightshows', isDir: true },
      { name: 'Messages', path: '/Echoes/Messages', isDir: true },
      { name: 'logs', path: '/Echoes/logs', isDir: true }
    ],
    '/Echoes/Music': [
      { name: 'Sandrone', path: '/Echoes/Music/Sandrone', isDir: true },
      { name: 'Black Swan.mp3', path: '/Echoes/Music/Black Swan.mp3', size: 5242880, playable: true },
      { name: 'Ashes of the Ninth.mp3', path: '/Echoes/Music/Ashes of the Ninth.mp3', size: 4718592, playable: true }
    ],
    '/Echoes/Music/Sandrone': [
      { name: 'Black Swan.mp3', path: '/Echoes/Music/Sandrone/Black Swan.mp3', size: 5242880, playable: true },
      { name: 'Black Swan.echoes', path: '/Echoes/Music/Sandrone/Black Swan.echoes', size: 65536, playable: true },
      { name: 'song.ini', path: '/Echoes/Music/Sandrone/song.ini', size: 312, playable: false }
    ],
    '/Echoes/Lightshows': [
      { name: 'Black Swan.echoes', path: '/Echoes/Lightshows/Black Swan.echoes', size: 65536, playable: true }
    ],
    '/Echoes/logs': [
      { name: '2026-12-08.log', path: '/Echoes/logs/2026-12-08.log', size: 9216, isDir: false },
      { name: '2026-12-07.log', path: '/Echoes/logs/2026-12-07.log', size: 8192, isDir: false }
    ]
  };

  var FIRMWARE = {
    board: 'echoes-v1',
    board_name: 'Echoes v1',
    fw: '1.4.2',
    build: 128,
    flash_mb: 4,
    psram: false,
    partition: 'two-app',
    ota: true,
    sd: true,
    manifest_url: 'https://example.com/echoes/latest.json',
    staged: {
      present: true,
      bytes: 1048576,
      version: '1.4.3',
      build: 129,
      sha256: '9f2c1ab4d7e05c63b8a41f0d2e57c6a9b3d8e1f4a7c0b5d2e9f6a3c8b1d4e7f0',
      ready: true,
      armed: false
    }
  };

  var INFO = {
    board: 'echoes-v1',
    board_name: 'Echoes v1',
    chip: 'ESP32-D0WD',
    flash_mb: 4,
    psram: false,
    ota: true,
    partition: 'two-app',
    fw: '1.4.2',
    build: 128,
    built: 'Dec  8 2026 14:02:11',
    mac: 'A4:CF:12:9E:03:7B',
    hostname: 'echoes',
    max_leds: 200,
    features: ['wifi', 'bt', 'sd', 'led', 'alarm'],
    manifest_url: 'https://example.com/echoes/latest.json',
    sd: true,
    sd_free_kb: 6291456,
    sd_total_kb: 31457280
  };

  var NET = {
    state: 'sta',
    ap: { up: true, ssid: 'Echoes', ip: '192.168.4.1', clients: 1 },
    sta: { up: true, ssid: 'Casa', ip: '192.168.1.42', rssi: -58 },
    slots: [{ n: 1, ssid: 'Casa' }, { n: 2, ssid: '' }],
    active: 0
  };

  var LOGS = { enabled: true, files: 2, bytes: 17408, oldest: '2026-12-07', free_kb: 128000 };

  var SOUNDS = {
    sd: true,
    dir: '/Echoes/Messages',
    voice: 'Sandrone',
    voices: ['Sandrone', 'Distorted'],
    cues: [
      { name: 'ap-up', present: true },
      { name: 'bt-up', present: true },
      { name: 'wifi-ok', present: true },
      { name: 'low-bat', present: false }
    ]
  };

  window.fetch = function (input, init) {
    var url = new URL(typeof input === 'string' ? input : input.url, location.href);
    if (url.pathname.indexOf('/api/') !== 0) {
      return realFetch ? realFetch(input, init) : Promise.reject(new Error('no network'));
    }
    var method = ((init && init.method) || 'GET').toUpperCase();
    var path = url.pathname;
    var arg = url.searchParams.get('path') || '';

    if (path === '/api/status') return Promise.resolve(json(STATUS));
    if (path === '/api/clock') return Promise.resolve(json(CLOCK));
    if (path === '/api/radio') return Promise.resolve(json(RADIO));
    if (path === '/api/firmware') return Promise.resolve(json(FIRMWARE));
    if (path === '/api/info') return Promise.resolve(json(INFO));
    if (path === '/api/net') return Promise.resolve(json(NET));
    if (path === '/api/logs') return Promise.resolve(json(LOGS));
    if (path === '/api/sounds') {
      return Promise.resolve(method === 'GET' ? json(SOUNDS) : text('Sandrone'));
    }
    if (path === '/api/stress') {
      return Promise.resolve(json({ enabled: false, running: false, leds: 144 }));
    }
    if (path === '/api/files') {
      var entries = FILES[arg] || [];
      return Promise.resolve(json({
        path: arg || '/Echoes',
        parent: arg === '/Echoes' ? '/Echoes' : '/Echoes',
        entries: entries
      }));
    }
    if (path === '/api/alarm/sources') {
      return Promise.resolve(json({
        sources: [
          { name: 'Black Swan.mp3', path: '/Echoes/Music/Sandrone/Black Swan.mp3', dir: 'Sandrone' },
          { name: 'Ashes of the Ninth.mp3', path: '/Echoes/Music/Ashes of the Ninth.mp3', dir: 'Music' }
        ]
      }));
    }
    if (path === '/api/clock/set' || path === '/api/alarm') {
      return Promise.resolve(json(CLOCK));
    }
    if (path === '/api/net/scan') {
      return Promise.resolve(json([
        { ssid: 'Casa', rssi: -58, enc: true },
        { ssid: 'Vizinhos', rssi: -71, enc: true },
        { ssid: 'Cafe do Zé', rssi: -83, enc: false }
      ]));
    }
    if (path === '/api/sdbench') {
      return Promise.resolve(json({
        ok: true,
        card_mb: 30400,
        write_kbps: 1240,
        read4k_kbps: 4100,
        read512_kbps: 3600,
        media_kbps: 6100,
        media: 'Black Swan.mp3',
        media_kb: 5120
      }));
    }
    if (path === '/api/cue') return Promise.resolve(text('ap-up'));
    return Promise.resolve(json({ ok: true }));
  };
})();
