"""Build the webpage2 drafts from the legacy page literals.

Reads src/services/webpage_old.h (the pages as they were before the copy
rewrite), applies the changes listed below, and writes webpage2/portal.html and
webpage2/control.html. The installed pages in src/services/wifi_portal.h are
generated from those drafts by install_firmware.py.

Every patch is one visible string: the current text and its replacement. The
matcher ignores line wrapping and indentation, so a patch matches whether the
literal wraps the sentence over two lines or five.

Run: python webpage2/build_draft.py
"""

from __future__ import annotations

import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "src" / "services" / "webpage_old.h"
OUT = ROOT / "webpage2"

PAGES = (
    ("WEBPAGE_OLD_PORTAL_HTML", "portal.html"),
    ("WEBPAGE_OLD_CONTROL_HTML", "control.html"),
)

PREVIEW_TAG = (
    "<!-- PREVIEW ONLY: mock API for file:// viewing. "
    "Delete this line and mock.js when merging into wifi_portal.h. -->\n"
    '<script src="mock.js"></script>\n'
)

PORTAL = [
    # --- Now Playing / radio -------------------------------------------------
    (
        "stream label",
        '<label for="radio-url">Stream URL</label>',
        '<label for="radio-url">Stream link</label>',
    ),
    (
        "stream placeholder",
        'placeholder="http://host:8000/stream.mp3 or .m3u"',
        'placeholder="https://example.com/stream.mp3 or .m3u"',
    ),
    (
        "stream button",
        '<button class="btn play" id="radio-play">Play URL</button>',
        '<button class="btn play" id="radio-play">Play stream</button>',
    ),
    (
        "radio degraded note",
        "The hotspot has no internet, so a stream cannot open. Join a network in the "
        "control panel first &mdash; SD playback works either way.",
        "The hotspot has no internet, so a stream cannot open. Join a network in the "
        "control panel first; SD playback still works.",
    ),
    (
        "radio hint",
        "Three favorites are stored on the board. Radio keeps Wi-Fi on so this page "
        "stays reachable &mdash; a stream, unlike an SD track, cannot drop the radio. "
        "Use a direct audio URL: a web page such as lofi.radio or studio.lofigirl.com "
        "is not a stream.",
        "Three favorites are saved on the board. A stream keeps Wi-Fi on, so this page\n"
        "      stays reachable; an SD track can switch it off. Paste a direct audio link:\n"
        "      lofi.radio and studio.lofigirl.com are web pages, not streams.",
    ),
    # --- Volume and LED strip ------------------------------------------------
    (
        "volume note",
        "Audio level. The LED strip has its own separate brightness slider in the LED "
        "Strip card.",
        "Audio level. LED brightness is separate, in the LED Strip card.",
    ),
    (
        "budget label",
        '<label style="margin-top:10px" for="budget">Max current (300&ndash;2000 mA, '
        "LEDs at white)</label>",
        '<label style="margin-top:10px" for="budget">Max current (300&ndash;2000 mA at '
        "full white)</label>",
    ),
    (
        "animation options",
        '<option value="1">Audio envelope</option>\n    <option value="2">FFT spread</option>',
        '<option value="1">Level bar</option>\n'
        '    <option value="2">Frequency spectrum</option>',
    ),
    (
        "animation note",
        '<div class="note">A song\'s own .echoes lightshow always takes priority. '
        "Brightness is the strip's own level &mdash; it is independent of Volume. Max "
        "current caps the strip's worst-case white draw (60&nbsp;mA per LED), so a long "
        "strip may be capped below 100% brightness; raising it is what makes a long "
        "strip brighter. Pressing Play normally keeps Wi-Fi up; only a tight heap drops "
        "it.</div>",
        '<div class="note">A song\'s own .echoes lightshow always wins.</div>\n'
        "  <details>\n"
        "    <summary>Brightness, current and layout</summary>\n"
        '    <div class="note">Brightness is the strip\'s level, separate from Volume. '
        "Max current\n"
        "      caps the white draw at 60&nbsp;mA per LED, so a long strip can stay below "
        "100%\n"
        "      brightness; raise the cap for more light. Generated animations are "
        "remapped:\n"
        "      frequency from the centre out, level bar from bottom to top.</div>\n"
        "  </details>",
    ),
    (
        "layout label",
        '<label style="margin-top:10px">Mask layout (generated animations, 28-LED mask '
        "only)</label>",
        '<label style="margin-top:10px">Mask layout (28-LED mask only)</label>',
    ),
    (
        "layout options",
        '<option value="1">Mask A &mdash; eyes mid</option>\n'
        '    <option value="2">Mask B &mdash; eyes bass</option>\n'
        '    <option value="0" selected>Strip (no remap)</option>',
        '<option value="1">Mask A (eyes on mid frequencies)</option>\n'
        '    <option value="2">Mask B (eyes on bass)</option>\n'
        '    <option value="0" selected>Strip (no mask)</option>',
    ),
    (
        "layout note",
        "The generated animations are remapped: FFT by frequency, envelope "
        "bottom-to-top. A song's own .echoes lightshow always uses its authored "
        "addresses. Mask layouts need the 28-LED mask.",
        "Generated animations only. A .echoes lightshow always uses its own addresses.",
    ),
    (
        "layout test note",
        "Walks the FFT band pairs in order.",
        "Lights each band pair in turn.",
    ),
    # --- Alarm ---------------------------------------------------------------
    (
        "manual time label",
        "Manual date and time (device local time)",
        "Manual date and time (board clock)",
    ),
    (
        "alarm volume note",
        "Independent of the Volume card: music can be silent while the alarm is loud. "
        "0% makes the alarm silent.",
        "Separate from Volume: music can be silent while the alarm is loud. At 0% the\n"
        "    alarm is silent.",
    ),
    (
        "alarm behaviour note",
        '<div class="note">The alarm plays one song, then rings again every 10 minutes '
        "until you press either button. If the board is short of RAM, Wi-Fi turns off "
        "while it rings and this page comes back when you stop it. The alarm rings in "
        "Wi-Fi mode only.</div>",
        '<div class="note">One song, then it rings again every 10 minutes until you '
        "press a\n"
        "    button on the mask.</div>\n"
        "  <details>\n"
        "    <summary>Alarm and Wi-Fi</summary>\n"
        '    <div class="note">If RAM runs short, Wi-Fi turns off while it rings, and '
        "this page\n"
        "      comes back when you stop it. The alarm only rings in Wi-Fi mode.</div>\n"
        "  </details>",
    ),
    # --- SD card -------------------------------------------------------------
    (
        "upload folder placeholder",
        'placeholder="Song folder name (optional) &mdash; bundles all files into one '
        'folder"',
        'placeholder="Folder name (optional)"',
    ),
    (
        "sd card note",
        "Select multiple files for a full song pack (audio, .chart, .echoes, .ini, "
        "art). With a folder name they're bundled together; without, music goes to "
        "/Echoes/Music and .echoes to /Echoes/Lightshows.",
        "Pick several files for a full song pack: audio, .chart, .echoes, .ini and "
        "art.\n"
        "    Add a folder name to keep them together; otherwise audio goes to "
        "/Echoes/Music and\n"
        "    .echoes files to /Echoes/Lightshows.",
    ),
    ("rename button", ">Ren</button>", ">Rename</button>", 2),
    ("download button", ">Down</button>", ">Save</button>", 1),
    (
        "new folder button",
        'id="mkdirbtn">New Folder</button>',
        'id="mkdirbtn">New folder</button>',
    ),
    (
        "card track title",
        "'Only while a card track is playing'",
        "'Only while an SD track is playing'",
    ),
    # --- Status strings ------------------------------------------------------
    (
        "no source title",
        "'No source yet - play a file or a radio station first'",
        "'No source yet. Play a file or a radio station first'",
    ),
    (
        "playing wifi",
        "'Playing - Wi-Fi may be off; this page reconnects when the show ends'",
        "'Playing. Wi-Fi may be off; this page reconnects when the show ends'",
    ),
    (
        "time not set",
        "meta='Time not set - use Sync now or Set time';",
        "meta='Time not set. Use Sync now or Set time';",
    ),
    (
        "alarm needs clock",
        "'Alarm on - set the clock first'",
        "'Alarm on. Set the clock first'",
    ),
    (
        "ntp meta",
        "(d.source==='ntp' ? (d.synced?'NTP synced':'NTP stale')",
        "(d.source==='ntp' ? (d.synced?'internet time synced':'internet time stale')",
    ),
    (
        "clock meta separator",
        "meta=d.local+' - '+(d.source==='ntp'",
        "meta=d.local+' \\u00b7 '+(d.source==='ntp'",
    ),
    (
        "last sync separator",
        "meta+=' - last sync '+new Date(d.last_sync*1000).toLocaleString();",
        "meta+=' \\u00b7 last sync '+new Date(d.last_sync*1000).toLocaleString();",
    ),
    (
        "no music found",
        "No music found - upload a song first",
        "No music found. Upload a song first",
    ),
    (
        "alarm test starting",
        "'Alarm test starting - press a button to stop'",
        "'Alarm test starting. Press a button on the mask to stop'",
    ),
    (
        "alarm ringing",
        "'Alarm ringing - press a button to stop'",
        "'Alarm ringing. Press a button on the mask to stop'",
    ),
    (
        "requesting ntp",
        "textContent='Requesting NTP...';",
        "textContent='Asking the time server...';",
    ),
    (
        "ntp waiting",
        "textContent='NTP requested - waiting for a fix...';",
        "textContent='Asked the time server; waiting for an answer...';",
    ),
    (
        "offline main",
        "'Offline - the board may be playing; retrying every 3 s'",
        "'Offline. The board may be playing; retrying every 3 s'",
    ),
    (
        "playing reconnects",
        "'Playing - the page reconnects if Wi-Fi had to go'",
        "'Playing. The page reconnects if Wi-Fi had to go'",
    ),
    (
        "play ram message",
        "'<span class=\"empty\">If the board needs the RAM, Wi-Fi switches off so the '+\n"
        "    'decoder can claim it &mdash; the track keeps playing.</span>'",
        "'<span class=\"empty\">If RAM runs short, Wi-Fi switches off. The track keeps '+\n"
        "    'playing.</span>'",
    ),
    (
        "upload progress",
        "upState('Sending '+fmt(e.loaded)+' of '+fmt(e.total)+' - '+fmt(rate)+'/s','note');",
        "upState('Sending '+fmt(e.loaded)+' of '+fmt(e.total)+' at '+fmt(rate)+'/s','note');",
    ),
    (
        "upload done",
        "upSettle('Done - '+files.length",
        "upSettle('Done. '+files.length",
    ),
    (
        "upload sent",
        "upState('Sent - writing to the card...','note');",
        "upState('Sent. Writing to the card...','note');",
    ),
    (
        "upload failed left",
        "' ('+(files.length-i-1)+' file(s) left - press Upload to retry them)'",
        "' ('+(files.length-i-1)+' left; press Upload to retry)'",
    ),
    (
        "upload lost board",
        "'Lost the board on '+shortName(f.name)+' (brownout or Wi-Fi drop); '+",
        "'Lost the board during '+shortName(f.name)+' (brownout or Wi-Fi drop). '+",
    ),
    (
        "upload stalled",
        "'Stalled on '+shortName(f.name)+' - no bytes for 2 min, so the upload was '+\n"
        "        'dropped. '+(files.length-i-1)+' file(s) left.'",
        "'Stalled on '+shortName(f.name)+': no data for 2 minutes, so the upload '+\n"
        "        'was dropped. '+(files.length-i-1)+' left.'",
    ),
    (
        "led cap note full",
        "capNote='Brightness <b>100%</b>: the '+d.leds+'-LED cap at this budget is <b>'+\n"
        "          d.cap+'/255</b> (~'+capPct+'%), roughly <b>'+d.ma+' mA</b> worst case.';",
        "capNote='At <b>100%</b> brightness, '+d.leds+' LEDs run at <b>'+d.cap+'/255</b> (~'+\n"
        "          capPct+'%), worst case <b>'+d.ma+' mA</b>.';",
    ),
    (
        "led cap note dimmed",
        "capNote='Brightness <b>'+bright+'%</b> of the '+d.leds+'-LED cap at this budget (<b>'+\n"
        "          d.cap+'/255</b>): output <b>'+eff+'/255</b> (~'+effPct+'%), roughly <b>'+\n"
        "          d.ma+' mA</b> worst case.';",
        "capNote='<b>'+bright+'%</b> brightness on '+d.leds+' LEDs runs at <b>'+eff+'/255</b> (~'+\n"
        "          effPct+'%), worst case <b>'+d.ma+' mA</b>.';",
    ),
    (
        "upload lost board tail",
        "(files.length-i-1)+' file(s) left.'",
        "(files.length-i-1)+' left.'",
    ),
    (
        "choose files",
        "alert('Choose file(s) first')",
        "alert('Choose files first')",
    ),
    (
        "radio buffer",
        "buf='<br><span class=\"empty\">Input ring: '+(d.buf_filled/1000).toFixed(1)+' / '+\n"
        "        (d.buf_size/1000).toFixed(1)+' KB buffered ('+freeTxt+')'+\n"
        "        (d.psram===false?' &middot; no PSRAM':'')+'</span>';",
        "buf='<br><span class=\"empty\">Buffer: '+(d.buf_filled/1000).toFixed(1)+' of '+\n"
        "        (d.buf_size/1000).toFixed(1)+' KB ('+freeTxt+')</span>';",
    ),
    (
        "radio no psram",
        "} else if(d.psram===false){\n"
        "      buf='<br><span class=\"empty\">No PSRAM: the stream runs from internal RAM.</span>';\n"
        "    }",
        "}",
    ),
    (
        "heap label",
        "(d.heap?' &middot; '+Math.round(d.heap/1024)+' KB heap':'')",
        "(d.heap?' &middot; '+Math.round(d.heap/1024)+' KB free RAM':'')",
    ),
    (
        "files failed",
        "'<span class=\"empty\">Failed to load files</span>'",
        "'<span class=\"empty\">Could not load files</span>'",
    ),
    (
        "enter stream url",
        "alert('Enter a stream URL first.')",
        "alert('Paste a stream link first.')",
    ),
    (
        "type url first",
        "alert('Type a URL in the field first.')",
        "alert('Paste a stream link first.')",
    ),
    (
        "stopped url",
        "'<span class=\"empty\">Stopped - '+esc(d.url)+'</span>'",
        "'<span class=\"empty\">Stopped: '+esc(d.url)+'</span>'",
    ),
    (
        "alarm source label",
        "o.textContent=shortName(s.name)+' - '+s.dir;",
        "o.textContent=shortName(s.name)+' \\u00b7 '+s.dir;",
    ),
    (
        "radio title label",
        "line+=' - '+d.title;",
        "line+=' \\u00b7 '+d.title;",
    ),
]

