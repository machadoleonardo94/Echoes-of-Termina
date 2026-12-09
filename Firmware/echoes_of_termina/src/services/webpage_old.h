// Legacy console pages, kept while webpage2 is tested on the board.
//
// Exactly the two literals that wifi_portal.h served before the copy
// rewrite. Nothing includes this file: it is a snapshot, not a build input.
// To go back, copy a literal back over its counterpart in wifi_portal.h and
// rerun python tools/build_web.py.
#pragma once

static const char WEBPAGE_OLD_PORTAL_HTML[] = R"rawliteral(
<!DOCTYPE html><html lang="en"><head>
<meta charset="UTF-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Echoes of Termina</title>
<style>
*{box-sizing:border-box;margin:0;padding:0}
body{font-family:system-ui,sans-serif;background:#0d0d0d;color:#ddd;padding:20px;max-width:640px;margin:auto}
h1{color:#88ccee;margin-bottom:20px;font-size:1.4rem;letter-spacing:.04em}
.top{display:flex;justify-content:space-between;align-items:flex-start;gap:12px;flex-wrap:wrap;margin-bottom:20px}
.top h1{margin:0}
.sub{font-size:.75rem;color:#666;margin-top:5px;line-height:1.5}
.navbtn{display:inline-block;border:1px solid #2f5a6d;border-radius:5px;padding:6px 11px;color:#99ddff;text-decoration:none;font-size:.78rem;white-space:nowrap}
.navbtn:hover{background:#0f2630}
.card{background:#161616;border:1px solid #252525;border-radius:8px;padding:16px;margin-bottom:14px}
h2{color:#99ddff;font-size:0.8rem;margin-bottom:12px;text-transform:uppercase;letter-spacing:.08em}
.row{display:flex;justify-content:space-between;align-items:center;padding:7px 0;border-bottom:1px solid #1e1e1e}
.row:last-child{border-bottom:none}
.fname{font-size:0.85rem;cursor:pointer;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
.row>span{min-width:0}
.dirname{color:#aadcff}
.fsize{color:#555;font-size:0.75rem;margin-left:6px;white-space:nowrap}
.btn{border:1px solid;border-radius:4px;padding:3px 10px;cursor:pointer;font-size:0.78rem;background:transparent;transition:background .15s;margin-left:6px;color:#ccc;border-color:#444}
.btn:hover{background:#ffffff14}
.btn:disabled{opacity:.4;cursor:not-allowed}
.btn:disabled:hover{background:transparent}
.play{color:#4c4;border-color:#4c4}
.play:hover{background:#4c4a18}
.del{color:#cc3355;border-color:#cc3355}
.del:hover{background:#cc335518}
label{color:#aaa;font-size:0.85rem;display:block;margin-bottom:6px}
input[type=range]{width:100%;accent-color:#88ccee;cursor:pointer}
input[type=text],input[type=number],input[type=file],input[type=time],input[type=datetime-local],select{width:100%;max-width:100%;background:#0d0d0d;border:1px solid #333;border-radius:4px;color:#ddd;padding:6px;margin-bottom:8px;font-size:0.85rem}
.stat{font-size:0.82rem;color:#888;line-height:2}
.empty{color:#444;font-style:italic;font-size:0.85rem}
b{color:#bbb}
.ok{color:#4c4}
.err{color:#c44}
.ctl{display:flex;gap:6px;flex-wrap:wrap}
.ctl .btn{margin-left:0}
.crumb{font-size:0.85rem;color:#99ddff;word-break:break-all}
.note{font-size:0.75rem;color:#555;margin-top:6px}
.clockrow{display:flex;justify-content:space-between;align-items:flex-start;gap:12px;flex-wrap:wrap}
.clock{font-size:2.1rem;line-height:1.1;font-weight:600;letter-spacing:.06em;color:#e8f4ff;font-variant-numeric:tabular-nums}
.clockmeta{font-size:0.75rem;color:#777;margin-top:6px;line-height:1.6;overflow-wrap:anywhere}
.alarmgrid{display:grid;grid-template-columns:minmax(0,auto) minmax(0,1fr);gap:8px 10px;align-items:center;margin-top:12px;padding-top:12px;border-top:1px solid #1e1e1e}
.alarmgrid>*{min-width:0}
.alarmgrid label{display:block;margin:0;font-size:0.8rem;color:#aaa}
.alarmgrid input[type=time],.alarmgrid select{margin:0;min-width:0;max-width:100%}
.switch{display:flex;align-items:center;gap:7px;color:#aaa;font-size:.85rem;margin:0}
.switch input{width:auto;margin:0;accent-color:#88ccee}
.note{overflow-wrap:anywhere}
.note.err{color:#c44}
.note.ok{color:#4c4}
.upbar{height:6px;background:#1e1e1e;border-radius:3px;overflow:hidden;margin:6px 0}
.upfill{height:100%;width:0;background:#88ccee;transition:width .12s}
.tag{font-size:.62rem;color:#cc9a33;border:1px solid #55401c;border-radius:3px;padding:1px 5px;vertical-align:middle;letter-spacing:.03em;text-transform:none;margin-left:4px}
code{font-family:ui-monospace,monospace;font-size:.72rem;color:#aadcff;overflow-wrap:anywhere}
details{border-top:1px solid #1e1e1e;margin-top:14px;padding-top:12px}
summary{cursor:pointer;color:#99ddff;font-size:.85rem;letter-spacing:.02em}
summary .tag{margin-left:2px}
details[open] summary{margin-bottom:10px}
</style></head>
<body>
<header class="top">
  <div>
    <h1>&#9670; Echoes of Termina</h1>
    <div class="sub" id="linkstate">Connecting&hellip;</div>
  </div>
  <a class="navbtn" href="/control">Control panel &rarr;</a>
</header>

<div class="card">
  <h2>Now Playing</h2>
  <div id="np" class="stat"><span class="empty">Stopped</span></div>
  <div class="ctl" style="margin-top:10px">
    <button class="btn" id="prev" disabled>&lt;&lt; Prev</button>
    <button class="btn play" id="pp" disabled>Play</button>
    <button class="btn" id="stop" disabled>Stop</button>
    <button class="btn" id="next" disabled>Next &gt;&gt;</button>
  </div>
  <details id="radio-details">
    <summary>Internet radio <span class="tag">experimental</span></summary>
    <label for="radio-url">Stream URL</label>
    <input type="text" id="radio-url" placeholder="http://host:8000/stream.mp3 or .m3u" autocomplete="off" spellcheck="false">
    <div class="note err" id="radio-degraded" hidden>The hotspot has no internet, so a
      stream cannot open. Join a network in the control panel first &mdash; SD playback
      works either way.</div>
    <div class="ctl">
      <button class="btn play" id="radio-play">Play URL</button>
    </div>
    <div id="radio-state" class="note">Idle</div>
    <div id="radio-favs" style="margin-top:10px"></div>
    <div class="note" id="radio-hint">Three favorites are stored on the board. Radio keeps
      Wi-Fi on so this page stays reachable &mdash; a stream, unlike an SD track, cannot
      drop the radio. Use a direct audio URL: a web page such as
      lofi.radio or studio.lofigirl.com is not a stream.</div>
  </details>
</div>

<div class="card">
  <h2>Volume</h2>
  <label>Volume: <span id="vol-val">100</span>%</label>
  <input type="range" id="vol" min="0" max="100" value="100">
  <div class="note">Audio level. The LED strip has its own separate brightness
    slider in the LED Strip card.</div>
</div>

<div class="card">
  <h2>LED Strip</h2>
  <label for="leds">Strip length (1&ndash;144 LEDs)</label>
  <input type="number" id="leds" min="1" max="144" step="1" value="144" inputmode="numeric" style="width:96px">
  <label style="margin-top:10px">Brightness: <span id="bright-val">100</span>%</label>
  <input type="range" id="bright" min="0" max="100" value="100">
  <div class="note" id="led-cap">&nbsp;</div>
  <label style="margin-top:10px" for="budget">Max current (300&ndash;2000 mA, LEDs at white)</label>
  <input type="number" id="budget" min="300" max="2000" step="50" value="1000" inputmode="numeric" style="width:110px">
  <div class="note" id="budget-note">&nbsp;</div>
  <div class="ctl" style="margin-top:8px">
    <button class="btn" id="led-test">Test light</button>
    <span class="note" style="margin:0;align-self:center">Steady white at this brightness for 1.5 s.</span>
  </div>
  <label style="margin-top:10px">Animation for songs without a lightshow</label>
  <select id="anim">
    <option value="0">None</option>
    <option value="1">Audio envelope</option>
    <option value="2">FFT spread</option>
  </select>
  <div class="note">A song's own .echoes lightshow always takes priority. Brightness is
    the strip's own level &mdash; it is independent of Volume. Max current caps the
    strip's worst-case white draw (60&nbsp;mA per LED), so a long strip may be capped
    below 100% brightness; raising it is what makes a long strip brighter. Pressing
    Play normally keeps Wi-Fi up; only a tight heap drops it.</div>

  <label style="margin-top:10px">Mask layout (generated animations, 28-LED mask only)</label>
  <select id="layout">
    <option value="1">Mask A &mdash; eyes mid</option>
    <option value="2">Mask B &mdash; eyes bass</option>
    <option value="0" selected>Strip (no remap)</option>
  </select>
  <div class="note">The generated animations are remapped: FFT by frequency, envelope
    bottom-to-top. A song's own .echoes lightshow always uses its authored addresses.
    Mask layouts need the 28-LED mask.</div>
  <div class="ctl" style="margin-top:8px">
    <button class="btn" id="led-layout-test" disabled>Test layout</button>
    <span class="note" style="margin:0;align-self:center">Walks the FFT band pairs in order.</span>
  </div>
</div>

<div class="card">
  <h2>Alarm</h2>
  <div class="clockrow">
    <div>
      <div id="clock" class="clock">--:--:--</div>
      <div id="clockmeta" class="clockmeta">Time not set</div>
    </div>
    <div class="ctl">
      <button class="btn" id="syncbtn">Sync now</button>
      <button class="btn" id="manualbtn">Set time</button>
    </div>
  </div>

  <div id="manualbox" hidden style="margin-top:10px">
    <label for="manualtime">Manual date and time (device local time)</label>
    <input type="datetime-local" id="manualtime" step="1">
    <div class="ctl">
      <button class="btn" id="manualsave">Set time</button>
      <button class="btn" id="manualcancel">Cancel</button>
    </div>
  </div>

  <div class="alarmgrid">
    <label class="switch"><input type="checkbox" id="alarmenabled"><span>Alarm on</span></label>
    <input type="time" id="alarmtime" value="07:00" aria-label="Alarm time">
    <label for="alarmsource">Music</label>
    <select id="alarmsource"><option value="">Loading&hellip;</option></select>
    <span></span>
    <div class="ctl"><button class="btn" id="alarmsave">Save alarm</button><button class="btn" id="alarmtest">Test</button></div>
  </div>
  <label style="margin-top:10px">Alarm volume: <span id="alarmvol-val">100</span>%</label>
  <input type="range" id="alarmvol" min="0" max="100" value="100">
  <div class="note">Independent of the Volume card: music can be silent while the
    alarm is loud. 0% makes the alarm silent.</div>
  <div class="note" id="alarmstatus">Alarm off</div>
  <div class="note">The alarm plays one song, then rings again every 10 minutes
    until you press either button. If the board is short of RAM, Wi-Fi turns off
    while it rings and this page comes back when you stop it. The alarm rings in
    Wi-Fi mode only.</div>
</div>

<div class="card">
  <h2>SD Card</h2>
  <div id="crumb" class="crumb">/Echoes</div>
  <div class="ctl" style="margin:8px 0">
    <button class="btn" id="nav-music">Music</button>
    <button class="btn" id="nav-lightshows">Lightshows</button>
  </div>
  <div class="ctl" style="margin:10px 0">
    <input type="file" id="upfile" multiple>
    <button class="btn" id="upbtn">Upload</button>
  </div>
  <div class="ctl">
    <input type="text" id="upfolder" placeholder="Song folder name (optional) &mdash; bundles all files into one folder">
  </div>
  <div id="upbox" hidden style="margin-top:10px">
    <div class="row"><span id="upname" class="fname"></span><span id="upcount" class="fsize"></span></div>
    <div class="upbar"><div class="upfill" id="upfill"></div></div>
    <div class="note" id="upstate">&nbsp;</div>
  </div>
  <div class="ctl">
    <input type="text" id="newdir" placeholder="New folder name">
    <button class="btn" id="mkdirbtn">New Folder</button>
  </div>
  <div id="files" style="margin-top:10px"><span class="empty">Loading&hellip;</span></div>
  <div class="note">Select multiple files for a full song pack (audio, .chart, .echoes, .ini, art). With a folder name they're bundled together; without, music goes to /Echoes/Music and .echoes to /Echoes/Lightshows.</div>
</div>

<script>
function esc(s){return String(s).replace(/&/g,'&amp;').replace(/</g,'&lt;').replace(/>/g,'&gt;').replace(/"/g,'&quot;').replace(/'/g,'&#39;');}
function base(p){return p.split('/').pop();}
// Display-only cut. The file keeps its real name on the card - a lightshow's
// .echoes, a saved alarm path, or your own copy of the card may reference it - and
// only the page shows a shorter label. The marker goes before the extension so the
// type stays visible, and the full name stays in the element's title.
function shortName(n){
  n=String(n);
  if(n.length<=40)return n;
  var dot=n.lastIndexOf('.');
  var ext=(dot>0&&n.length-dot<=8)?n.slice(dot):'';
  var stem=ext?n.slice(0,dot):n;
  var keep=40-5-ext.length;
  if(keep<1)return n.slice(0,40);
  return stem.slice(0,keep)+'[...]'+ext;
}
function fmt(b){if(b<1024)return b+'B';if(b<1048576)return(b/1024).toFixed(1)+'KB';return(b/1048576).toFixed(1)+'MB';}
function post(path,body){return fetch(path,{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:body});}

var curPath='/Echoes';
// Set once a Play request has been accepted: the device drops Wi-Fi to free the
// RAM the decoder needs, so polling would only produce failed requests.
var stopPolling=false;
// Set while a file is on the wire. The device serves one connection at a time and
// the POST holds the loop for its whole length, so a status/clock/radio poll sent
// now would only queue behind it and time out - which reads as a frozen board.
var uploading=false;

// ── Transport deck ────────────────────────────────────────────────────────
// One Play/Pause button for whichever source is live. From idle it starts the
// source the device remembers (last radio favourite or a standalone SD show),
// which is the same thing an idle click does. No remembered source = no action.
var deckState='idle';   // idle | paused | playing | starting
var deckSource='';      // radio | sd | ''
var deckLast='';        // radio | show | ''  (what /api/status reports)
var deckCanPlay=false;
var radioNoNet=false, radioStarting=false;

function updateDeckFor(d){
  var r=d.radio||{};
  deckLast=d.last_source||'';
  radioStarting=!!r.starting;
  // A radio start needs the station uplink; a show needs the card. Everything
  // else (missing source, hotspot-only network, no card) leaves Play disabled
  // rather than failing after the click.
  deckCanPlay=(deckLast==='radio') ? (d.net==='sta')
            : (deckLast==='show') ? !!d.sd : false;
  if(r.starting){ deckState='starting'; deckSource='radio'; }
  else if(r.active && !r.paused){ deckState='playing'; deckSource='radio'; }
  else if(r.active && r.paused){ deckState='paused'; deckSource='radio'; }
  else if(d.track && d.playing){ deckState='playing'; deckSource='sd'; }
  else if(d.track){ deckState='paused'; deckSource='sd'; }
  else { deckState='idle'; deckSource=''; }
  updateDeck();
}

function updateRadioButtons(){
  var rp=document.getElementById('radio-play');
  if(rp) rp.disabled=radioNoNet||radioStarting;
}

function updateDeck(){
  var pp=document.getElementById('pp');
  var prev=document.getElementById('prev');
  var stop=document.getElementById('stop');
  var next=document.getElementById('next');
  if(stopPolling){
    pp.disabled=prev.disabled=stop.disabled=next.disabled=true;
    return;
  }
  var playing=(deckState==='playing');
  var starting=(deckState==='starting');
  pp.textContent=playing?'Pause':'Play';
  if(playing) pp.classList.remove('play'); else pp.classList.add('play');
  pp.disabled=starting || (deckState==='idle' && !deckCanPlay);
  if(starting){
    pp.title='Connecting...';
  } else if(deckState==='idle' && !deckCanPlay){
    pp.title=deckLast ? 'The last source is not available right now'
                      : 'No source yet - play a file or a radio station first';
  } else {
    pp.title=playing?'Pause the current source':'Play the last source';
  }
  // A live stream has no tracks to step through: the radio's own Next gesture is
  // "next favourite", which the favourites list already exposes.
  var sdLive=(deckSource==='sd' && playing);
  prev.disabled=!sdLive;
  next.disabled=!sdLive;
  prev.title=next.title=sdLive?'':'Only while a card track is playing';
  stop.disabled=(deckState==='idle');
  stop.title=stop.disabled?'Nothing is playing':'Stop the current source';
}

function deckToggle(){
  if(stopPolling)return;
  if(deckState==='playing' || deckState==='paused'){
    post('/api/pause','').then(function(r){
      if(!r.ok) return r.text().then(function(t){throw new Error(t);});
      refreshStatus();refreshRadio();
    }).catch(function(e){ alert('Pause/resume failed: '+e.message); });
    return;
  }
  if(deckState!=='idle' || !deckCanPlay) return;

  // The SD branch can drop Wi-Fi for the decoder; the radio branch cannot.
  // Assume the worst for SD and let the cheap 5 s probe bring polling back if
  // the show kept the radio up.
  var showSource=(deckLast==='show');
  document.getElementById('np').innerHTML='<b>Starting the last source&hellip;</b>';
  if(showSource){
    stopPolling=true;
    updateDeck();
    document.getElementById('linkstate').textContent=
      'Playing - Wi-Fi may be off; this page reconnects when the show ends';
  }
  post('/api/play-last','').then(function(r){
    if(!r.ok) return r.text().then(function(t){throw new Error(t);});
    if(!showSource){
      setTimeout(refreshRadio,1200);
      setTimeout(refreshRadio,3500);
      refreshStatus();
    }
  }).catch(function(e){
    stopPolling=false;
    document.getElementById('np').innerHTML='<span class="empty">Stopped</span>';
    alert('Could not start the last source: '+e.message);
    refreshStatus();
  });
}

// ── Clock and alarm ────────────────────────────────────────────────────────
var clockEpoch=0, clockAt=0, clockTz='America/Sao_Paulo';
var clockSource='none', clockSynced=false;
var alarmData=null, alarmLoaded=false, alarmSourcesLoaded=false;

function pad2(n){return (n<10?'0':'')+n;}

function formatClock(epoch){
  var d=new Date(epoch*1000);
  try{
    return new Intl.DateTimeFormat('en-GB',{timeZone:clockTz,hour:'2-digit',
      minute:'2-digit',second:'2-digit',hour12:false}).format(d);
  }catch(e){ return d.toLocaleTimeString(); }
}

function tickClock(){
  if(!clockEpoch) return;
  var epoch=clockEpoch + (Date.now()-clockAt)/1000;
  document.getElementById('clock').textContent=formatClock(epoch);
  if(alarmData && alarmData.alarm){
    var el=document.getElementById('alarmstatus');
    if(!alarmData.alarm.enabled){
      el.textContent='Alarm off';
    } else if(alarmData.next_alarm){
      var secs=Math.max(0,Math.round(alarmData.next_alarm-epoch));
      var h=Math.floor(secs/3600), m=Math.floor((secs%3600)/60);
      el.textContent='Next alarm '+(secs<=0?'now':(h>0?'in '+h+'h '+m+'m':'in '+m+'m'));
    } else {
      el.textContent='Alarm on - set the clock first';
    }
  }
}

function loadAlarmConfig(d){
  document.getElementById('alarmenabled').checked=!!d.alarm.enabled;
  document.getElementById('alarmtime').value=pad2(d.alarm.hour)+':'+pad2(d.alarm.minute);
  var sel=document.getElementById('alarmsource');
  var src=d.alarm.source||'';
  sel.setAttribute('data-current',src);
  for(var i=0;i<sel.options.length;i++){
    if(sel.options[i].value===src){ sel.selectedIndex=i; break; }
  }
  if(!alarmSourcesLoaded) loadAlarmSources();
}

function renderClock(d){
  clockEpoch=Number(d.epoch)||0;
  clockAt=Date.now();
  clockTz=d.tz_name||clockTz;
  clockSource=d.source||'none';
  clockSynced=!!d.synced;

  var meta;
  if(d.valid){
    meta=d.local+' - '+(d.source==='ntp' ? (d.synced?'NTP synced':'NTP stale')
      : d.source==='manual' ? 'manual time' : 'time set');
    if(d.last_sync) meta+=' - last sync '+new Date(d.last_sync*1000).toLocaleString();
  } else {
    meta='Time not set - use Sync now or Set time';
  }
  document.getElementById('clockmeta').textContent=meta;

  alarmData=d;
  if(!alarmLoaded){ loadAlarmConfig(d); alarmLoaded=true; }
  var av=document.getElementById('alarmvol');
  if(av){
    var adv=(d.alarm&&d.alarm.volume!==undefined)?d.alarm.volume:100;
    if(document.activeElement!==av) av.value=adv;
    document.getElementById('alarmvol-val').textContent=av.value;
  }
  tickClock();
}

function refreshClock(){
  if(stopPolling||uploading) return;
  fetch('/api/clock').then(function(r){return r.json();}).then(renderClock).catch(function(){
    document.getElementById('clockmeta').textContent='Clock unavailable';
  });
}

function loadAlarmSources(){
  fetch('/api/alarm/sources').then(function(r){return r.json();}).then(function(d){
    var sel=document.getElementById('alarmsource');
    var cur=sel.getAttribute('data-current')||sel.value||'';
    sel.innerHTML='';
    var found=false;
    (d.sources||[]).forEach(function(s){
      var o=document.createElement('option');
      o.value=s.path; o.textContent=shortName(s.name)+' - '+s.dir; o.title=s.path;
      sel.appendChild(o);
      if(s.path===cur) found=true;
    });
    if(!d.sources||!d.sources.length){
      sel.innerHTML='<option value="">No music found - upload a song first</option>';
    } else if(cur && !found){
      var o=document.createElement('option');
      o.value=cur; o.textContent='(missing) '+cur;
      sel.appendChild(o);
    }
    if(cur) sel.value=cur;
    alarmSourcesLoaded=true;
  }).catch(function(){
    document.getElementById('alarmsource').innerHTML='<option value="">Could not list music</option>';
  });
}

function saveAlarm(){
  var parts=(document.getElementById('alarmtime').value||'07:00').split(':');
  var enabled=document.getElementById('alarmenabled').checked?1:0;
  var source=document.getElementById('alarmsource').value||'';
  if(enabled && !source){ alert('Choose a music file first.'); return; }
  var body='enabled='+enabled+'&hour='+parseInt(parts[0],10)+
           '&minute='+parseInt(parts[1],10)+'&source='+encodeURIComponent(source);
  post('/api/alarm',body).then(function(r){
    if(!r.ok) return r.text().then(function(t){throw new Error(t);});
    return r.json();
  }).then(function(d){
    alarmLoaded=false;
    renderClock(d);
    loadAlarmSources();
    document.getElementById('alarmstatus').textContent='Alarm saved';
    setTimeout(refreshClock,600);
  }).catch(function(e){ alert('Could not save alarm: '+e.message); });
}

function testAlarm(){
  var source=document.getElementById('alarmsource').value||'';
  if(!source){ alert('Choose a music file first.'); return; }
  if(!confirm('Play this alarm now?')) return;
  post('/api/alarm/test','source='+encodeURIComponent(source)).then(function(r){
    if(!r.ok) return r.text().then(function(t){throw new Error(t);});
    stopPolling=true;
    updateDeck();
    document.getElementById('alarmstatus').textContent='Alarm test starting - press a button to stop';
    document.getElementById('linkstate').textContent='Alarm ringing - press a button to stop';
  }).catch(function(e){ alert('Could not test alarm: '+e.message); });
}

function syncNow(){
  document.getElementById('clockmeta').textContent='Requesting NTP...';
  post('/api/clock/sync','').then(function(r){
    if(!r.ok) return r.text().then(function(t){throw new Error(t);});
    document.getElementById('clockmeta').textContent='NTP requested - waiting for a fix...';
    setTimeout(refreshClock,1200);
    setTimeout(refreshClock,3500);
    setTimeout(refreshClock,7000);
  }).catch(function(e){ alert('Sync failed: '+e.message); refreshClock(); });
}

function showManual(){
  var s;
  if(alarmData && alarmData.local){
    s=alarmData.local.replace(' ','T');
  } else {
    var d=new Date(clockEpoch ? clockEpoch*1000 : Date.now());
    try{
      s=new Intl.DateTimeFormat('sv-SE',{timeZone:clockTz,year:'numeric',month:'2-digit',
        day:'2-digit',hour:'2-digit',minute:'2-digit',second:'2-digit',hour12:false})
        .format(d).replace(' ','T');
    }catch(e){ s=d.toISOString().slice(0,19); }
  }
  document.getElementById('manualtime').value=s;
  document.getElementById('manualbox').hidden=false;
}

function saveManual(){
  var v=document.getElementById('manualtime').value;
  if(!v){ alert('Enter a date and time'); return; }
  var date=v.slice(0,10).split('-');
  var time=v.slice(11,19).split(':');
  var body='year='+parseInt(date[0],10)+'&month='+parseInt(date[1],10)+
           '&day='+parseInt(date[2],10)+'&hour='+parseInt(time[0],10)+
           '&minute='+parseInt(time[1],10)+'&second='+parseInt(time[2]||'0',10);
  post('/api/clock/set',body).then(function(r){
    if(!r.ok) return r.text().then(function(t){throw new Error(t);});
    return r.json();
  }).then(function(d){
    document.getElementById('manualbox').hidden=true;
    renderClock(d);
  }).catch(function(e){ alert('Could not set time: '+e.message); });
}

document.getElementById('syncbtn').addEventListener('click',syncNow);
document.getElementById('manualbtn').addEventListener('click',showManual);
document.getElementById('manualcancel').addEventListener('click',function(){
  document.getElementById('manualbox').hidden=true;
});
document.getElementById('manualsave').addEventListener('click',saveManual);
document.getElementById('alarmsave').addEventListener('click',saveAlarm);
document.getElementById('alarmtest').addEventListener('click',testAlarm);

// ── Now Playing / status ───────────────────────────────────────────────────
// The main page only asks /api/status for the fields its five cards show. The
// maintenance numbers live on /control, on their own polling page.
function refreshStatus(){
  if(stopPolling||uploading)return;
  fetch('/api/status').then(r=>r.json()).then(function(d){
    document.getElementById('linkstate').innerHTML='Online &middot; <b>'+esc(d.ip)+
      '</b> &middot; SD '+(d.sd?'ready':'not found');
    var np=document.getElementById('np');
    var r=d.radio;
    if(r && r.active){
      np.innerHTML='<b>'+esc(r.station||base(r.url)||'Web radio')+'</b> '+
        (r.paused?'<span class="empty">paused</span>':'<span class="ok">streaming</span>')+
        ' <span class="empty">(web radio)</span>';
    } else if(d.track){
      np.innerHTML='<b title="'+esc(base(d.track))+'">'+esc(shortName(base(d.track)))+'</b> '+(d.playing?'<span class="ok">playing</span>':'<span class="empty">paused/stopped</span>');
    } else {
      np.innerHTML='<span class="empty">Stopped</span>';
    }
    updateDeckFor(d);

    document.getElementById('vol').value=d.volume;
    document.getElementById('vol-val').textContent=d.volume;

    // Degraded mode (docs/gesture-map-v3.md §6.7): on the hotspot there is no uplink,
    // so a stream cannot open. Say why and disable Play rather than failing at it.
    // SD playback is unaffected, and the clock card says "manual" on its own.
    var noNet=(d.net==='ap');
    var rd=document.getElementById('radio-degraded');
    if(rd) rd.hidden=!noNet;
    radioNoNet=noNet;
    updateRadioButtons();
    if(d.leds!==undefined){
      // Don't fight the user mid-edit: only echo the device's value when the
      // number box isn't the thing being changed right now.
      var ls=document.getElementById('leds');
      if(document.activeElement!==ls) ls.value=d.leds;

      var bright=(d.bright===undefined?100:Number(d.bright));
      var bs=document.getElementById('bright');
      if(document.activeElement!==bs) bs.value=bright;
      document.getElementById('bright-val').textContent=bright;

      var eff=(d.eff===undefined?d.cap:Number(d.eff));
      var capPct=Math.round(((d.cap+1)/256)*100);
      var effPct=Math.round(((eff+1)/256)*100);
      var capNote;
      if(bright>=100){
        capNote='Brightness <b>100%</b>: the '+d.leds+'-LED cap at this budget is <b>'+
          d.cap+'/255</b> (~'+capPct+'%), roughly <b>'+d.ma+' mA</b> worst case.';
      } else {
        capNote='Brightness <b>'+bright+'%</b> of the '+d.leds+'-LED cap at this budget (<b>'+
          d.cap+'/255</b>): output <b>'+eff+'/255</b> (~'+effPct+'%), roughly <b>'+
          d.ma+' mA</b> worst case.';
      }
      document.getElementById('led-cap').innerHTML=capNote;

      // Current budget: the strip's worst-case white current, and what the last
      // rail measurement implies.
      var bd=(d.budget===undefined?1000:Number(d.budget));
      var bi=document.getElementById('budget');
      if(bi && document.activeElement!==bi) bi.value=bd;
      var bnote='Max current <b>'+bd+' mA</b> for the LEDs (60 mA/LED at white).';
      if(d.suggest && d.suggest!==bd)
        bnote+=' The last rail measurement suggests <b>'+d.suggest+' mA</b>.';
      document.getElementById('budget-note').innerHTML=bnote;
    }
    if(d.anim!==undefined) document.getElementById('anim').value=d.anim;

    // Mask layout is a preference; it is only visible in the FFT and only meaningful
    // on the 28-LED mask. The select stays usable (a 28-LED strip is a funny edge
    // case), but the pair walk is pointless unless a mask table is selected.
    var layout=(d.layout===undefined?0:Number(d.layout));
    var lsel=document.getElementById('layout');
    if(lsel && d.layout!==undefined) lsel.value=layout;
    var lt=document.getElementById('led-layout-test');
    if(lt) lt.disabled=!(d.leds===28 && layout!==0);
  }).catch(function(){
    if(!stopPolling){
      document.getElementById('linkstate').textContent=
        'Offline - the board may be playing; retrying every 3 s';
    }
  });
}

// ── SD card ────────────────────────────────────────────────────────────────
function loadFiles(){
  fetch('/api/files?path='+encodeURIComponent(curPath)).then(r=>r.json()).then(function(d){
    var el=document.getElementById('files');
    document.getElementById('crumb').textContent=d.path||'/Echoes';
    var html='';
    if(d.parent && d.parent!==d.path){
      html+='<div class="row"><span class="fname dirname" data-path="'+esc(d.parent)+'">&uarr; ..</span><span></span></div>';
    }
    if(!d.entries||!d.entries.length){
      el.innerHTML=html+'<span class="empty">Empty folder</span>';
      return;
    }
    var es=d.entries.slice().sort(function(a,b){
      if(a.isDir!==b.isDir)return a.isDir?-1:1;
      return a.name.toLowerCase()<b.name.toLowerCase()?-1:1;
    });
    es.forEach(function(f){
      if(f.isDir){
        html+='<div class="row"><span class="fname dirname" data-path="'+esc(f.path)+'" title="'+esc(f.name)+'">&#128193; '+esc(shortName(f.name))+'</span>'+
          '<span><button class="btn" data-act="rn" data-path="'+esc(f.path)+'">Ren</button>'+
          '<button class="btn del" data-act="rmdir" data-path="'+esc(f.path)+'">Del</button></span></div>';
      } else {
        html+='<div class="row"><span><span class="fname" title="'+esc(f.name)+'">'+esc(shortName(f.name))+'</span><span class="fsize">'+fmt(f.size)+'</span></span>'+
          '<span>'+(f.playable?'<button class="btn play" data-act="play" data-path="'+esc(f.path)+'">Play</button>':'')+
          '<button class="btn" data-act="down" data-path="'+esc(f.path)+'">Down</button>'+
          '<button class="btn" data-act="rn" data-path="'+esc(f.path)+'">Ren</button>'+
          '<button class="btn del" data-act="del" data-path="'+esc(f.path)+'">Del</button></span></div>';
      }
    });
    el.innerHTML=html;
  }).catch(function(){document.getElementById('files').innerHTML='<span class="empty">Failed to load files</span>';});
}

document.getElementById('files').addEventListener('click',function(e){
  var t=e.target;
  if(!t.getAttribute)return;
  var path=t.getAttribute('data-path');
  if(!path)return;
  if(t.classList.contains('dirname')){curPath=path;loadFiles();}
  else if(t.getAttribute('data-act')==='play'){playFile(path);}
  else if(t.getAttribute('data-act')==='del'){del(path,false);}
  else if(t.getAttribute('data-act')==='rmdir'){del(path,true);}
  else if(t.getAttribute('data-act')==='rn'){ren(path);}
  else if(t.getAttribute('data-act')==='down'){window.location.href='/api/download?path='+encodeURIComponent(path);}
});

function ok(r){if(!r.ok)r.text().then(function(t){alert('Error: '+t);});else refreshStatus();}

// Play is a two-step affair: the device answers, then may switch its radio off so
// the decoder can allocate the I2S DMA buffers. Report that instead of leaving the
// page looking like the click did nothing. "May" is deliberate: the gate is the
// free heap, so a board with room keeps Wi-Fi and this page stays live (see
// SD_KEEP_WIFI_* in _play_standalone).
function playFile(path){
  var msg='<b>'+esc(base(path))+'</b> <span class="ok">starting&hellip;</span><br>'+
    '<span class="empty">If the board needs the RAM, Wi-Fi switches off so the '+
    'decoder can claim it &mdash; the track keeps playing.</span>';
  stopPolling=true;
  updateDeck();
  document.getElementById('linkstate').textContent=
    'Playing - the page reconnects if Wi-Fi had to go';
  post('/api/play','path='+encodeURIComponent(path)).then(function(r){
    if(!r.ok){r.text().then(function(t){stopPolling=false;updateDeck();alert('Error: '+t);});return;}
    document.getElementById('np').innerHTML=msg;
  }).catch(function(){document.getElementById('np').innerHTML=msg;});
}

function del(path,isDir){
  if(!confirm('Delete '+(isDir?'folder ':'')+base(path)+'?'))return;
  post('/api/'+(isDir?'rmdir':'delete'),'path='+encodeURIComponent(path)).then(function(r){
    if(r.ok){loadFiles();refreshStatus();}
    else r.text().then(function(t){alert('Error: '+t);});
  });
}

function ren(path){
  var n=prompt('Rename '+base(path)+' to:',base(path));
  if(!n||n===base(path))return;
  var to=path.slice(0,path.lastIndexOf('/')+1)+n;
  post('/api/rename','from='+encodeURIComponent(path)+'&to='+encodeURIComponent(to)).then(function(r){
    if(r.ok)loadFiles();
    else r.text().then(function(t){alert('Error: '+t);});
  });
}

document.getElementById('prev').addEventListener('click',function(){post('/api/prev','').then(ok);});
document.getElementById('pp').addEventListener('click',deckToggle);
document.getElementById('stop').addEventListener('click',function(){
  post('/api/stop','').then(function(r){
    if(r.ok){refreshStatus();refreshRadio();}
    else r.text().then(function(t){alert('Error: '+t);});
  });
});
document.getElementById('next').addEventListener('click',function(){post('/api/next','').then(ok);});

document.getElementById('nav-music').addEventListener('click',function(){curPath='/Echoes/Music';loadFiles();});
document.getElementById('nav-lightshows').addEventListener('click',function(){curPath='/Echoes/Lightshows';loadFiles();});

// ── Upload ─────────────────────────────────────────────────────────────────
// One file per POST, in order. The device parses the whole multipart body inside
// a single loop pass, so a second upload would just queue behind the first.
// size= and name= are the page's only contribution the device cannot derive:
// upload.totalSize stays 0 until the last chunk on its side, so the percentage,
// the free-space check and the end-of-transfer length check all need the size
// up front.
function upState(msg,cls){
  var el=document.getElementById('upstate');
  el.className=cls||'note';
  el.textContent=msg;
}

var upXhr=null, upStall=null, upStalled=false;

// Leave the transfer state: the queue is over, or it stopped on a failure.
function upSettle(msg,cls){
  uploading=false;
  clearTimeout(upStall);
  upXhr=null;
  document.getElementById('upbtn').disabled=false;
  upState(msg,cls);
}

// A total-duration timeout is the wrong instrument here: a 120 MB song takes
// ~7 minutes at 300 KB/s and that is normal. What is not normal is a transfer
// that stops moving, so the clock restarts on every progress event and two
// minutes of silence aborts it - which is also what turns a wedged board into
// a visible failure instead of a bar that never moves.
function upWatch(){
  upStalled=false;
  clearTimeout(upStall);
  upStall=setTimeout(function(){
    upStalled=true;
    if(upXhr) upXhr.abort();
  },120000);
}

var upT0=0;
function upBegin(f,i,n){
  uploading=true;
  upT0=Date.now();
  document.getElementById('upbtn').disabled=true;
  document.getElementById('upbox').hidden=false;
  document.getElementById('upname').textContent=shortName(f.name);
  document.getElementById('upname').title=f.name;
  document.getElementById('upcount').textContent=(i+1)+' of '+n;
  document.getElementById('upfill').style.width='0%';
  upState('Sending '+fmt(f.size)+'...','note');
}

function upProgress(e){
  if(!e.lengthComputable||!e.total)return;
  var pct=Math.min(100,Math.round(e.loaded*100/e.total));
  document.getElementById('upfill').style.width=pct+'%';
  var s=(Date.now()-upT0)/1000;
  var rate=(s>0.3)?(e.loaded/s):0;
  upState('Sending '+fmt(e.loaded)+' of '+fmt(e.total)+' - '+fmt(rate)+'/s','note');
}

function uploadFiles(files,dir,i){
  if(i>=files.length){
    document.getElementById('upfile').value='';
    document.getElementById('upfolder').value='';
    document.getElementById('upfill').style.width='100%';
    upSettle('Done - '+files.length+' file'+(files.length===1?'':'s')+' written to the card.','note ok');
    loadFiles();
    loadAlarmSources();   // a newly uploaded song is immediately selectable
    return;
  }
  var f=files[i];
  var fd=new FormData();
  fd.append('file',f);
  var xhr=new XMLHttpRequest();
  upBegin(f,i,files.length);
  xhr.open('POST','/api/upload?dir='+encodeURIComponent(dir)+
    '&size='+encodeURIComponent(f.size)+'&name='+encodeURIComponent(f.name));
  xhr.upload.onprogress=function(e){upWatch();upProgress(e);};
  // Body sent, response pending: this is the phase where a slow rename - or a
  // brownout - used to look like a page that simply froze at 100%. Say so.
  xhr.upload.onload=function(){upWatch();upState('Sent - writing to the card...','note');};
  xhr.onload=function(){
    if(xhr.status>=200&&xhr.status<300){uploadFiles(files,dir,i+1);return;}
    upSettle('Failed on '+shortName(f.name)+': '+(xhr.responseText||('HTTP '+xhr.status))+
      ' ('+(files.length-i-1)+' file(s) left - press Upload to retry them)','note err');
  };
  xhr.onerror=function(){
    upSettle('Lost the board on '+shortName(f.name)+' (brownout or Wi-Fi drop); '+
      (files.length-i-1)+' file(s) left.','note err');
  };
  xhr.onabort=function(){
    if(upStalled)
      upSettle('Stalled on '+shortName(f.name)+' - no bytes for 2 min, so the upload was '+
        'dropped. '+(files.length-i-1)+' file(s) left.','note err');
    else
      upSettle('Cancelled on '+shortName(f.name)+'.','note err');
  };
  upXhr=xhr;
  upWatch();
  xhr.send(fd);
}

document.getElementById('upbtn').addEventListener('click',function(){
  var files=document.getElementById('upfile').files;
  if(!files.length){alert('Choose file(s) first');return;}
  var folder=document.getElementById('upfolder').value.trim();
  if(folder){
    var target=curPath+'/'+folder;
    post('/api/mkdir','path='+encodeURIComponent(target)).then(function(r){
      if(!r.ok){alert('Could not create folder "'+folder+'"');return;}
      uploadFiles(files,target,0);
    });
  } else {
    uploadFiles(files,curPath,0);
  }
});

document.getElementById('mkdirbtn').addEventListener('click',function(){
  var n=document.getElementById('newdir').value.trim();
  if(!n){alert('Enter a folder name');return;}
  post('/api/mkdir','path='+encodeURIComponent(curPath+'/'+n)).then(function(r){
    if(r.ok){document.getElementById('newdir').value='';loadFiles();}
    else r.text().then(function(t){alert('Error: '+t);});
  });
});

var volTimer;
document.getElementById('vol').addEventListener('input',function(){
  document.getElementById('vol-val').textContent=this.value;
  clearTimeout(volTimer);var v=this.value;
  volTimer=setTimeout(function(){post('/api/volume','v='+v).then(ok);},250);
});

var alarmVolTimer;
document.getElementById('alarmvol').addEventListener('input',function(){
  document.getElementById('alarmvol-val').textContent=this.value;
  clearTimeout(alarmVolTimer);var v=this.value;
  alarmVolTimer=setTimeout(function(){post('/api/alarm/volume','v='+v).then(ok);},250);
});

var ledTimer;
// A number box commits on Enter or blur, so one edit is one resize of the pixel
// buffer. Keep the four-digit limit here as well as in the markup: an out-of-range
// value is clamped rather than rejected, so the device and the box cannot diverge.
// 144 is the product strip; /api/leds still accepts up to 200 for bench units.
document.getElementById('leds').addEventListener('change',function(){
  var v=parseInt(this.value,10);
  if(isNaN(v)) v=144;
  v=Math.max(1,Math.min(144,v));
  this.value=v;
  clearTimeout(ledTimer);
  ledTimer=setTimeout(function(){post('/api/leds','count='+v).then(function(r){
    if(r.ok)refreshStatus(); else r.text().then(function(t){alert('Error: '+t);});
  });},250);
});

// Current budget: a device figure in mA. Same debounce as the count because it can
// change the ceiling, and the ceiling is what the very next frame renders at.
var budgetTimer;
document.getElementById('budget').addEventListener('change',function(){
  var v=parseInt(this.value,10);
  if(isNaN(v)) v=1000;
  v=Math.max(300,Math.min(2000,v));
  this.value=v;
  clearTimeout(budgetTimer);
  budgetTimer=setTimeout(function(){post('/api/leds','budget='+v).then(function(r){
    if(r.ok)refreshStatus(); else r.text().then(function(t){alert('Error: '+t);});
  });},250);
});

var brightTimer;
document.getElementById('bright').addEventListener('input',function(){
  document.getElementById('bright-val').textContent=this.value;
  clearTimeout(brightTimer);var v=this.value;
  // Shorter than the count debounce: this only writes the level, it does not
  // reallocate the pixel buffer.
  brightTimer=setTimeout(function(){post('/api/leds','bright='+v).then(function(r){
    if(r.ok)refreshStatus(); else r.text().then(function(t){alert('Error: '+t);});
  });},200);
});

document.getElementById('led-test').addEventListener('click',function(){
  post('/api/leds/test','').then(function(r){
    if(!r.ok) r.text().then(function(t){alert('Error: '+t);});
  });
});

document.getElementById('anim').addEventListener('change',function(){
  post('/api/leds','anim='+this.value).then(function(r){
    if(!r.ok) r.text().then(function(t){alert('Error: '+t);});
  });
});

document.getElementById('layout').addEventListener('change',function(){
  post('/api/leds','layout='+this.value).then(function(r){
    if(r.ok) refreshStatus(); else r.text().then(function(t){alert('Error: '+t);});
  });
});

document.getElementById('led-layout-test').addEventListener('click',function(){
  post('/api/leds/layout-test','').then(function(r){
    if(!r.ok) r.text().then(function(t){alert('Error: '+t);});
  });
});

// ── Web radio (inside Now Playing) ─────────────────────────────────────────
var radioFavs=[];
// Open the collapsed radio section only when it enters a live/error state, not
// on every poll: once the user collapses it, it must stay collapsed.
var radioLive=false;

function renderRadioFavs(){
  var el=document.getElementById('radio-favs');
  var html='';
  for(var i=0;i<3;i++){
    var u=radioFavs[i]||'';
    var label=u?esc(u.length>52?u.slice(0,50)+'...':u):'<span class="empty">empty</span>';
    html+='<div class="row"><span class="fname" title="'+esc(u)+'">'+(i+1)+'. '+label+'</span><span>'+
      (u?'<button class="btn play" data-fav="play" data-slot="'+i+'">Play</button>':'')+
      '<button class="btn" data-fav="save" data-slot="'+i+'">Save here</button>'+
      (u?'<button class="btn del" data-fav="clear" data-slot="'+i+'">&times;</button>':'')+
      '</span></div>';
  }
  el.innerHTML=html;
}

function renderRadio(d){
  if(d.favorites) radioFavs=d.favorites;
  var st=document.getElementById('radio-state');
  if(d.active){
    var line=d.station?d.station:'Streaming';
    if(d.title && d.title!==d.station) line+=' - '+d.title;
    if(d.paused) line+=' (paused)';
    // Live ring figures from the decoder, not the library default: a stream gets
    // 16 x 1600 B (24.0 KB usable), not the 8 KB RAM-only default.
    var buf='';
    if(d.buf_size){
      // "0.0 KB free" reads like an exhausted buffer; below 1 KB say "full" and
      // lead with what is buffered. A full ring is healthy: the net is ahead.
      var freeTxt=(d.buf_free<1000)?'full':((d.buf_free/1000).toFixed(1)+' KB free');
      buf='<br><span class="empty">Input ring: '+(d.buf_filled/1000).toFixed(1)+' / '+
        (d.buf_size/1000).toFixed(1)+' KB buffered ('+freeTxt+')'+
        (d.psram===false?' &middot; no PSRAM':'')+'</span>';
    } else if(d.psram===false){
      buf='<br><span class="empty">No PSRAM: the stream runs from internal RAM.</span>';
    }
    st.innerHTML='<span class="ok">'+esc(line)+'</span><br><span class="empty">'+esc(d.url)+
      (d.heap?' &middot; '+Math.round(d.heap/1024)+' KB heap':'')+'</span>'+buf;
  } else if(d.starting){
    st.innerHTML='<span class="empty">Connecting...</span>';
  } else if(d.error){
    st.innerHTML='<span class="err">'+esc(d.error)+'</span>';
  } else if(d.url){
    st.innerHTML='<span class="empty">Stopped - '+esc(d.url)+'</span>';
  } else {
    st.innerHTML='<span class="empty">Idle</span>';
  }
  var live=!!(d.active||d.starting||d.error);
  if(live && !radioLive) document.getElementById('radio-details').open=true;
  radioLive=live;
  radioStarting=!!d.starting;
  updateRadioButtons();
  renderRadioFavs();
}

function refreshRadio(){
  if(stopPolling||uploading) return;
  fetch('/api/radio').then(r=>r.json()).then(renderRadio).catch(function(){});
}

function radioPlay(url){
  if(!url) url=document.getElementById('radio-url').value.trim();
  if(!url){ alert('Enter a stream URL first.'); return; }
  document.getElementById('radio-state').innerHTML='<span class="empty">Connecting...</span>';
  radioStarting=true;
  updateRadioButtons();
  deckState='starting'; deckSource='radio'; updateDeck();
  post('/api/radio/play','url='+encodeURIComponent(url)).then(function(r){
    if(!r.ok) return r.text().then(function(t){throw new Error(t);});
    document.getElementById('radio-url').value=url;
    setTimeout(refreshRadio,1200);
    setTimeout(refreshRadio,3500);
  }).catch(function(e){
    radioStarting=false;
    updateRadioButtons();
    deckState='idle'; deckSource=''; updateDeck();
    document.getElementById('radio-state').innerHTML='<span class="err">'+esc(e.message)+'</span>';
  });
}

function radioSave(slot){
  var u=document.getElementById('radio-url').value.trim();
  if(!u){ alert('Type a URL in the field first.'); return; }
  post('/api/radio/favorite','slot='+slot+'&url='+encodeURIComponent(u)).then(function(r){
    if(!r.ok) return r.text().then(function(t){throw new Error(t);});
    return r.json();
  }).then(function(){ refreshRadio(); })
    .catch(function(e){ alert('Could not save: '+e.message); });
}

function radioClear(slot){
  post('/api/radio/favorite','slot='+slot+'&url=').then(function(r){
    if(r.ok) refreshRadio();
    else r.text().then(function(t){alert('Could not clear: '+t);});
  });
}

document.getElementById('radio-play').addEventListener('click',function(){radioPlay();});

document.getElementById('radio-favs').addEventListener('click',function(e){
  var t=e.target;
  if(!t.getAttribute) return;
  var act=t.getAttribute('data-fav');
  if(!act) return;
  var slot=parseInt(t.getAttribute('data-slot'),10);
  if(act==='play'){
    var u=radioFavs[slot]||'';
    if(u){ document.getElementById('radio-url').value=u; radioPlay(u); }
  } else if(act==='save'){ radioSave(slot); }
  else if(act==='clear'){ radioClear(slot); }
});

loadFiles();
refreshStatus();
refreshClock();
refreshRadio();
setInterval(refreshStatus,3000);
setInterval(tickClock,1000);
setInterval(refreshClock,5000);
setInterval(refreshRadio,5000);
// Playback (and the alarm) take the radio down. While the page is in that
// offline state, probe cheaply: the first successful status means the board is
// back and the main window can resume by itself instead of needing a reload.
setInterval(function(){
  if(!stopPolling) return;
  fetch('/api/status').then(function(r){
    if(r.ok){ stopPolling=false; refreshStatus(); refreshClock(); refreshRadio(); }
  }).catch(function(){});
},5000);
</script>
</body></html>
)rawliteral";

static const char WEBPAGE_OLD_CONTROL_HTML[] = R"rawliteral(
<!DOCTYPE html><html lang="en"><head>
<meta charset="UTF-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Control panel &middot; Echoes of Termina</title>
<style>
*{box-sizing:border-box;margin:0;padding:0}
body{font-family:system-ui,sans-serif;background:#0d0d0d;color:#ddd;padding:20px;max-width:640px;margin:auto}
h1{color:#88ccee;margin-bottom:20px;font-size:1.4rem;letter-spacing:.04em}
.top{display:flex;justify-content:space-between;align-items:flex-start;gap:12px;flex-wrap:wrap;margin-bottom:20px}
.top h1{margin:0}
.sub{font-size:.75rem;color:#666;margin-top:5px;line-height:1.5}
.navbtn{display:inline-block;border:1px solid #2f5a6d;border-radius:5px;padding:6px 11px;color:#99ddff;text-decoration:none;font-size:.78rem;white-space:nowrap}
.navbtn:hover{background:#0f2630}
.card{background:#161616;border:1px solid #252525;border-radius:8px;padding:16px;margin-bottom:14px}
h2{color:#99ddff;font-size:0.8rem;margin-bottom:12px;text-transform:uppercase;letter-spacing:.08em}
.row{display:flex;justify-content:space-between;align-items:center;padding:7px 0;border-bottom:1px solid #1e1e1e;gap:8px}
.row:last-child{border-bottom:none}
.fname{font-size:0.85rem;word-break:break-all}
.fsize{color:#555;font-size:0.75rem;margin-left:6px;white-space:nowrap}
.btn{border:1px solid;border-radius:4px;padding:3px 10px;cursor:pointer;font-size:0.78rem;background:transparent;transition:background .15s;margin-left:6px;color:#ccc;border-color:#444;text-decoration:none;white-space:nowrap;display:inline-block}
.btn:hover{background:#ffffff14}
.btn:disabled{opacity:.4;cursor:not-allowed}
.btn:disabled:hover{background:transparent}
.play{color:#4c4;border-color:#4c4}
.play:hover{background:#4c4a18}
.del{color:#cc3355;border-color:#cc3355}
.del:hover{background:#cc335518}
label{color:#aaa;font-size:0.85rem;display:block;margin-bottom:6px}
input[type=range]{width:100%;accent-color:#88ccee;cursor:pointer}
input[type=text],input[type=file],input[type=time],input[type=datetime-local],select{width:100%;max-width:100%;background:#0d0d0d;border:1px solid #333;border-radius:4px;color:#ddd;padding:6px;margin-bottom:8px;font-size:0.85rem}
input[type=number]{background:#0d0d0d;border:1px solid #333;border-radius:4px;color:#ddd;padding:6px;font-size:0.85rem}
.stat{font-size:0.82rem;color:#888;line-height:2}
.metrics{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:8px;margin-top:10px}
.metric{background:#111;border:1px solid #222;border-radius:6px;padding:7px 9px;min-width:0}
.metric .k{font-size:.62rem;color:#777;letter-spacing:.07em;text-transform:uppercase}
.metric .v{font-size:.95rem;color:#e8f4ff;line-height:1.5;font-variant-numeric:tabular-nums;overflow-wrap:anywhere}
.metric .v small{font-size:.66rem;color:#777;font-weight:400;margin-left:3px}
.metric .v.warn{color:#cc9a33}
.metric .v.err{color:#c44}
.empty{color:#444;font-style:italic;font-size:0.85rem}
b{color:#bbb}
.ok{color:#4c4}
.err{color:#c44}
.ctl{display:flex;gap:6px;flex-wrap:wrap}
.ctl .btn{margin-left:0}
.note{font-size:0.75rem;color:#555;margin-top:6px;overflow-wrap:anywhere}
.note.err{color:#c44}
.note.ok{color:#4c4}
.switch{display:flex;align-items:center;gap:7px;color:#aaa;font-size:.85rem;margin:0}
.switch input{width:auto;margin:0;accent-color:#88ccee}
.tag{font-size:.62rem;color:#cc9a33;border:1px solid #55401c;border-radius:3px;padding:1px 5px;vertical-align:middle;letter-spacing:.03em;text-transform:none;margin-left:4px}
.pbar{height:6px;background:#222;border-radius:3px;margin-top:10px;overflow:hidden}
.pfill{height:100%;width:0;background:#4c4;transition:width .2s}
.pfill.err{background:#c44}
code{font-family:ui-monospace,monospace;font-size:.72rem;color:#aadcff;overflow-wrap:anywhere}
.kv{display:grid;grid-template-columns:minmax(0,8.5rem) minmax(0,1fr);gap:7px 12px;font-size:.82rem}
.kv .k{color:#777}
.kv .v{color:#ddd;overflow-wrap:anywhere}
</style></head>
<body>
<header class="top">
  <div>
    <h1>&#9670; Control panel</h1>
    <div class="sub">Echoes of Termina &middot; maintenance and diagnostics</div>
  </div>
  <a class="navbtn" href="/">&larr; Main window</a>
</header>

<div class="card">
  <h2>Device Status</h2>
  <div id="status" class="stat">Loading&hellip;</div>
  <div class="metrics" id="metrics" hidden>
    <div class="metric"><div class="k">Rail voltage</div><div class="v" id="m-rail">&mdash;</div></div>
    <div class="metric"><div class="k">Wi-Fi signal</div><div class="v" id="m-rssi">&mdash;</div></div>
    <div class="metric"><div class="k">Uptime</div><div class="v" id="m-uptime">&mdash;</div></div>
    <div class="metric"><div class="k">Free RAM</div><div class="v" id="m-heap">&mdash;</div></div>
  </div>
  <div class="note" id="status-note"></div>
</div>

<div class="card">
  <h2>Network</h2>
  <div id="net-summary" class="stat">Loading&hellip;</div>
  <div class="metrics" id="net-metrics" hidden>
    <div class="metric"><div class="k">Hotspot</div><div class="v" id="n-ap">&mdash;</div></div>
    <div class="metric"><div class="k">Saved network</div><div class="v" id="n-sta">&mdash;</div></div>
  </div>
  <div id="net-slots" style="margin-top:10px"></div>
  <div class="ctl" style="margin-top:12px">
    <input type="text" id="net-ssid" placeholder="Network name (SSID)" autocomplete="off" spellcheck="false">
    <input type="text" id="net-pass" placeholder="Password" autocomplete="off" spellcheck="false">
  </div>
  <div class="ctl">
    <label class="switch">Save to
      <select id="net-slot" style="width:auto"><option value="0">Slot 1</option><option value="1">Slot 2</option></select>
    </label>
    <button class="btn" id="net-scan">Scan</button>
    <button class="btn play" id="net-save">Save &amp; connect</button>
  </div>
  <div id="net-scan-list" style="margin-top:8px" hidden></div>
  <div class="note" id="net-note">&nbsp;</div>
  <div class="note" style="margin-top:8px">The hotspot is always up: <b>Echoes</b> at
    <b>192.168.4.1</b>, WPA2. Once a saved network answers, the console is also on the
    LAN and the clock syncs from it. There is no login on this console &mdash; the
    hotspot password is the only gate, so change it before the mask goes on a wall.</div>
  <details style="margin-top:10px">
    <summary class="note" style="cursor:pointer">Hotspot name and password</summary>
    <div class="ctl" style="margin-top:8px">
      <input type="text" id="ap-ssid" placeholder="Hotspot name" autocomplete="off" spellcheck="false">
      <input type="text" id="ap-pass" placeholder="New password (8+ characters)" autocomplete="off" spellcheck="false">
      <button class="btn del" id="ap-save">Apply</button>
    </div>
    <div class="note">Applying drops every client, including this page. Reconnect to the
      new name. An empty password keeps the current one &mdash; the hotspot is never
      opened.</div>
  </details>
</div>

<div class="card">
  <h2>Diagnostics <span class="tag">opt-in</span></h2>
  <label class="switch"><input type="checkbox" id="logs-enabled"><span>Write logs to the SD card</span></label>
  <div class="note" id="logs-meta">Loading&hellip;</div>
  <div class="ctl" style="margin-top:10px">
    <button class="btn" id="logs-refresh">Refresh</button>
    <button class="btn del" id="logs-erase">Erase logs</button>
  </div>
  <div class="note">One file per day in <b>/Echoes/logs</b>: boot reason, time fixes
    and device state changes. Off by default &mdash; nothing is written until you
    enable it. Download individual days in the card below, or manage the folder
    from the main window's SD Card browser. Serial timestamps are always on.</div>
  <div class="note" style="margin-top:10px"><b>SD card throughput</b></div>
  <div class="ctl" style="margin-top:6px">
    <button class="btn" id="sdbench-run">Benchmark SD</button>
  </div>
  <div class="note" id="sdbench-out">Writes a 512 KB test file, reads it back in 4 KB and
    512 B chunks, then times the largest media file. Takes a few seconds, and only runs
    with no track, <b>internet radio</b> or lightshow playing. That radio is the web
    stream, not Wi-Fi &mdash; stopping it leaves this page connected. Press <b>Stop</b>
    in Now Playing first.</div>
  <div class="note" style="margin-top:8px">This page polls the board in the
    background, and a poll is <b>not</b> activity: the radio drops five minutes after
    your last click, and the page goes offline with it. Press the mask (or hold
    PROG) and the console comes back; this page reconnects on its own.</div>
</div>

<div class="card">
  <h2>Download logs</h2>
  <div class="note" id="logfiles-meta">Loading&hellip;</div>
  <div class="ctl" style="margin-top:10px">
    <button class="btn" id="logfiles-refresh">Refresh list</button>
    <button class="btn" id="logfiles-latest" disabled>Download latest</button>
  </div>
  <div id="logfiles" class="filelist" style="margin-top:10px"><span class="empty">Loading&hellip;</span></div>
  <div class="note">Downloads are served from the card at
    <code>/Echoes/logs</code>; nothing is compressed or rewritten on the board.
    A .log file may open in the browser &mdash; use "Save link as" if it does.</div>
</div>

<div class="card">
  <h2>Updates</h2>
  <div id="fw-identity" class="stat">Loading&hellip;</div>
  <div id="fw-staged" class="note" style="margin-top:6px">&nbsp;</div>
  <label for="fw-url" style="margin-top:10px">Update manifest (internet)</label>
  <input type="text" id="fw-url" placeholder="https://host/path/latest.json" autocomplete="off" spellcheck="false">
  <div class="ctl">
    <button class="btn" id="fw-check">Check for updates</button>
    <button class="btn" id="fw-provide">Provide .bin&hellip;</button>
    <input type="file" id="fw-file" accept=".bin,application/octet-stream" hidden>
    <button class="btn play" id="fw-apply" disabled>Install update</button>
  </div>
  <div class="pbar" id="fw-pbar" hidden><div class="pfill" id="fw-pfill"></div></div>
  <div class="note" id="fw-status">Idle</div>
  <div id="fw-result" class="note" style="margin-top:6px"></div>
  <div class="note" style="margin-top:8px">Check reads the manifest from this browser
    (so the browser, not the board, does the TLS work); Provide .bin uploads a file from
    this phone or computer over the LAN. Neither installs anything. <b>Install update</b>
    arms the staged image and reboots, and only then does the board verify board, size and
    SHA-256 before writing the inactive slot. Keep this page open while an upload runs.</div>
</div>

<div class="card">
  <h2>Mode</h2>
  <div id="mode-state" class="stat">Wi-Fi mode &mdash; this console is the only screen it has</div>
  <div class="ctl" style="margin-top:10px">
    <button class="btn" id="mode-bt">Switch to Bluetooth</button>
  </div>
  <div class="note">In Bluetooth mode there is no Wi-Fi and no console: the mask is a
    speaker until you <b>triple-click</b> it. Switching restarts the board.</div>
  <div class="note" id="mode-note">&nbsp;</div>
</div>

<div class="card">
  <h2>Power</h2>
  <div class="note">Reboot restarts the board. <b>Sleep</b> is the same quiet state as
    holding PROG for four seconds: audio, radios and lights stop, the hourly cell check
    runs, and a touch on the mask wakes it; an armed alarm still rings. <b>Power off</b>
    drops the latch &mdash; a real supply cut. On battery and USB the board <b>stays
    off</b>; press the button to power it back on. Cutting Q1 starves U2, so a
    brownout-detector line at the cut is expected; Q3 blocks the 5&nbsp;V backfeed.
    <b>Sleep keeps an armed alarm; Power off does not</b> &mdash; if an alarm is armed,
    the power-off request asks again before the latch drops. The latch drops
    5&nbsp;s after the request so the log and the page finish first.</div>
  <div class="ctl" style="margin-top:10px">
    <button class="btn" id="pwr-reboot">Reboot</button>
    <button class="btn" id="pwr-sleep">Sleep</button>
    <button class="btn del" id="pwr-off">Power off</button>
  </div>
  <div class="note" id="pwr-note">&nbsp;</div>
</div>

<div class="card">
  <h2>Sounds</h2>
  <div id="snd-state" class="stat">Loading&hellip;</div>
  <div class="ctl" style="margin-top:10px" id="snd-voices"></div>
  <div class="ctl" style="margin-top:10px">
    <button class="btn" id="snd-test">Test cue</button>
  </div>
  <div class="note" id="snd-note">&nbsp;</div>
  <div class="note">Every directory under <b>/Echoes/Messages/</b> is a pack, listed here as it
    is found — nothing needs rebuilding to add one. Each holds <b>&lt;cue&gt;.pcm</b>,
    44.1 kHz mono 16-bit. A cue a pack does not have falls back to its tone, so a partial
    pack is always usable. Convert masters with
    <code>python tools/make_cue_assets.py</code>; nothing on this board decodes MP3 for a cue.</div>
</div>

<div class="card">
  <h2>Technical data</h2>
  <div id="tech" class="kv">
    <div class="k">Status</div><div class="v">Loading&hellip;</div>
  </div>
  <div class="note">Raw identity from /api/info and /api/firmware; the update
    manifest uses the same board and build fields. Nothing here is editable.</div>
</div>

<div class="card" id="stress-card" style="display:none">
  <h2>Power bench <span class="tag">bench build</span></h2>
  <div class="note">Ramps one load at a time and records where V_REG gives up. The board
    <b>drops Wi-Fi</b> for the run; this page reconnects and reads the result. V_REG
    only; the 3V3 rail is not measured.</div>
  <div class="ctl" style="margin-top:8px">
    <label class="switch"><input type="radio" name="stress-mode" value="0" checked><span>Lights (silent)</span></label>
    <label class="switch"><input type="radio" name="stress-mode" value="1"><span>Audio (2 &times; 4 &Omega;)</span></label>
    <label class="switch"><input type="radio" name="stress-mode" value="2"><span>Both (max stress)</span></label>
  </div>
  <div class="ctl">
    <label class="switch">Tone
      <select id="stress-tone" style="width:auto"><option value="1000">1000 Hz</option><option value="100">100 Hz</option></select>
    </label>
    <label class="switch">Size
      <select id="stress-size" style="width:auto"><option value="5">5 / step</option><option value="25">25 / step</option></select>
    </label>
    <label class="switch">Cadence
      <select id="stress-step" style="width:auto"><option value="500">500 ms fast</option><option value="2000">2 s precise</option></select>
    </label>
  </div>
  <div class="ctl">
    <label class="switch">V_REG floor
      <input type="number" id="stress-floor" value="3300" min="0" max="3800" step="50" style="width:88px"> mV
    </label>
    <label class="switch"><input type="checkbox" id="stress-nofloor"><span>No floor (lab)</span></label>
  </div>
  <div class="ctl">
    <label class="switch">Supply
      <select id="stress-supply" style="width:auto"><option value="0">Auto</option><option value="1">USB</option><option value="2">Battery</option></select>
    </label>
    <button class="btn" id="stress-run">Run test</button>
  </div>
  <div class="note" id="stress-state"></div>
  <div class="note" id="stress-result">No run yet.</div>
</div>

<script>
function esc(s){return String(s).replace(/&/g,'&amp;').replace(/</g,'&lt;').replace(/>/g,'&gt;').replace(/"/g,'&quot;').replace(/'/g,'&#39;');}
function base(p){return p.split('/').pop();}
function fmt(b){if(b<1024)return b+'B';if(b<1048576)return(b/1024).toFixed(1)+'KB';return(b/1048576).toFixed(1)+'MB';}
function post(path,body){return fetch(path,{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:body});}

var stopPolling=false;

// ── Device status ──────────────────────────────────────────────────────────
function pad2(n){return (n<10?'0':'')+n;}

// Uptime is seconds since boot and stops advancing across light sleep, same as
// the serial log's +SSSSSS.mmm stamp.
function fmtUptime(s){
  s=Math.max(0,Math.floor(Number(s)||0));
  var d=Math.floor(s/86400); s-=d*86400;
  var h=Math.floor(s/3600), m=Math.floor((s%3600)/60), sec=s%60;
  var hms=pad2(h)+':'+pad2(m)+':'+pad2(sec);
  return d>0?(d+'d '+hms):hms;
}

// RSSI thresholds are the usual Wi-Fi rules of thumb, not a link budget.
function rssiQuality(r){
  if(r>=-50) return 'excellent';
  if(r>=-60) return 'good';
  if(r>=-70) return 'fair';
  if(r>=-80) return 'weak';
  return 'poor';
}

function renderMetrics(d){
  document.getElementById('metrics').hidden=false;

  // Millivolts are the source value; the rail drives the 3V3 regulator, so a
  // value under ~3.5 V is worth a colour, and under 3.3 V means the cell is
  // effectively empty. The board may sit on USB (rail ~5 V) during a bench run.
  var mv=Number(d.rail_mv)||0;
  var rail=document.getElementById('m-rail');
  rail.innerHTML=mv?(mv+' <small>mV</small>'):'&mdash;';
  rail.className='v'+(mv&&mv<3300?' err':mv&&mv<3500?' warn':'');

  var r=Number(d.rssi);
  document.getElementById('m-rssi').innerHTML=(d.rssi!==undefined&&r!==0)
    ? (r+' <small>dBm &middot; '+rssiQuality(r)+'</small>')
    : '&mdash;';

  document.getElementById('m-uptime').textContent=fmtUptime(d.uptime_s);

  var heap=Number(d.heap)||0;
  document.getElementById('m-heap').innerHTML=heap
    ? (Math.round(heap/1024)+' <small>KB</small>')
    : '&mdash;';
}

function refreshStatus(){
  if(stopPolling)return;
  fetch('/api/status').then(r=>r.json()).then(function(d){
    document.getElementById('status').innerHTML=
      'IP: <b>'+esc(d.ip)+'</b><br>'+
      'SD Card: '+(d.sd?'<span class="ok">Connected</span>':'<span class="err">Not found</span>')+'<br>'+
      'Mode: <b>WiFi</b>'+
      (d.playing?'<br>Playback: <span class="ok">active</span>':'');
    document.getElementById('status-note').textContent=d.playing
      ? 'A show is running; playback state is reported from the device.'
      : '';
    renderMetrics(d);
  }).catch(function(){
    document.getElementById('status').textContent='Offline - the board may be playing or unreachable; retrying...';
    document.getElementById('status-note').textContent='';
    document.getElementById('metrics').hidden=true;
  });
}

// ── Updates ────────────────────────────────────────────────────────────────
// Three explicit actions, deliberately separate:
//   Check for updates  browser -> manifest over HTTPS (no board TLS)
//   Provide .bin       local file -> POST /api/stage-firmware over the LAN
//   Install update     POST /api/firmware/apply -> reboot -> updatefromSD()
// Staging never flashes; only the third action arms the image. The browser supplies
// board/build/size/SHA-256, and the board verifies all four before it writes flash.
var fwInfo=null, fwManifest=null, fwImage=null, fwManifestBase='';
var fwBusy=false;
var techInfo=null, techFw=null;

function fwBytes(n){
  n=Number(n)||0;
  if(n<1024) return n+' B';
  if(n<1048576) return (n/1024).toFixed(1)+' KB';
  return (n/1048576).toFixed(2)+' MB';
}

function fwSetStatus(msg,isErr){
  var el=document.getElementById('fw-status');
  el.textContent=msg;
  el.className='note'+(isErr?' err':'');
}

function fwSetProgress(pct,isErr){
  var bar=document.getElementById('fw-pbar');
  var fill=document.getElementById('fw-pfill');
  if(pct===null){ bar.hidden=true; fill.style.width='0%'; fill.className='pfill'; return; }
  bar.hidden=false;
  fill.className='pfill'+(isErr?' err':'');
  fill.style.width=Math.max(0,Math.min(100,pct))+'%';
}

function fwRender(d){
  fwInfo=d;
  var html='<b>'+esc(d.board_name||d.board||'Unknown')+'</b> &middot; '+
    esc(d.fw||'?')+' &middot; build '+(d.build!==undefined?d.build:'?')+
    '<br>Board ID: <code>'+esc(d.board||'?')+'</code> &middot; '+
    (d.flash_mb?d.flash_mb+' MB flash':'flash ?')+
    (d.psram?' &middot; PSRAM':'')+
    '<br>Layout: '+esc(d.partition||'?')+' &middot; '+
    (d.ota?'<span class="ok">OTA: stage + reboot</span>':'<span class="err">OTA: UART only</span>')+
    ((d.sd!==undefined)?'<br>SD: '+(d.sd?'<span class="ok">mounted</span>':'<span class="err">not mounted</span>'):'');
  document.getElementById('fw-identity').innerHTML=html;

  var st=d.staged||{};
  var staged;
  if(st.present){
    staged='Staged: <b>'+fwBytes(st.bytes||0)+'</b>';
    if(st.version) staged+=' &middot; '+esc(st.version);
    if(st.build) staged+=' &middot; build '+st.build;
    if(st.sha256) staged+='<br>SHA-256: <code>'+esc(st.sha256)+'</code>';
    if(st.armed) staged+='<br><span class="ok">Armed</span> &mdash; the next boot will apply it.';
    else if(st.ready) staged+='<br><span class="ok">Metadata verified</span> &mdash; ready to install.';
    else staged+='<br><span class="err">Not ready ('+esc(st.reason||'incomplete')+')</span> &mdash; stage it again.';
  } else {
    staged='No staged image.';
  }
  document.getElementById('fw-staged').innerHTML=staged;

  var canStage=!!(d.ota && d.sd);
  document.getElementById('fw-provide').disabled=!canStage;
  document.getElementById('fw-file').disabled=!canStage;
  var canApply=!!(d.ota && st.present && st.ready);
  var apply=document.getElementById('fw-apply');
  apply.disabled=!canApply;
  apply.textContent=st.armed?'Reboot and apply':'Install update';

  if(!d.ota){
    fwSetStatus('This build has one app partition; firmware is installed over UART. See docs/four-mb-n4.md.');
  } else if(!d.sd){
    fwSetStatus('No SD card: staging is unavailable.',true);
  } else if(st.present && !st.ready){
    fwSetStatus('A staged image is present but incomplete; stage it again.',true);
  } else if(st.ready && st.armed){
    fwSetStatus('Update armed; reboot to apply.');
  } else if(st.ready){
    fwSetStatus('Image staged and ready. Press Install update when you are ready.');
  } else {
    fwSetStatus('Idle. Check for an update or provide a .bin.');
  }

  var urlInput=document.getElementById('fw-url');
  if(!urlInput.value){
    var saved='';
    try{ saved=localStorage.getItem('echoes.fw.manifest')||''; }catch(e){}
    urlInput.value=saved || d.manifest_url || '';
  }

  techFw=d;
  renderTech();
}

function refreshFirmware(){
  fetch('/api/firmware?t='+Date.now(),{cache:'no-store'}).then(function(r){
    if(!r.ok) throw new Error('HTTP '+r.status);
    return r.json();
  }).then(fwRender).catch(function(e){
    document.getElementById('fw-identity').textContent='Firmware information unavailable';
    fwSetStatus('Could not read /api/firmware: '+e.message,true);
  });
}

function fwManifestUrl(){
  var v=document.getElementById('fw-url').value.trim();
  if(!v) return '';
  if(!/^(https?:\/\/|\/)/i.test(v)) return '';
  try{ return new URL(v,window.location.href).toString(); }catch(e){ return ''; }
}

function fwFindImage(m){
  var images=(m && m.images && Array.isArray(m.images))?m.images:[];
  for(var i=0;i<images.length;i++){
    if(images[i] && images[i].board===fwInfo.board) return images[i];
  }
  return null;
}

function fwBuildOf(m,img){
  var b=(img && img.build!==undefined)?Number(img.build):Number(m&&m.build);
  return isFinite(b)?b:0;
}

function checkFirmware(){
  if(fwBusy) return;
  if(!fwInfo){ fwSetStatus('Firmware identity is still loading; try again in a moment.',true); return; }
  var url=fwManifestUrl();
  if(!url){ fwSetStatus('Enter a valid http(s) manifest URL first.',true); return; }
  try{ localStorage.setItem('echoes.fw.manifest',url); }catch(e){}
  fwBusy=true;
  fwImage=null; fwManifest=null;
  document.getElementById('fw-result').innerHTML='';
  fwSetStatus('Checking '+url+' ...');
  fetch(url,{cache:'no-store'}).then(function(r){
    if(!r.ok) throw new Error('HTTP '+r.status+' from '+url);
    return r.text();
  }).then(function(text){
    if(text.length>1048576) throw new Error('manifest is larger than 1 MB');
    var m;
    try{ m=JSON.parse(text); }catch(e){ throw new Error('manifest is not JSON'); }
    if(!m || !Array.isArray(m.images)) throw new Error('manifest has no images[] array');
    fwManifest=m;
    var img=fwFindImage(m);
    if(!img){
      var boards=m.images.map(function(x){return x&&x.board;}).filter(Boolean);
      fwSetStatus('This manifest has no image for '+fwInfo.board+
        (boards.length?(' (it lists: '+boards.join(', ')+')'):''),true);
      return;
    }
    var build=fwBuildOf(m,img);
    var version=img.version||m.version||'?';
    if(build && fwInfo.build && build<=fwInfo.build){
      fwSetStatus('Up to date: running build '+fwInfo.build+', manifest has build '+build+'.');
      return;
    }
    if(!build){
      fwSetStatus('Manifest image has no build number; cannot compare safely.',true);
      return;
    }
    if(!fwInfo.ota){
      fwSetStatus('Update '+version+' (build '+build+') exists, but this board has one app slot; install it over UART.',true);
      return;
    }
    if(img.flash_mb && fwInfo.flash_mb && Number(img.flash_mb)!==Number(fwInfo.flash_mb)){
      fwSetStatus('Image is for '+img.flash_mb+' MB flash; this board has '+fwInfo.flash_mb+' MB.',true);
      return;
    }
    var install=(img.install||[]).map(function(x){return String(x).toLowerCase();});
    if(install.length && install.indexOf('stage')<0){
      fwSetStatus('The manifest marks this image UART-only; Wi-Fi install is not supported.',true);
      return;
    }
    var sha=String(img.sha256||'').toLowerCase();
    var hasSha=/^[0-9a-f]{64}$/.test(sha);
    fwImage=img;
    fwManifestBase=url;
    var result='<b>Update available: '+esc(version)+' (build '+build+')</b><br>'+
      'Board: <code>'+esc(img.board)+'</code><br>'+
      (img.size?'Size: '+fwBytes(Number(img.size))+'<br>':'')+
      (hasSha?'SHA-256: <code>'+esc(sha)+'</code>':'<span class="err">No SHA-256 in manifest &mdash; internet install disabled.</span>')+
      (m.notes?'<br>'+esc(String(m.notes)):'');
    if(hasSha){
      result+='<div class="ctl" style="margin-top:8px"><button class="btn play" id="fw-download">Download &amp; stage</button></div>';
    }
    document.getElementById('fw-result').innerHTML=result;
    if(hasSha) document.getElementById('fw-download').addEventListener('click',downloadAndStage);
    fwSetStatus('Update available: '+version+' (build '+build+').');
  }).catch(function(e){
    fwSetStatus('Update check failed: '+e.message,true);
  }).then(function(){ fwBusy=false; });
}

function downloadAndStage(){
  if(fwBusy) return;
  if(!fwImage || !fwManifestBase) return;
  if(!fwImage.file){ fwSetStatus('The manifest entry has no image path.',true); return; }
  var sha=String(fwImage.sha256||'').toLowerCase();
  if(!/^[0-9a-f]{64}$/.test(sha)){ fwSetStatus('No valid SHA-256 in the manifest.',true); return; }
  var fileUrl;
  try{ fileUrl=new URL(String(fwImage.file||''),fwManifestBase).toString(); }
  catch(e){ fwSetStatus('Manifest has an invalid image path.',true); return; }
  if(!/^https?:\/\//i.test(fileUrl)){ fwSetStatus('Image URL is not http(s).',true); return; }
  fwBusy=true;
  fwSetStatus('Downloading '+fileUrl+' ...');
  fetch(fileUrl,{cache:'no-store'}).then(function(r){
    if(!r.ok) throw new Error('HTTP '+r.status);
    return r.blob();
  }).then(function(blob){
    if(blob.size<262144) throw new Error('downloaded file is only '+blob.size+' bytes');
    if(fwImage.size && blob.size!==Number(fwImage.size))
      throw new Error('downloaded '+blob.size+' bytes, manifest says '+fwImage.size);
    stageFirmwareBlob(blob,{
      board:fwInfo.board,
      build:fwBuildOf(fwManifest,fwImage),
      version:fwImage.version||fwManifest.version||'unknown',
      size:blob.size,
      sha256:sha
    });
  }).catch(function(e){
    fwBusy=false;
    fwSetProgress(null);
    fwSetStatus('Download failed: '+e.message,true);
  });
}

function stageFirmwareBlob(blob,meta){
  if(!fwInfo || !fwInfo.ota){
    fwBusy=false;
    fwSetStatus('This build cannot install over Wi-Fi.',true);
    return;
  }
  var name=(meta.board||fwInfo.board)+'-firmware.bin';
  var q='?board='+encodeURIComponent(meta.board||fwInfo.board);
  if(meta.build) q+='&build='+encodeURIComponent(meta.build);
  if(meta.version) q+='&version='+encodeURIComponent(meta.version);
  if(meta.size) q+='&size='+encodeURIComponent(meta.size);
  if(meta.sha256) q+='&sha256='+encodeURIComponent(meta.sha256);
  var fd=new FormData();
  fd.append('file',blob,name);
  var xhr=new XMLHttpRequest();
  xhr.open('POST','/api/stage-firmware'+q);
  xhr.upload.onprogress=function(e){
    if(!e.lengthComputable) return;
    var pct=Math.round(e.loaded*100/e.total);
    fwSetProgress(pct);
    fwSetStatus('Uploading '+pct+'% ('+fwBytes(e.loaded)+' / '+fwBytes(e.total)+')');
  };
  xhr.onload=function(){
    fwBusy=false;
    var d=null;
    try{ d=JSON.parse(xhr.responseText); }catch(e){}
    if(xhr.status>=200 && xhr.status<300 && d && d.ok){
      fwSetProgress(100);
      document.getElementById('fw-result').innerHTML='';
      fwSetStatus('Staged '+fwBytes(d.bytes||0)+' (build '+(d.build||'?')+'). Press Install update to apply.');
      refreshFirmware();
    } else {
      fwSetProgress(null,true);
      fwSetStatus('Upload failed: '+((d&&(d.error||d.detail))||xhr.responseText||('HTTP '+xhr.status)),true);
    }
  };
  xhr.onerror=function(){
    fwBusy=false;
    fwSetProgress(null,true);
    fwSetStatus('Upload failed (connection lost).',true);
  };
  fwSetProgress(0);
  fwSetStatus('Uploading...');
  xhr.send(fd);
}

function provideFirmware(file){
  if(!file) return;
  if(fwBusy) return;
  if(!fwInfo || !fwInfo.ota){
    fwSetStatus('This build cannot install over Wi-Fi; use UART.',true);
    return;
  }
  if(!/\.bin$/i.test(file.name)){
    fwSetStatus('Choose a .bin file (the app-only firmware, not a merged image).',true);
    return;
  }
  if(file.size<262144){
    fwSetStatus('That file is only '+fwBytes(file.size)+'; a firmware image is ~2 MB.',true);
    return;
  }
  if(file.size>8388608){
    fwSetStatus('That file is '+fwBytes(file.size)+', larger than any Echoes app slot.',true);
    return;
  }
  fwBusy=true;
  stageFirmwareBlob(file,{board:fwInfo.board,version:'local',size:file.size});
}

function installFirmware(){
  if(fwBusy) return;
  if(!fwInfo || !fwInfo.staged || !fwInfo.staged.ready){
    fwSetStatus('No verified staged image to install.',true);
    return;
  }
  var st=fwInfo.staged;
  var label=(st.version||'staged image')+(st.build?(' build '+st.build):'');
  if(!confirm('Install '+label+'?\n\nThe board will reboot and flash the inactive slot. Do not remove power until it comes back.')) return;
  var before=fwInfo.build||0;
  var target=st.build||0;
  fwBusy=true;
  stopPolling=true;
  fwSetProgress(null);
  fwSetStatus('Arming update...');
  post('/api/firmware/apply','').then(function(r){
    return r.text().then(function(t){
      var d=null;
      try{ d=JSON.parse(t); }catch(e){}
      if(!r.ok) throw new Error((d&&(d.error||d.detail))||t||('HTTP '+r.status));
      return d||{};
    });
  }).then(function(){
    fwSetStatus('Rebooting and applying the image. Waiting for the board to come back...');
    fwWaitForReboot(before,target,Date.now());
  }).catch(function(e){
    fwBusy=false;
    stopPolling=false;
    fwSetStatus('Could not arm the update: '+e.message,true);
  });
}

function fwWaitForReboot(before,target,started){
  fetch('/api/info?t='+Date.now(),{cache:'no-store'}).then(function(r){
    if(!r.ok) throw new Error('HTTP '+r.status);
    return r.json();
  }).then(function(d){
    var build=Number(d.build||0);
    if(build && build!==before){
      fwBusy=false;
      if(target && build===target){
        fwSetStatus('Updated to build '+build+'. Reloading...');
      } else {
        fwSetStatus('Board is back on build '+build+' (wanted '+target+'). Reloading...');
      }
      setTimeout(function(){ location.reload(); },2500);
      return;
    }
    if(Date.now()-started>20000){
      fwBusy=false;
      stopPolling=false;
      fwSetStatus('Board is back on build '+build+', but the update did not apply. Check the serial log and /firmware.bad on the card.',true);
      return;
    }
    setTimeout(function(){ fwWaitForReboot(before,target,started); },1500);
  }).catch(function(){
    if(Date.now()-started>90000){
      fwBusy=false;
      stopPolling=false;
      fwSetStatus('The board did not come back after 90 s. Power-cycle it and open http://echoes.local again; if it stays offline, recover over UART.',true);
      return;
    }
    setTimeout(function(){ fwWaitForReboot(before,target,started); },2000);
  });
}

document.getElementById('fw-check').addEventListener('click',checkFirmware);
document.getElementById('fw-provide').addEventListener('click',function(){
  if(fwBusy) return;
  document.getElementById('fw-file').click();
});
document.getElementById('fw-file').addEventListener('change',function(){
  provideFirmware(this.files&&this.files[0]);
  this.value='';
});
document.getElementById('fw-apply').addEventListener('click',installFirmware);
document.getElementById('fw-url').addEventListener('change',function(){
  try{ localStorage.setItem('echoes.fw.manifest',this.value.trim()); }catch(e){}
});

// ── Diagnostics logs ───────────────────────────────────────────────────────
function logsMeta(d){
  var b=d.bytes||0;
  var size=b>=1048576?(b/1048576).toFixed(1)+' MB':(b>=1024?Math.round(b/1024)+' KB':b+' B');
  var s=(d.enabled?'on':'off')+' \u2014 '+d.files+' file(s), '+size;
  if(d.oldest) s+=', oldest '+d.oldest;
  if(d.free_kb!==undefined) s+=', '+d.free_kb+' KB free';
  document.getElementById('logs-meta').textContent=s;
  document.getElementById('logs-enabled').checked=!!d.enabled;
}
function refreshLogs(){
  fetch('/api/logs').then(function(r){return r.json();}).then(logsMeta).catch(function(){
    document.getElementById('logs-meta').textContent='Unavailable';
  });
}
document.getElementById('logs-enabled').addEventListener('change',function(){
  post('/api/logs','enabled='+(this.checked?1:0)).then(function(r){
    if(!r.ok) return r.text().then(function(t){throw new Error(t);});
    return r.json();
  }).then(function(d){ logsMeta(d); refreshLogFiles(); })
    .catch(function(e){ alert('Could not change logging: '+e.message); refreshLogs(); });
});
document.getElementById('logs-refresh').addEventListener('click',function(){refreshLogs();refreshLogFiles();});
document.getElementById('logs-erase').addEventListener('click',function(){
  if(!confirm('Delete every file in /Echoes/logs?')) return;
  post('/api/logs/erase','').then(function(r){
    if(!r.ok) return r.text().then(function(t){throw new Error(t);});
    return r.json();
  }).then(function(d){ alert('Freed '+d.freed_kb+' KB'); refreshLogs(); refreshLogFiles(); })
    .catch(function(e){ alert('Erase failed: '+e.message); });
});

// ── SD card throughput (Diagnostics) ───────────────────────────────────────
// On demand by design: the old build-time benchmark ran at boot for a bus-width
// decision that the hardware settled. The numbers are per card, so they are read
// when someone asks, and the board refuses while audio or a show owns the bus.
var sdbenchBtn=document.getElementById('sdbench-run');
if(sdbenchBtn) sdbenchBtn.addEventListener('click',function(){
  var out=document.getElementById('sdbench-out');
  sdbenchBtn.disabled=true;
  out.className='note';
  out.textContent='Running \u2014 writing 512 KB, then reading it back\u2026';
  post('/api/sdbench','').then(function(r){
    return r.json().then(function(d){ return {code:r.status,d:d}; });
  }).then(function(x){
    var d=x.d||{};
    if(!d.ok){
      out.className='note err';
      out.textContent=d.error||('failed (HTTP '+x.code+')');
      return;
    }
    out.className='note ok';
    var s='Card '+d.card_mb+' MB \u2014 write '+d.write_kbps+' KB/s';
    s+=', read 4K '+d.read4k_kbps+' KB/s';
    s+=', read 512B '+d.read512_kbps+' KB/s';
    if(d.media_kbps) s+=', media '+d.media_kbps+' KB/s ('+d.media+', '+d.media_kb+' KB)';
    out.textContent=s;
  }).catch(function(e){
    out.className='note err';
    out.textContent='Failed: '+e.message;
  }).then(function(){ sdbenchBtn.disabled=false; });
});

// ── Download logs ──────────────────────────────────────────────────────────
// The list is the real folder, so a day that was deleted or renamed elsewhere
// disappears here too. Downloads go through the existing /api/download handler.
var logFiles=[];

function renderLogFiles(){
  var el=document.getElementById('logfiles');
  var meta=document.getElementById('logfiles-meta');
  var latestBtn=document.getElementById('logfiles-latest');
  if(!logFiles.length){
    el.innerHTML='<span class="empty">No log files yet - enable logging above.</span>';
    meta.textContent='No files in /Echoes/logs.';
    latestBtn.disabled=true;
    return;
  }
  var total=0;
  logFiles.forEach(function(f){ total+=Number(f.size)||0; });
  meta.textContent=logFiles.length+' file(s), '+fmt(total)+' total.';
  var html='';
  logFiles.forEach(function(f){
    html+='<div class="row"><span><span class="fname">'+esc(f.name)+'</span>'+
      '<span class="fsize">'+fmt(f.size)+'</span></span>'+
      '<span><a class="btn" href="/api/download?path='+encodeURIComponent(f.path)+
      '" download="'+esc(f.name)+'">Download</a></span></div>';
  });
  el.innerHTML=html;
  latestBtn.disabled=false;
}

function refreshLogFiles(){
  fetch('/api/files?path=/Echoes/logs',{cache:'no-store'}).then(function(r){
    if(!r.ok) throw new Error('HTTP '+r.status);
    return r.json();
  }).then(function(d){
    logFiles=(d.entries||[]).filter(function(f){return !f.isDir;});
    logFiles.sort(function(a,b){return a.name<b.name?1:a.name>b.name?-1:0;});
    renderLogFiles();
  }).catch(function(e){
    // An SD walk is not a status poll: a real 404 means the folder is gone and
    // must clear the list; a transient failure (for example while Wi-Fi is down
    // for a show) keeps the last known files instead of claiming they vanished.
    if(e && e.message==='HTTP 404'){
      logFiles=[];
      document.getElementById('logfiles-meta').textContent='No /Echoes/logs folder yet.';
      document.getElementById('logfiles').innerHTML='<span class="empty">Nothing to download.</span>';
      document.getElementById('logfiles-latest').disabled=true;
    } else if(logFiles.length){
      document.getElementById('logfiles-meta').textContent=
        'Could not refresh the list; showing the last known files.';
    } else {
      document.getElementById('logfiles-meta').textContent='Log folder unavailable.';
      document.getElementById('logfiles').innerHTML='<span class="empty">Nothing to download.</span>';
      document.getElementById('logfiles-latest').disabled=true;
    }
  });
}

document.getElementById('logfiles-refresh').addEventListener('click',refreshLogFiles);
document.getElementById('logfiles-latest').addEventListener('click',function(){
  if(!logFiles.length){ alert('No log files to download.'); return; }
  window.location.href='/api/download?path='+encodeURIComponent(logFiles[0].path);
});

// ── Technical data ─────────────────────────────────────────────────────────
function techRow(k,v){
  return '<div class="k">'+esc(k)+'</div><div class="v">'+v+'</div>';
}

function renderTech(){
  if(!techInfo) return;
  var t=techInfo;
  var f=techFw||{};
  var rows=[
    ['Board', esc(t.board_name||t.board||'?')],
    ['Board ID', '<code>'+esc(t.board||'?')+'</code>'],
    ['Chip', esc(t.chip||'ESP32')],
    ['Flash', (t.flash_mb!==undefined?t.flash_mb:'?')+' MB'],
    ['PSRAM', t.psram?'Yes':'No'],
    ['OTA', t.ota?'Enabled (stage + reboot)':'UART only'],
    ['Partition layout', '<code>'+esc(t.partition||'?')+'</code>'],
    ['Firmware', esc(t.fw||'?')+' &middot; build '+(t.build!==undefined?t.build:'?')],
    ['Built', esc(t.built||'?')],
    ['MAC', '<code>'+esc(t.mac||'?')+'</code>'],
    ['Hostname', esc(t.hostname||'?')],
    ['Max LEDs', (t.max_leds!==undefined?t.max_leds:'?')],
    ['Features', esc((t.features||[]).join(', ')||'?')],
    ['Manifest URL', '<code>'+esc(t.manifest_url||'?')+'</code>']
  ];
  if(f.sd && f.sd_total_kb!==undefined){
    var freeGb=(Number(f.sd_free_kb)||0)/1024;
    var totalGb=(Number(f.sd_total_kb)||0)/1024;
    rows.push(['SD card', freeGb.toFixed(1)+' GB free of '+totalGb.toFixed(1)+' GB']);
  } else {
    rows.push(['SD card', f.sd===false?'not mounted':'&mdash;']);
  }
  document.getElementById('tech').innerHTML=rows.map(function(r){return techRow(r[0],r[1]);}).join('');
}

function refreshTechnical(){
  fetch('/api/info',{cache:'no-store'}).then(function(r){
    if(!r.ok) throw new Error('HTTP '+r.status);
    return r.json();
  }).then(function(d){ techInfo=d; renderTech(); }).catch(function(e){
    document.getElementById('tech').innerHTML=
      techRow('Status','<span class="err">Unavailable: '+esc(e.message)+'</span>');
  });
}

// ── Power bench ────────────────────────────────────────────────────────────
// GET /api/stress is always present; `enabled` is false in a release image and the
// card stays hidden. A run drops Wi-Fi, so every poll before the reconnect fails and
// is ignored on purpose.
var stressTimer = null;

function stressRender(d) {
  var card = document.getElementById('stress-card');
  if (!d || !d.enabled) { card.style.display = 'none'; return; }
  card.style.display = '';
  var state = document.getElementById('stress-state');
  if (d.running || d.pending) {
    state.textContent = 'Running — Wi-Fi drops; the page reconnects when it is over.';
    return;
  }
  state.textContent = '';
  var el = document.getElementById('stress-result');
  if (!d.result) {
    el.innerHTML = 'No run yet. Strip count: <b>' + (d.leds || 0) + '</b> LEDs.';
    return;
  }
  var r = d.result;
  var head = r.mode + ' / ' + r.supply + ' / ' + r.leds + ' LEDs';
  if (r.mode !== 'lights') head += ' / ' + r.tone + ' Hz';
  el.innerHTML = '<b>' + esc(head) + '</b><br>' +
    'V_REG off ' + r.v_off + ' mV, min ' + r.v_min + ' mV, sag ' + r.sag + ' mV<br>' +
    'last ' + r.last + ', size ' + r.step_level + ', result ' + esc(r.result) + ', end ' + esc(r.end) + ' (reset ' + r.reset + ')<br>' +
    '<span class="empty">' + r.steps + ' steps in ' + (r.elapsed_ms / 1000).toFixed(1) + ' s &middot; R is fitted in stress_test.txt</span>';
}

function stressRefresh() {
  fetch('/api/stress', {cache: 'no-store'})
    .then(function (r) { return r.json(); })
    .then(stressRender)
    .catch(function () { /* the radio is down during a run */ });
}

function stressPoll(ms) {
  if (stressTimer) clearInterval(stressTimer);
  var until = Date.now() + ms;
  stressTimer = setInterval(function () {
    if (Date.now() > until) { clearInterval(stressTimer); stressTimer = null; return; }
    stressRefresh();
  }, 3000);
}

document.getElementById('stress-nofloor').addEventListener('change', function () {
  document.getElementById('stress-floor').disabled = this.checked;
});

document.getElementById('stress-run').addEventListener('click', function () {
  var mode = document.querySelector('input[name="stress-mode"]:checked').value;
  var tone = document.getElementById('stress-tone').value;
  var size = document.getElementById('stress-size').value;
  var step = document.getElementById('stress-step').value;
  var supply = document.getElementById('stress-supply').value;
  var floor = document.getElementById('stress-nofloor').checked
    ? 0 : Number(document.getElementById('stress-floor').value) || 0;
  if (floor !== 0) floor = Math.max(3000, Math.min(3800, Math.round(floor)));
  var what = (mode === '1') ? 'AUDIO — both 4 Ω channels will play a tone'
           : (mode === '2') ? 'BOTH — the mask ramps while both 4 Ω channels play (loud, maximum stress)'
                            : 'LIGHTS — the mask ramps, silent';
  if (!confirm(what + '.\n\nWi-Fi drops for the run; the page reconnects when it is over. Continue?')) return;
  var body = 'mode=' + mode + '&tone=' + tone + '&step=' + step + '&size=' + size +
             '&floor=' + encodeURIComponent(floor) + '&supply=' + supply;
  post('/api/stress', body).then(function (r) {
    if (!r.ok) return r.text().then(function (t) { throw new Error(t); });
    document.getElementById('stress-state').textContent = 'Started — Wi-Fi is about to drop.';
    stressPoll(120000);
  }).catch(function (e) { alert('Could not start: ' + e.message); });
});

// ── Network ────────────────────────────────────────────────────────────────
// The card reports the radio as it is and is the only place a network is configured.
// The hotspot is always up, so the page keeps working while a saved network is
// missing, wrong, or out of range.
var netInfo = {};

function netNote(t, cls) {
  var n = document.getElementById('net-note');
  n.textContent = t || '\u00a0';
  n.className = 'note' + (cls ? ' ' + cls : '');
}

function netRow(slot, active) {
  var row = document.createElement('div');
  row.className = 'row';
  var name = document.createElement('span');
  name.className = 'fname';
  name.textContent = slot.ssid || '(empty)';
  row.appendChild(name);
  var meta = document.createElement('span');
  meta.className = 'fsize';
  meta.innerHTML = 'slot ' + slot.n + (active ? ' &middot; <span class="ok">last good</span>' : '');
  row.appendChild(meta);
  if (slot.ssid) {
    var c = document.createElement('button');
    c.className = 'btn';
    c.textContent = 'Connect';
    c.onclick = function () {
      netNote('Connecting to ' + slot.ssid + '\u2026');
      post('/api/net/connect', 'slot=' + (slot.n - 1)).then(function () {
        setTimeout(refreshNet, 2500);   // give the attempt a moment to win
      });
    };
    row.appendChild(c);
    var f = document.createElement('button');
    f.className = 'btn del';
    f.textContent = 'Forget';
    f.onclick = function () {
      if (!confirm('Forget ' + slot.ssid + '?')) return;
      post('/api/net/forget', 'slot=' + (slot.n - 1)).then(refreshNet);
    };
    row.appendChild(f);
  }
  return row;
}

function renderNet(d) {
  netInfo = d;
  var ap = d.ap || {}, sta = d.sta || {};
  document.getElementById('net-metrics').hidden = false;
  document.getElementById('net-summary').innerHTML =
    d.state === 'sta' ? 'Connected to <b>' + esc(sta.ssid || '?') + '</b> &middot; console also on the LAN'
  : d.state === 'ap'  ? 'Hotspot only &mdash; no saved network is answering'
  :                     'Radio off (idle) &mdash; a press brings it back';

  document.getElementById('n-ap').innerHTML = ap.up
    ? esc(ap.ssid) + ' <small>' + esc(ap.ip) + ' &middot; ' + ap.clients +
      ' client' + (ap.clients === 1 ? '' : 's') + '</small>'
    : '&mdash;';
  document.getElementById('n-sta').innerHTML = sta.up
    ? esc(sta.ssid) + ' <small>' + esc(sta.ip) + ' &middot; ' + sta.rssi + ' dBm</small>'
    : '&mdash;';

  var host = document.getElementById('net-slots');
  host.innerHTML = '';
  (d.slots || []).forEach(function (sl) { host.appendChild(netRow(sl, d.active === sl.n - 1)); });

  // Prefill the hotspot name only: the password is never sent back to the page.
  document.getElementById('ap-ssid').value = ap.ssid || '';
}

function refreshNet() {
  fetch('/api/net').then(function (r) { return r.json(); }).then(renderNet).catch(function () {
    document.getElementById('net-summary').textContent = 'Board unreachable — reconnect to Echoes and reload.';
  });
}

document.getElementById('net-scan').addEventListener('click', function () {
  var btn = this;
  btn.disabled = true;
  netNote('Scanning…');
  post('/api/net/scan', '')
    .then(function (r) { return r.json(); })
    .then(function (list) {
      var host = document.getElementById('net-scan-list');
      host.hidden = false;
      host.innerHTML = '';
      if (!list.length) host.innerHTML = '<span class="empty">No networks found.</span>';
      list.sort(function (a, b) { return b.rssi - a.rssi; }).forEach(function (n) {
        var row = document.createElement('div');
        row.className = 'row';
        var name = document.createElement('span');
        name.className = 'fname';
        name.textContent = n.ssid;
        row.appendChild(name);
        var meta = document.createElement('span');
        meta.className = 'fsize';
        meta.textContent = n.rssi + ' dBm' + (n.enc ? '' : ' · open');
        row.appendChild(meta);
        var use = document.createElement('button');
        use.className = 'btn';
        use.textContent = 'Use';
        use.onclick = function () {
          document.getElementById('net-ssid').value = n.ssid;
          document.getElementById('net-pass').focus();
          netNote('Name filled in — type the password and save.');
        };
        row.appendChild(use);
        host.appendChild(row);
      });
      netNote(list.length ? list.length + ' network(s) found.' : 'No networks found.');
    })
    .catch(function () { netNote('Scan failed — the radio may be off.', 'err'); })
    .then(function () { btn.disabled = false; });
});

document.getElementById('net-save').addEventListener('click', function () {
  var ssid = document.getElementById('net-ssid').value.trim();
  var pass = document.getElementById('net-pass').value;
  var slot = document.getElementById('net-slot').value;
  if (!ssid) { netNote('Type the network name first.', 'err'); return; }
  netNote('Saving…');
  post('/api/net/slot', 'slot=' + slot + '&ssid=' + encodeURIComponent(ssid) +
                        '&pass=' + encodeURIComponent(pass))
    .then(function (r) {
      if (!r.ok) return r.text().then(function (t) { throw new Error(t); });
    })
    .then(function () {
      document.getElementById('net-pass').value = '';
      netNote('Saved to slot ' + (Number(slot) + 1) + ' — trying it now.');
      return post('/api/net/connect', 'slot=' + slot);
    })
    .then(function () { setTimeout(refreshNet, 3000); })
    .catch(function (e) { netNote('Could not save: ' + e.message, 'err'); });
});

document.getElementById('ap-save').addEventListener('click', function () {
  var ssid = document.getElementById('ap-ssid').value.trim();
  var pass = document.getElementById('ap-pass').value;
  if (!ssid) { netNote('Type the hotspot name first.', 'err'); return; }
  if (pass && pass.length < 8) { netNote('The hotspot password needs 8 characters or more.', 'err'); return; }
  if (!confirm('Apply and restart the hotspot?\n\nEvery client, including this page, will drop.')) return;
  post('/api/net/ap', 'ssid=' + encodeURIComponent(ssid) + '&pass=' + encodeURIComponent(pass))
    .then(function () { netNote('Hotspot restarting — reconnect to the new name.'); });
});

// ── Mode and power ─────────────────────────────────────────────────────────
document.getElementById('mode-bt').addEventListener('click', function () {
  if (!confirm('Switch to Bluetooth?\n\nThe console disappears until you triple-click the mask.\n\nContinue?')) return;
  document.getElementById('mode-note').textContent = 'Switching — the board restarts. Triple-click the mask to come back.';
  post('/api/mode', 'mode=bluetooth');
});

// Reboot keeps the marker in the board log ("Reboot requested from the console"),
// which is what a serial capture is aligned to. The page simply waits to reconnect.
document.getElementById('pwr-reboot').addEventListener('click', function () {
  if (!confirm('Restart the board now?\n\nThe console drops for a few seconds and reconnects by itself.')) return;
  document.getElementById('pwr-note').textContent = 'Rebooting — this page will reconnect.';
  post('/api/reboot', '');
});

document.getElementById('pwr-sleep').addEventListener('click', function () {
  if (!confirm('Sleep?\n\nAudio, radios and lights stop. Touch the mask to wake it again. An armed alarm will still ring.')) return;
  var note = document.getElementById('pwr-note');
  note.textContent = 'Sleeping — touch the mask to wake it.';
  post('/api/power/sleep', '').then(function (r) {
    if (r.ok) return null;
    return r.text().then(function (t) {
      note.textContent = t;
      alert(t);
    });
  }).catch(function (e) { note.textContent = 'Sleep failed: ' + e.message; });
});

document.getElementById('pwr-off').addEventListener('click', function () {
  var note = document.getElementById('pwr-note');
  if (!confirm('Power off?\n\nThe latch drops and the board turns off on battery and USB. Press the button to power it back on. A brownout-detector line at the cut is expected (Q1 cut starves U2); Q3 blocks the 5 V backfeed.\n\nContinue?')) return;
  note.textContent = 'Powering off — the latch drops in 5 s. Press the button to power it back on.';
  post('/api/power/off', '').then(function (r) {
    if (r.status === 409) {
      // The board refused because an alarm is armed; the body says which one.
      return r.text().then(function (t) {
        if (!confirm(t + '\n\nPower off anyway? The alarm will not ring.')) {
          note.textContent = 'Power off cancelled — the alarm stays armed.';
          return null;
        }
        note.textContent = 'Powering off — the latch drops in 5 s. Press the button to power it back on.';
        return post('/api/power/off', 'force=1');
      });
    }
    if (!r.ok) return r.text().then(function (t) { throw new Error(t); });
    return null;
  }).catch(function (e) {
    note.textContent = 'Power off failed: ' + e.message;
  });
});

// ── Sounds ─────────────────────────────────────────────────────────────────
// The list comes from the card. 'None (tones)' is index 0 and the default, so a device
// with an empty /Echoes/Messages folder is never left without a way to speak.
var sndInfo = {};

function sndPick(name) {
  // The pack name travels as a form field: spaces and brackets are legal in a FAT
  // directory and encodeURIComponent keeps them intact.
  post('/api/sounds', 'voice=' + encodeURIComponent(name)).then(function (r) {
    return r.text().then(function (t) {
      document.getElementById('snd-note').textContent = r.ok ? ('Pack: ' + t) : t;
      refreshSounds();
    });
  });
}

function renderSounds(d) {
  sndInfo = d;
  var host = document.getElementById('snd-voices');
  host.innerHTML = '';

  var choices = [{ name: '', label: 'None (tones)' }].concat(
    (d.voices || []).map(function (v) { return { name: v, label: v }; })
  );
  choices.forEach(function (c) {
    var lbl = document.createElement('label');
    lbl.className = 'switch';
    var radio = document.createElement('input');
    radio.type = 'radio';
    radio.name = 'snd-voice';
    radio.value = c.name;
    radio.checked = (c.name === (d.voice || ''));
    radio.onchange = function () { sndPick(c.name); };
    lbl.appendChild(radio);
    var span = document.createElement('span');
    span.textContent = c.label;
    lbl.appendChild(span);
    host.appendChild(lbl);
  });

  var state = document.getElementById('snd-state');
  if (!d.sd) {
    state.textContent = 'No SD card: only the built-in tones are available.';
    return;
  }
  if (!(d.voices || []).length) {
    state.textContent = 'No packs found in ' + d.dir + ' — tones only.';
    return;
  }
  var have = (d.cues || []).filter(function (c) { return c.present; }).map(function (c) { return c.name; });
  var miss = (d.cues || []).filter(function (c) { return !c.present; }).map(function (c) { return c.name; });
  state.textContent = (d.voice || '(no pack selected)') + ': ' +
    (have.length ? have.length + ' of ' + d.cues.length + ' cues recorded' : 'nothing recorded in this pack');
  if (miss.length) {
    state.textContent += ' · tones for: ' + miss.join(', ');
  }
}

function refreshSounds() {
  fetch('/api/sounds').then(function (r) { return r.json(); }).then(renderSounds).catch(function () {
    document.getElementById('snd-state').textContent = 'Board unreachable';
  });
}

document.getElementById('snd-test').addEventListener('click', function () {
  var note = document.getElementById('snd-note');
  note.textContent = 'Playing…';
  // ap-up is the cue every pack records, so it is the honest test of a pack.
  post('/api/cue', 'kind=ap-up').then(function (r) {
    return r.text().then(function (t) { note.textContent = t; });
  }).catch(function () { note.textContent = 'Cue request failed.'; });
});

refreshStatus();
refreshNet();
refreshSounds();
refreshFirmware();
refreshLogs();
refreshLogFiles();
refreshTechnical();
stressRefresh();
setInterval(refreshStatus,3000);
// The network card moves slowly (an association takes seconds) but it is what a user
// watches after pressing Connect, so it polls on its own beat.
setInterval(refreshNet,10000);
// The log summary and the log-file list walk the card, so they refresh on a
// button (and after a toggle/erase) rather than on a timer.
</script>
</body></html>
)rawliteral";

