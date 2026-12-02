#pragma once
#include <Arduino.h>

static const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="zh-CN">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1,user-scalable=no,viewport-fit=cover">
<title>ESP32-CAR</title>
<style>
  :root{
    --bg:#0f1115; --panel:#1a1f27; --line:#2a323d;
    --txt:#e8eaed; --dim:#8b95a5; --accent:#2f6fed; --danger:#e5484d;
  }
  *{box-sizing:border-box;-webkit-tap-highlight-color:transparent}
  html,body{margin:0;height:100%;background:var(--bg);color:var(--txt);
    font-family:-apple-system,BlinkMacSystemFont,"Segoe UI","PingFang SC","Microsoft YaHei",sans-serif;
    overscroll-behavior:none;user-select:none;-webkit-user-select:none}
  .wrap{max-width:480px;margin:0 auto;padding:calc(12px + env(safe-area-inset-top)) 16px
    calc(16px + env(safe-area-inset-bottom));display:flex;flex-direction:column;gap:14px;min-height:100%}
  header{display:flex;align-items:center;justify-content:space-between}
  h1{font-size:18px;margin:0;letter-spacing:.5px}
  .status{display:flex;align-items:center;gap:8px;font-size:13px;color:var(--dim)}
  .dot{width:10px;height:10px;border-radius:50%;background:#555;transition:background .2s}
  .dot.on{background:#2ecc71;box-shadow:0 0 8px #2ecc7199}
  .dot.off{background:var(--danger)}
  .last{display:flex;justify-content:space-between;align-items:center;
    background:var(--panel);border:1px solid var(--line);border-radius:12px;
    padding:10px 14px;font-size:13px;color:var(--dim)}
  .last b{color:var(--txt);font-weight:600;font-size:14px}
  .power{display:flex;align-items:center;justify-content:space-between;gap:12px;
    background:var(--panel);border:1px solid var(--line);border-radius:14px;padding:12px 14px}
  .power-label{font-size:14px;font-weight:600}
  .power-state{font-size:12px;color:var(--dim);margin-top:2px}
  .power-state.on{color:#2ecc71}
  .switch{width:58px;height:34px;border-radius:999px;background:#39414d;border:1px solid var(--line);
    position:relative;padding:0;cursor:pointer;touch-action:none;transition:background .2s;flex:0 0 auto}
  .switch .knob{position:absolute;top:3px;left:3px;width:26px;height:26px;border-radius:50%;
    background:#fff;transition:left .2s;box-shadow:0 1px 3px rgba(0,0,0,.35)}
  .switch[aria-checked="true"]{background:var(--accent)}
  .switch[aria-checked="true"] .knob{left:28px}
  .btn.locked{opacity:.38}
  .speed{background:var(--panel);border:1px solid var(--line);border-radius:14px;padding:12px 14px}
  .speed .row{display:flex;justify-content:space-between;font-size:14px;margin-bottom:8px}
  input[type=range]{width:100%;height:28px;accent-color:var(--accent);background:transparent}
  .pad{display:grid;grid-template-columns:repeat(3,1fr);grid-template-rows:repeat(3,1fr);
    gap:12px;flex:1;min-height:0;margin-top:2px}
  .btn{display:flex;align-items:center;justify-content:center;
    background:var(--panel);border:1px solid var(--line);border-radius:18px;
    color:var(--txt);font-size:30px;line-height:1;touch-action:none;cursor:pointer;
    min-height:88px;transition:background .08s,transform .08s}
  .btn:active,.btn.pressed{background:var(--accent);transform:scale(.97)}
  .btn.empty{background:transparent;border:none;pointer-events:none}
  #btnStop{background:var(--danger);border-color:var(--danger);font-size:22px;
    font-weight:700;letter-spacing:4px;min-height:66px;border-radius:18px;touch-action:none}
  #btnStop:active{background:#c93a3e;transform:scale(.97)}
  .hint{color:var(--dim);font-size:12px;text-align:center;line-height:1.6;margin:0}
  @media (min-width:520px){.pad{max-height:420px}}
</style>
</head>
<body>
<div class="wrap">
  <header>
    <h1>ESP32-CAR</h1>
    <div class="status"><span id="dot" class="dot"></span><span id="stat">连接中…</span></div>
  </header>

  <div class="last"><span>最近指令</span><b id="lastCmd">—</b></div>

  <div class="power">
    <div>
      <div class="power-label">电机电源（软件）</div>
      <div class="power-state" id="powerState">已关闭</div>
    </div>
    <button id="powerBtn" class="switch" role="switch" aria-checked="false" aria-label="电机电源">
      <span class="knob"></span>
    </button>
  </div>

  <div class="speed">
    <div class="row"><span>速度</span><span id="spdVal">60%</span></div>
    <input id="spd" type="range" min="0" max="100" value="60">
  </div>

  <div class="pad">
    <div class="btn empty"></div>
    <div class="btn" data-dir="f">▲</div>
    <div class="btn empty"></div>
    <div class="btn" data-dir="l">◀</div>
    <div class="btn empty"></div>
    <div class="btn" data-dir="r">▶</div>
    <div class="btn empty"></div>
    <div class="btn" data-dir="b">▼</div>
    <div class="btn empty"></div>
  </div>

  <div id="btnStop" class="btn">停止</div>

  <p class="hint">先打开电机电源，再按住方向键；松开立即停止<br>连不上时先确认手机已连上 WiFi：ESP32-CAR</p>
</div>

<script>
(function(){
  var state = { speed:60, held:null, timer:null, pointerId:null, power:false };
  var dot = document.getElementById('dot');
  var stat = document.getElementById('stat');
  var spd = document.getElementById('spd');
  var spdVal = document.getElementById('spdVal');
  var lastCmd = document.getElementById('lastCmd');
  var DIR_NAME = { f:'前进', b:'后退', l:'左转', r:'右转', s:'停止' };

  function showCmd(dir){ lastCmd.textContent = DIR_NAME[dir] || dir; }

  var powerBtn = document.getElementById('powerBtn');
  var powerState = document.getElementById('powerState');

  function setPowerUI(on){
    state.power = !!on;
    powerBtn.setAttribute('aria-checked', on ? 'true' : 'false');
    powerState.textContent = on ? '已开启' : '已关闭';
    powerState.className = 'power-state' + (on ? ' on' : '');
    document.querySelectorAll('[data-dir]').forEach(function(b){
      b.classList.toggle('locked', !on);
    });
    if(!on) clearHeld();
  }

  function speedVal(){ return Math.round(state.speed * 2.55); }

  function setOnline(ok){
    dot.className = 'dot ' + (ok ? 'on' : 'off');
    stat.textContent = ok ? '已连接' : '连接中断';
  }

  function send(dir){
    var url = '/cmd?dir=' + dir + '&speed=' + speedVal() + '&t=' + Date.now();
    return fetch(url, {cache:'no-store'}).then(function(r){
      setOnline(true);
      if(r.status === 409) return 'power_off';   // 电机电源没开，不算断线
      if(!r.ok) throw new Error('http');
      showCmd(dir);
      return r.text();
    }).catch(function(e){ setOnline(false); });
  }

  function press(dir, ev){
    if(!state.power){ lastCmd.textContent = '请先打开电机电源'; return; }
    if(state.pointerId !== null) return;
    state.pointerId = ev.pointerId;
    try{ ev.currentTarget.setPointerCapture(ev.pointerId); }catch(e){}
    ev.preventDefault();
    state.held = dir;
    ev.currentTarget.classList.add('pressed');
    send(dir);
    clearInterval(state.timer);
    state.timer = setInterval(function(){ send(dir); }, 120);
  }

  function clearHeld(){
    clearInterval(state.timer); state.timer = null;
    state.held = null; state.pointerId = null;
    document.querySelectorAll('.btn.pressed').forEach(function(b){ b.classList.remove('pressed'); });
  }

  function release(){
    var wasHeld = (state.held !== null);
    clearHeld();
    if(wasHeld) send('s');
  }

  function stopNow(){
    clearHeld();
    send('s');
  }

  document.querySelectorAll('[data-dir]').forEach(function(btn){
    btn.addEventListener('pointerdown', function(e){ press(btn.dataset.dir, e); });
    btn.addEventListener('pointerup', release);
    btn.addEventListener('pointercancel', release);
    btn.addEventListener('lostpointercapture', release);
    btn.addEventListener('contextmenu', function(e){ e.preventDefault(); });
  });
  window.addEventListener('pointerup', release);
  window.addEventListener('blur', release);

  var stop = document.getElementById('btnStop');
  stop.addEventListener('pointerdown', function(e){
    e.preventDefault();
    stopNow();
    stop.textContent = '已停止';
    setTimeout(function(){ stop.textContent = '停止'; }, 700);
    if(navigator.vibrate) navigator.vibrate(30);
  });

  powerBtn.addEventListener('click', function(){
    var want = state.power ? 0 : 1;
    fetch('/power?on=' + want, {cache:'no-store'})
      .then(function(r){ return r.json(); })
      .then(function(j){
        setPowerUI(!!j.power);
        setOnline(true);
        lastCmd.textContent = j.power ? '电源开' : '电源关';
      })
      .catch(function(){ setOnline(false); });
  });

  spd.addEventListener('input', function(){
    state.speed = parseInt(spd.value, 10) || 0;
    spdVal.textContent = state.speed + '%';
    if(state.held) send(state.held);
  });
  spd.addEventListener('touchstart', function(e){ e.stopPropagation(); }, {passive:true});

  document.addEventListener('visibilitychange', function(){
    if(document.hidden){
      clearInterval(state.timer); state.timer = null;
      state.held = null; state.pointerId = null;
      if(navigator.sendBeacon) navigator.sendBeacon('/cmd?dir=s&speed=0');
      else send('s');
    }
  });
  window.addEventListener('pagehide', function(){
    if(navigator.sendBeacon) navigator.sendBeacon('/cmd?dir=s&speed=0');
  });

  function pollStatus(){
    fetch('/status', {cache:'no-store'}).then(function(r){ return r.json(); })
      .then(function(j){
        setOnline(true);
        if(typeof j.power === 'boolean') setPowerUI(j.power);
      }).catch(function(){ setOnline(false); });
  }
  setInterval(pollStatus, 2000);
  pollStatus();
  setPowerUI(false);
  send('s');
})();
</script>
</body>
</html>
)rawliteral";