CONTROL = [
    # --- Shared style --------------------------------------------------------
    (
        "details style",
        "</style></head>",
        "details{border-top:1px solid #1e1e1e;margin-top:12px;padding-top:10px}\n"
        "summary{cursor:pointer;color:#99ddff;font-size:.8rem}\n"
        "details[open] summary{margin-bottom:8px}\n"
        "</style></head>",
    ),
    # --- Device status: battery gauge ---------------------------------------
    (
        "battery metric comment",
        "// Millivolts are the source value; the rail drives the 3V3 regulator, so a\n"
        "  // value under ~3.5 V is worth a colour, and under 3.3 V means the cell is\n"
        "  // effectively empty. The board may sit on USB (rail ~5 V) during a bench run.",
        "// Millivolts are the cell (V1 reads V_REG); under ~3.5 V is worth a colour,\n"
        "  // and under 3.3 V means the cell is effectively empty.",
    ),
    (
        "battery metric label",
        '<div class="k">Rail voltage</div>',
        '<div class="k">Battery</div>',
    ),
    (
        "battery metric",
        "var mv=Number(d.rail_mv)||0;\n"
        "  var rail=document.getElementById('m-rail');\n"
        "  rail.innerHTML=mv?(mv+' <small>mV</small>'):'&mdash;';\n"
        "  rail.className='v'+(mv&&mv<3300?' err':mv&&mv<3500?' warn':'');",
        "var mv=(d.batt_mv===undefined?Number(d.rail_mv):Number(d.batt_mv))||0;\n"
        "  var pct=(d.batt_pct===undefined?-1:Number(d.batt_pct));\n"
        "  var bstate=d.batt_state||'';\n"
        "  var rail=document.getElementById('m-rail');\n"
        "  var rtext;\n"
        "  if(!mv) rtext='&mdash;';\n"
        "  else if(pct>=0){\n"
        "    rtext=pct+'% <small>'+mv+' mV';\n"
        "    if(bstate && bstate!=='unknown') rtext+=' &middot; '+bstate;\n"
        "    rtext+='</small>';\n"
        "  } else rtext=mv+' <small>mV</small>';\n"
        "  rail.innerHTML=rtext;\n"
        "  rail.className='v'+(mv&&mv<3300?' err':mv&&mv<3500?' warn':'');",
    ),
    # --- Network -------------------------------------------------------------
    (
        "ssid placeholder",
        'placeholder="Network name (SSID)"',
        'placeholder="Network name"',
    ),
    (
        "hotspot note",
        '<div class="note" style="margin-top:8px">The hotspot is always up: '
        "<b>Echoes</b> at\n"
        "    <b>192.168.4.1</b>, WPA2. Once a saved network answers, the console is "
        "also on the\n"
        "    LAN and the clock syncs from it. There is no login on this console "
        "&mdash; the\n"
        "    hotspot password is the only gate, so change it before the mask goes on "
        "a wall.</div>",
        '<div class="note" style="margin-top:8px">The hotspot is always up at '
        "<b>192.168.4.1</b>\n"
        "    (<b>Echoes</b>, WPA2). When a saved network answers, the console joins "
        "the LAN too\n"
        "    and the clock syncs. There is no login: the hotspot password is the only "
        "gate, so\n"
        "    change it before the mask goes on a wall.</div>",
    ),
    (
        "hotspot details",
        '<details style="margin-top:10px">\n'
        '    <summary class="note" style="cursor:pointer">Hotspot name and password</summary>',
        "<details>\n"
        "    <summary>Hotspot name and password</summary>",
    ),
    (
        "hotspot credentials note",
        "Applying drops every client, including this page. Reconnect to the\n"
        "      new name. An empty password keeps the current one &mdash; the hotspot "
        "is never\n"
        "      opened.",
        "Applying this drops every client, including this page. Reconnect to the new\n"
        "      name. Leave the password empty to keep the current one; the hotspot is "
        "never open.",
    ),
    # --- Diagnostics ---------------------------------------------------------
    (
        "logs note",
        '<div class="note">One file per day in <b>/Echoes/logs</b>: boot reason, time '
        "fixes\n"
        "    and device state changes. Off by default &mdash; nothing is written until "
        "you\n"
        "    enable it. Download individual days in the card below, or manage the "
        "folder\n"
        "    from the main window's SD Card browser. Serial timestamps are always "
        "on.</div>",
        '<div class="note">One file per day in <b>/Echoes/logs</b>: boot reason, time '
        "fixes\n"
        "    and device state changes. Off by default, so nothing is written until you\n"
        "    enable it. Download single days below, or manage the folder from the SD\n"
        "    Card browser on the main window. The serial log always keeps "
        "timestamps.</div>",
    ),
    (
        "sd benchmark",
        '<div class="note" style="margin-top:10px"><b>SD card throughput</b></div>\n'
        '  <div class="ctl" style="margin-top:6px">\n'
        '    <button class="btn" id="sdbench-run">Benchmark SD</button>\n'
        "  </div>\n"
        '  <div class="note" id="sdbench-out">Writes a 512 KB test file, reads it back '
        "in 4 KB and\n"
        "    512 B chunks, then times the largest media file. Takes a few seconds, and "
        "only runs\n"
        "    with no track, <b>internet radio</b> or lightshow playing. That radio is "
        "the web\n"
        "    stream, not Wi-Fi &mdash; stopping it leaves this page connected. Press "
        "<b>Stop</b>\n"
        "    in Now Playing first.</div>",
        '<details style="margin-top:12px">\n'
        "    <summary>SD card throughput</summary>\n"
        '    <div class="ctl" style="margin-top:6px">\n'
        '      <button class="btn" id="sdbench-run">Benchmark SD</button>\n'
        "    </div>\n"
        '    <div class="note" id="sdbench-out">Writes a 512 KB test file, reads it '
        "back in\n"
        "      4 KB and 512 B chunks, then times the largest media file. Takes a few\n"
        "      seconds and needs the card idle: no track, no internet radio, no\n"
        "      lightshow. The radio here is the web stream, so stopping it keeps this\n"
        "      page connected. Press <b>Stop</b> in Now Playing "
        "first.</div>\n"
        "  </details>",
    ),
    (
        "polling note",
        '<div class="note" style="margin-top:8px">This page polls the board in the\n'
        "    background, and a poll is <b>not</b> activity: the radio drops five "
        "minutes after\n"
        "    your last click, and the page goes offline with it. Press the mask (or "
        "hold\n"
        "    PROG) and the console comes back; this page reconnects on its own.</div>",
        '<div class="note" style="margin-top:8px">This page polls the board in the '
        "background,\n"
        "    and a poll does not count as activity: the radio drops five minutes after "
        "your\n"
        "    last click and the page goes offline with it. Press the mask (or hold "
        "PROG) to\n"
        "    bring the console back; the page reconnects on its own.</div>",
    ),
    # --- Download logs -------------------------------------------------------
    (
        "log files note",
        '<div class="note">Downloads are served from the card at\n'
        "    <code>/Echoes/logs</code>; nothing is compressed or rewritten on the "
        "board.\n"
        '    A .log file may open in the browser &mdash; use "Save link as" if it '
        "does.</div>",
        '<div class="note">Files come straight from <code>/Echoes/logs</code> on the '
        "card;\n"
        '    nothing is compressed or rewritten. A .log file may open in the browser; '
        'use\n'
        '    "Save link as" if it does.</div>',
    ),
    # --- Updates -------------------------------------------------------------
    (
        "update note",
        '<div class="note" style="margin-top:8px">Check reads the manifest from this '
        "browser\n"
        "    (so the browser, not the board, does the TLS work); Provide .bin uploads "
        "a file from\n"
        "    this phone or computer over the LAN. Neither installs anything. <b>Install "
        "update</b>\n"
        "    arms the staged image and reboots, and only then does the board verify "
        "board, size and\n"
        "    SHA-256 before writing the inactive slot. Keep this page open while an "
        "upload runs.</div>",
        '<div class="note" style="margin-top:8px">Check reads the manifest in this '
        "browser, so\n"
        "    the browser does the TLS work. Provide .bin uploads a file from this "
        "device.\n"
        "    Neither installs anything; <b>Install update</b> does.</div>\n"
        "  <details>\n"
        "    <summary>How the update is checked</summary>\n"
        '    <div class="note">The browser passes board, build, size and SHA-256 with '
        "the\n"
        "      upload. The board checks board, size and SHA-256 before it writes the\n"
        "      inactive slot, so a bad download never boots. Keep this page open while an\n"
        "      upload runs.</div>\n"
        "  </details>",
    ),
    # --- Mode ----------------------------------------------------------------
    (
        "mode state",
        '<div id="mode-state" class="stat">Wi-Fi mode &mdash; this console is the only '
        "screen it has</div>",
        '<div id="mode-state" class="stat">Wi-Fi mode. This page is the only screen the '
        "mask has</div>",
    ),
    (
        "mode note",
        "In Bluetooth mode there is no Wi-Fi and no console: the mask is a\n"
        "    speaker until you <b>triple-click</b> it. Switching restarts the board.",
        "In Bluetooth mode there is no Wi-Fi and no console. The mask is a\n"
        "    speaker until you <b>triple-click</b> it. Switching restarts the board.",
    ),
    # --- Power ---------------------------------------------------------------
    (
        "power note",
        "<div class=\"note\">Reboot restarts the board. <b>Sleep</b> is the same quiet "
        "state as\n"
        "    holding PROG for four seconds: audio, radios and lights stop, the hourly "
        "cell check\n"
        "    runs, and a touch on the mask wakes it; an armed alarm still rings. "
        "<b>Power off</b>\n"
        "    drops the latch &mdash; a real supply cut. On battery and USB the board "
        "<b>stays\n"
        "    off</b>; press the button to power it back on. Cutting Q1 starves U2, so "
        "a\n"
        "    brownout-detector line at the cut is expected; Q3 blocks the 5&nbsp;V "
        "backfeed.\n"
        "    <b>Sleep keeps an armed alarm; Power off does not</b> &mdash; if an alarm "
        "is armed,\n"
        "    the power-off request asks again before the latch drops. The latch drops\n"
        "    5&nbsp;s after the request so the log and the page finish first.</div>\n"
        '  <div class="ctl" style="margin-top:10px">\n'
        '    <button class="btn" id="pwr-reboot">Reboot</button>\n'
        '    <button class="btn" id="pwr-sleep">Sleep</button>\n'
        '    <button class="btn del" id="pwr-off">Power off</button>\n'
        "  </div>\n"
        '  <div class="note" id="pwr-note">&nbsp;</div>',
        '<div class="note">Reboot restarts the board. <b>Sleep</b> is the quiet state '
        "you also\n"
        "    get by holding PROG for four seconds: audio, radios and lights stop, the\n"
        "    hourly cell check keeps running, and a touch on the mask wakes it. An "
        "armed\n"
        "    alarm still rings.</div>\n"
        '  <div class="ctl" style="margin-top:10px">\n'
        '    <button class="btn" id="pwr-reboot">Reboot</button>\n'
        '    <button class="btn" id="pwr-sleep">Sleep</button>\n'
        '    <button class="btn del" id="pwr-off">Power off</button>\n'
        "  </div>\n"
        '  <div class="note" id="pwr-note">&nbsp;</div>\n'
        "  <details>\n"
        "    <summary>About power off</summary>\n"
        '    <div class="note"><b>Power off</b> decouples the battery. The board stays '
        "off on\n"
        "      battery and USB and needs a cold boot to return: press the button.</div>\n"
        '    <div class="note">Sleep keeps an armed alarm; power off does not. If an '
        "alarm\n"
        "      is armed, the request asks again before the latch drops. The latch drops\n"
        "      5&nbsp;s after the request, so the log and the page finish first.</div>\n"
        '    <div class="note">Cutting Q1 starves U2, so a brownout-detector line at '
        "the cut\n"
        "      is expected; Q3 blocks the 5&nbsp;V backfeed.</div>\n"
        "  </details>",
    ),
    # --- Sounds --------------------------------------------------------------
    (
        "sounds note",
        '<div class="note">Every directory under <b>/Echoes/Messages/</b> is a pack, '
        "listed here as it\n"
        "    is found — nothing needs rebuilding to add one. Each holds "
        "<b>&lt;cue&gt;.pcm</b>,\n"
        "    44.1 kHz mono 16-bit. A cue a pack does not have falls back to its tone, "
        "so a partial\n"
        "    pack is always usable. Convert masters with\n"
        "    <code>python tools/make_cue_assets.py</code>; nothing on this board "
        "decodes MP3 for a cue.</div>",
        '<div class="note">Every folder under <b>/Echoes/Messages/</b> is a pack, '
        "listed as soon\n"
        "    as it appears. A cue a pack does not have falls back to its tone, so a "
        "partial\n"
        "    pack still works.</div>\n"
        "  <details>\n"
        "    <summary>Pack format</summary>\n"
        '    <div class="note">Each pack holds <b>&lt;cue&gt;.pcm</b> at 44.1 kHz mono '
        "16-bit.\n"
        "      Convert masters with <code>python tools/make_cue_assets.py</code>; "
        "nothing on\n"
        "      the board decodes MP3 for a cue.</div>\n"
        "  </details>",
    ),
    # --- Technical data and bench -------------------------------------------
    (
        "technical note",
        '<div class="note">Raw identity from /api/info and /api/firmware; the update\n'
        "    manifest uses the same board and build fields. Nothing here is "
        "editable.</div>",
        '<div class="note">Values come from /api/info and /api/firmware. The update\n'
        "    manifest uses the same board and build fields. Nothing here is "
        "editable.</div>",
    ),
    (
        "stress note",
        '<div class="note">Ramps one load at a time and records where V_REG gives up. '
        "The board\n"
        "    <b>drops Wi-Fi</b> for the run; this page reconnects and reads the result. "
        "V_REG\n"
        "    only; the 3V3 rail is not measured.</div>",
        '<div class="note">Ramps one load at a time and records where V_REG drops out. '
        "The board\n"
        "    drops Wi-Fi for the run; this page reconnects and shows the result. "
        "Measures\n"
        "    V_REG only, not the 3V3 rail.</div>",
    ),
    # --- Confirm dialogs -----------------------------------------------------
    (
        "mode confirm",
        "'Switch to Bluetooth?\\n\\nThe console disappears until you triple-click the "
        "mask.\\n\\nContinue?'",
        "'Switch to Bluetooth?\\n\\nThis page disappears until you triple-click the "
        "mask. The board restarts.\\n\\nContinue?'",
    ),
    (
        "reboot confirm",
        "'Restart the board now?\\n\\nThe console drops for a few seconds and reconnects "
        "by itself.'",
        "'Restart the board now?\\n\\nThis page drops for a few seconds and reconnects "
        "by itself.'",
    ),
    (
        "sleep confirm",
        "'Sleep?\\n\\nAudio, radios and lights stop. Touch the mask to wake it again. An "
        "armed alarm will still ring.'",
        "'Sleep?\\n\\nAudio, radios and lights stop. Touch the mask to wake it. An armed "
        "alarm still rings.'",
    ),
    (
        "power off confirm",
        "'Power off?\\n\\nThe latch drops and the board turns off on battery and USB. "
        "Press the button to power it back on. A brownout-detector line at the cut is "
        "expected (Q1 cut starves U2); Q3 blocks the 5 V backfeed.\\n\\nContinue?'",
        "'Power off?\\n\\nDecouples the battery. The board stays off until you press the "
        "button. An armed alarm will not ring.\\n\\nContinue?'",
    ),
    (
        "powering off note",
        "'Powering off — the latch drops in 5 s. Press the button to power it back on.'",
        "'Powering off. The latch drops in 5 s; press the button to power it back on.'",
        2,
    ),
    (
        "power off cancelled",
        "'Power off cancelled — the alarm stays armed.'",
        "'Power off cancelled. The alarm stays armed.'",
    ),
    # --- Status strings ------------------------------------------------------
    (
        "status note playing",
        "'A show is running; playback state is reported from the device.'",
        "'A show is running; the board reports playback state.'",
    ),
    (
        "offline control",
        "'Offline - the board may be playing or unreachable; retrying...'",
        "'Offline. The board may be playing or unreachable; retrying...'",
    ),
    (
        "net hotspot only",
        "'Hotspot only &mdash; no saved network is answering'",
        "'Hotspot only. No saved network is answering'",
    ),
    (
        "net radio off",
        "'Radio off (idle) &mdash; a press brings it back'",
        "'Radio off (idle). A press brings it back'",
    ),
    (
        "net unreachable",
        "'Board unreachable — reconnect to Echoes and reload.'",
        "'Board unreachable. Reconnect to Echoes and reload.'",
    ),
    (
        "scan failed",
        "'Scan failed — the radio may be off.'",
        "'Scan failed. The radio may be off.'",
    ),
    (
        "name filled",
        "'Name filled in — type the password and save.'",
        "'Name filled in. Type the password and save.'",
    ),
    (
        "saved to slot",
        "' — trying it now.'",
        "'. Trying it now.'",
    ),
    (
        "hotspot restarting",
        "'Hotspot restarting — reconnect to the new name.'",
        "'Hotspot restarting. Reconnect to the new name.'",
    ),
    (
        "switching mode",
        "'Switching — the board restarts. Triple-click the mask to come back.'",
        "'Switching. The board restarts; triple-click the mask to come back.'",
    ),
    (
        "rebooting",
        "'Rebooting — this page will reconnect.'",
        "'Rebooting. This page reconnects shortly.'",
    ),
    (
        "sleeping",
        "'Sleeping — touch the mask to wake it.'",
        "'Sleeping. Touch the mask to wake it.'",
    ),
    (
        "no log files",
        "No log files yet - enable logging above.",
        "No log files yet. Enable logging above.",
    ),
    (
        "logs meta separator",
        "(d.enabled?'on':'off')+' \\u2014 '+d.files+' file(s), '+size;",
        "(d.enabled?'on':'off')+' \\u00b7 '+d.files+(d.files===1?' file':' files')+', '+size;",
    ),
    (
        "sdbench running",
        "'Running \\u2014 writing 512 KB, then reading it back\\u2026'",
        "'Running: writing 512 KB, then reading it back\\u2026'",
    ),
    (
        "sdbench result",
        "var s='Card '+d.card_mb+' MB \\u2014 write '+d.write_kbps+' KB/s';",
        "var s='Card '+d.card_mb+' MB: write '+d.write_kbps+' KB/s';",
    ),
    (
        "stress running",
        "'Running — Wi-Fi drops; the page reconnects when it is over.'",
        "'Running. Wi-Fi drops; the page reconnects when it is over.'",
    ),
    (
        "stress started",
        "'Started — Wi-Fi is about to drop.'",
        "'Started. Wi-Fi is about to drop.'",
    ),
    (
        "stress modes",
        "'AUDIO — both 4 Ω channels will play a tone'",
        "'AUDIO: both 4 Ω channels will play a tone'",
    ),
    (
        "stress both",
        "'BOTH — the mask ramps while both 4 Ω channels play (loud, maximum stress)'",
        "'BOTH: the mask ramps while both 4 Ω channels play (loud, maximum stress)'",
    ),
    (
        "stress lights",
        "'LIGHTS — the mask ramps, silent'",
        "'LIGHTS: the mask ramps, silent'",
    ),
    (
        "log files meta",
        "meta.textContent=logFiles.length+' file(s), '+fmt(total)+' total.';",
        "meta.textContent=logFiles.length+(logFiles.length===1?' file':' files')+', '+fmt(total)+' total.';",
    ),
    (
        "no packs",
        "'No packs found in ' + d.dir + ' — tones only.'",
        "'No packs found in ' + d.dir + '. Tones only.'",
    ),
    (
        "fw armed",
        "'<br><span class=\"ok\">Armed</span> &mdash; the next boot will apply it.'",
        "'<br><span class=\"ok\">Armed</span>. The next boot applies it.'",
    ),
    (
        "fw verified",
        "'<br><span class=\"ok\">Metadata verified</span> &mdash; ready to install.'",
        "'<br><span class=\"ok\">Metadata verified</span>. Ready to install.'",
    ),
    (
        "fw not ready",
        "'<br><span class=\"err\">Not ready ('+esc(st.reason||'incomplete')+')</span> "
        "&mdash; stage it again.'",
        "'<br><span class=\"err\">Not ready ('+esc(st.reason||'incomplete')+')</span>. "
        "Stage it again.'",
    ),
    (
        "fw staged ready",
        "'Image staged and ready. Press Install update when you are ready.'",
        "'Image staged and ready. Press Install update.'",
    ),
    (
        "fw loading",
        "'Firmware identity is still loading; try again in a moment.'",
        "'Firmware identity is still loading. Try again in a moment.'",
    ),
    (
        "fw no sha",
        "'<span class=\"err\">No SHA-256 in manifest &mdash; internet install disabled.</span>'",
        "'<span class=\"err\">No SHA-256 in the manifest; internet install disabled.</span>'",
    ),
]


def extract(source: str, name: str) -> str:
    pattern = (
        r"static const char " + name + r'\[\] = R"rawliteral\((.*?)\)rawliteral";'
    )
    match = re.search(pattern, source, re.S)
    if match is None:
        raise SystemExit(f"[draft] could not find {name} in {SOURCE}")
    return match.group(1)


def apply_patch(text: str, page: str, label: str, old: str, new: str, count: int) -> str:
    # Match word by word so the patch does not depend on the literal's line wrapping.
    pattern = r"\s+".join(re.escape(token) for token in old.split())
    hits = re.findall(pattern, text)
    if len(hits) != count:
        raise SystemExit(
            f"[draft] {page} / {label}: expected {count} match(es), found {len(hits)}\n"
            f"        looked for: {old[:90]!r}"
        )
    return re.sub(pattern, lambda _m: new, text, count=count)


def main() -> int:
    source = SOURCE.read_text(encoding="utf-8")
    OUT.mkdir(exist_ok=True)

    for name, filename in PAGES:
        page = extract(source, name)
        patches = PORTAL if name == "WEBPAGE_OLD_PORTAL_HTML" else CONTROL
        before = len(page)

        for label, old, new, *rest in patches:
            count = rest[0] if rest else 1
            page = apply_patch(page, filename, label, old, new, count)

        page = apply_patch(
            page,
            filename,
            "preview mock",
            "<script>\nfunction esc(s)",
            PREVIEW_TAG + "<script>\nfunction esc(s)",
            1,
        )

        (OUT / filename).write_text(page, encoding="utf-8", newline="\n")
        print(f"[draft] {filename}: {before} -> {len(page)} chars, {len(patches)} patches")

    return 0


main()
