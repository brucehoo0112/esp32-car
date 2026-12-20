#include <Arduino.h>
#include <WiFi.h>
#include <esp_camera.h>
#include <esp_http_server.h>
#include <cstring>
#include <cstdlib>
#include "cam_config.h"

#define PART_BOUNDARY "123456789000000000000987654321"
static const char* STREAM_CONTENT_TYPE = "multipart/x-mixed-replace;boundary=" PART_BOUNDARY;
static const char* STREAM_BOUNDARY = "\r\n--" PART_BOUNDARY "\r\n";
static const char* STREAM_PART = "Content-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n";

static httpd_handle_t g_streamHttpd = nullptr;
static httpd_handle_t g_statusHttpd = nullptr;

static bool g_cameraReady = false;
static esp_err_t g_camInitErr = ESP_FAIL;
static uint16_t g_sensorPid = 0;

static int g_currentXclkMhz = CAM_XCLK_FREQ_HZ / 1000000;
static wifi_power_t g_currentTxPower = CAM_TX_POWER;
static const char* g_currentTxPowerStr = "8.5dBm";

static volatile uint32_t g_framesSent = 0;
static volatile uint32_t g_lastFrameBytes = 0;
static uint32_t g_lastReconnectMs = 0;

static const char kControlHtml[] = R"HTML(<!doctype html>
<html lang="zh-CN"><head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1">
<title>OV5640 图传调参控制台</title>
<style>
*{box-sizing:border-box}
body{margin:0;padding:12px;background:#0b1120;color:#e2e8f0;font-family:-apple-system,BlinkMacSystemFont,sans-serif;font-size:14px}
.wrap{max-width:640px;margin:0 auto}
h1{font-size:18px;margin:0 0 10px;color:#38bdf8}
.card{background:#111827;border:1px solid #1f2937;border-radius:10px;padding:12px;margin-bottom:10px}
.card h2{font-size:13px;margin:0 0 8px;color:#93c5fd;font-weight:600}
.stats{display:grid;grid-template-columns:repeat(2,1fr);gap:6px;font-size:12px;color:#cbd5e1}
.stats b{color:#f8fafc}
.preview{width:100%;aspect-ratio:4/3;background:#020617;border-radius:8px;overflow:hidden;display:flex;align-items:center;justify-content:center;border:1px solid #1e293b}
.preview img{width:100%;height:100%;object-fit:contain;display:block}
.row{display:flex;flex-wrap:wrap;gap:6px;margin-top:8px}
button,select{background:#1e293b;color:#f1f5f9;border:1px solid #334155;border-radius:7px;padding:8px 11px;font-size:13px;cursor:pointer}
button.on{background:#0284c7;border-color:#38bdf8;color:#fff}
button.warn.on{background:#d97706;border-color:#fbbf24;color:#fff}
button.pri{background:#059669;border-color:#34d399;color:#fff}
.tip{font-size:12px;color:#94a3b8;line-height:1.5;margin-top:6px}
.kv{display:flex;align-items:center;justify-content:space-between;gap:10px;margin:8px 0}
.kv label{color:#cbd5e1;font-size:13px;white-space:nowrap}
input[type=range]{flex:1;accent-color:#38bdf8}
.val{font-family:monospace;min-width:28px;text-align:right;color:#38bdf8}
#msg{font-size:12px;color:#34d399;min-height:18px;margin-top:6px}
</style></head><body><div class="wrap">
<h1>OV5640 独立图传调参控制台</h1>

<div class="card">
  <div class="stats" id="stats">正在读取状态...</div>
  <div id="msg"></div>
</div>

<div class="card">
  <div class="preview"><img id="img" alt="点击下方抓拍预览"></div>
  <div class="row">
    <button class="pri" onclick="snap()">抓取预览帧</button>
    <button id="streamBtn" onclick="toggleStream()">开启实时流 :81</button>
    <button onclick="loadStatus()">刷新状态</button>
  </div>
  <div class="tip">说明：开启实时流会占用 :81，如需用 App 看画面请先关闭本页实时流。</div>
</div>

<div class="card">
  <h2>花屏 / 绿条排查快捷区</h2>
  <div class="tip" style="margin:0 0 6px">XCLK 主时钟（MHz，切换自动重算 PLL）</div>
  <div class="row" id="xclkRow">
    <button data-v="6" onclick="setCfg('xclk=6')">6 MHz</button>
    <button data-v="8" onclick="setCfg('xclk=8')">8 MHz</button>
    <button data-v="10" onclick="setCfg('xclk=10')">10 MHz</button>
    <button data-v="12" onclick="setCfg('xclk=12')">12 MHz</button>
    <button data-v="16" onclick="setCfg('xclk=16')">16 MHz</button>
    <button data-v="20" onclick="setCfg('xclk=20')">20 MHz</button>
  </div>
  <div class="tip" style="margin:10px 0 6px">Wi-Fi 发射功率（近距建议 2~8.5dBm，减轻射频干扰）</div>
  <div class="row" id="txRow">
    <button data-v="2dBm" onclick="setCfg('txpower=2')">2 dBm</button>
    <button data-v="5dBm" onclick="setCfg('txpower=5')">5 dBm</button>
    <button data-v="8.5dBm" onclick="setCfg('txpower=8')">8.5 dBm</button>
    <button data-v="11dBm" onclick="setCfg('txpower=11')">11 dBm</button>
    <button data-v="15dBm" onclick="setCfg('txpower=15')">15 dBm</button>
  </div>
  <div class="row" style="margin-top:10px">
    <button id="cbBtn" class="warn" onclick="toggleFlag('colorbar')">彩条自检: 关</button>
  </div>
  <div class="tip">彩条判断：开彩条后<b>仍花屏</b> = 时钟/排线接触；彩条<b>干净清晰</b> = 供电纹波/射频干扰/传感器本身。</div>
</div>

<div class="card">
  <h2>方向与画质调整</h2>
  <div class="row">
    <button id="vfBtn" onclick="toggleFlag('vflip')">上下翻转: 关</button>
    <button id="hmBtn" onclick="toggleFlag('hmirror')">左右镜像: 关</button>
    <select id="fsSel" onchange="setCfg('framesize='+this.value)">
      <option value="qvga">QVGA 320x240</option>
      <option value="hvga">HVGA 480x320</option>
      <option value="vga">VGA 640x480</option>
      <option value="svga">SVGA 800x600</option>
    </select>
  </div>
  <div class="kv"><label>JPEG 质量(小=清)</label><input id="q" type="range" min="10" max="40" onchange="setCfg('quality='+this.value)" oninput="qv.textContent=this.value"><span class="val" id="qv">14</span></div>
  <div class="kv"><label>增益上限(0=2x..6=128x)</label><input id="gc" type="range" min="0" max="6" onchange="setCfg('gainceiling='+this.value)" oninput="gcv.textContent=this.value"><span class="val" id="gcv">2</span></div>
  <div class="kv"><label>亮度</label><input id="br" type="range" min="-2" max="2" onchange="setCfg('brightness='+this.value)" oninput="brv.textContent=this.value"><span class="val" id="brv">0</span></div>
  <div class="kv"><label>对比度</label><input id="ct" type="range" min="-2" max="2" onchange="setCfg('contrast='+this.value)" oninput="ctv.textContent=this.value"><span class="val" id="ctv">0</span></div>
  <div class="kv"><label>饱和度</label><input id="sa" type="range" min="-2" max="2" onchange="setCfg('saturation='+this.value)" oninput="sav.textContent=this.value"><span class="val" id="sav">0</span></div>
</div>
</div>
<script>
let st={}, streaming=false;
const fsMap={6:'qvga',9:'hvga',10:'vga',11:'svga'};
function tip(t,err){const m=document.getElementById('msg');m.style.color=err?'#f87171':'#34d399';m.textContent=t}
function snap(){
  if(streaming){toggleStream();}
  document.getElementById('img').src='/capture?t='+Date.now();
}
function toggleStream(){
  const img=document.getElementById('img'), btn=document.getElementById('streamBtn');
  streaming=!streaming;
  if(streaming){
    img.src='http://'+location.hostname+':81/stream?t='+Date.now();
    btn.textContent='关闭实时流 :81';btn.classList.add('on');
  }else{
    img.src='/capture?t='+Date.now();
    btn.textContent='开启实时流 :81';btn.classList.remove('on');
  }
}
function render(){
  document.getElementById('stats').innerHTML=
    `<div>固件: <b>${st.fw_ver||'-'}</b></div>`+
    `<div>传感器: <b>${st.sensor_name||'-'}</b> (${st.sensor_pid_hex||'-'})</div>`+
    `<div>时钟 / 功率: <b>${st.xclk_mhz||'-'}MHz / ${st.tx_power||'-'}</b></div>`+
    `<div>RSSI / IP: <b>${st.rssi||0}dBm</b> · ${st.ip||'-'}</div>`+
    `<div>PSRAM / 帧数: <b>${Math.round((st.free_psram||0)/1024)}KB</b> · ${st.frames_sent||0}</div>`;
  document.querySelectorAll('#xclkRow button').forEach(b=>b.classList.toggle('on',Number(b.dataset.v)===st.xclk_mhz));
  document.querySelectorAll('#txRow button').forEach(b=>b.classList.toggle('on',b.dataset.v===st.tx_power));
  const cb=document.getElementById('cbBtn');
  cb.textContent='彩条自检: '+(st.colorbar?'开':'关');cb.classList.toggle('on',!!st.colorbar);
  const vf=document.getElementById('vfBtn');
  vf.textContent='上下翻转: '+(st.vflip?'开':'关');vf.classList.toggle('on',!!st.vflip);
  const hm=document.getElementById('hmBtn');
  hm.textContent='左右镜像: '+(st.hmirror?'开':'关');hm.classList.toggle('on',!!st.hmirror);
  if(fsMap[st.framesize])document.getElementById('fsSel').value=fsMap[st.framesize];
  const setSlider=(id,valId,v)=>{if(v!=null){document.getElementById(id).value=v;document.getElementById(valId).textContent=v;}};
  setSlider('q','qv',st.quality);
  setSlider('gc','gcv',st.gainceiling);
  setSlider('br','brv',st.brightness);
  setSlider('ct','ctv',st.contrast);
  setSlider('sa','sav',st.saturation);
}
async function loadStatus(){
  try{const r=await fetch('/status');st=await r.json();render();}catch(e){tip('读取状态失败',true)}
}
async function setCfg(qs){
  try{
    const r=await fetch('/control?'+qs);
    const d=await r.json();
    if(d.ok){
      Object.assign(st,d);render();
      tip('已生效: '+qs);
      if(!streaming) setTimeout(snap,220);
    }else{tip('设置失败',true)}
  }catch(e){tip('请求失败',true)}
}
function toggleFlag(k){setCfg(k+'='+(st[k]?0:1));}
loadStatus().then(()=>snap());
</script></body></html>)HTML";

static const char* sensorPidToName(uint16_t pid) {
  switch (pid) {
    case OV5640_PID: return "OV5640";
    case OV2640_PID: return "OV2640";
    case OV3660_PID: return "OV3660";
    case OV7725_PID: return "OV7725";
    case NT99141_PID: return "NT99141";
    default: return "UNKNOWN";
  }
}

static bool initCamera() {
  camera_config_t cfg;
  memset(&cfg, 0, sizeof(cfg));
  cfg.ledc_channel = LEDC_CHANNEL_0;
  cfg.ledc_timer = LEDC_TIMER_0;
  cfg.pin_d0 = CAM_PIN_D0;
  cfg.pin_d1 = CAM_PIN_D1;
  cfg.pin_d2 = CAM_PIN_D2;
  cfg.pin_d3 = CAM_PIN_D3;
  cfg.pin_d4 = CAM_PIN_D4;
  cfg.pin_d5 = CAM_PIN_D5;
  cfg.pin_d6 = CAM_PIN_D6;
  cfg.pin_d7 = CAM_PIN_D7;
  cfg.pin_xclk = CAM_PIN_XCLK;
  cfg.pin_pclk = CAM_PIN_PCLK;
  cfg.pin_vsync = CAM_PIN_VSYNC;
  cfg.pin_href = CAM_PIN_HREF;
  cfg.pin_sccb_sda = CAM_PIN_SIOD;
  cfg.pin_sccb_scl = CAM_PIN_SIOC;
  cfg.pin_pwdn = CAM_PIN_PWDN;
  cfg.pin_reset = CAM_PIN_RESET;
  cfg.xclk_freq_hz = CAM_XCLK_FREQ_HZ;
  cfg.pixel_format = PIXFORMAT_JPEG;
  cfg.grab_mode = CAMERA_GRAB_LATEST;

  if (psramFound()) {
    cfg.frame_size = CAM_FRAME_SIZE;
    cfg.jpeg_quality = CAM_JPEG_QUALITY;
    cfg.fb_count = CAM_FB_COUNT;
    cfg.fb_location = CAMERA_FB_IN_PSRAM;
  } else {
    cfg.frame_size = FRAMESIZE_QVGA;
    cfg.jpeg_quality = 16;
    cfg.fb_count = 1;
    cfg.fb_location = CAMERA_FB_IN_DRAM;
  }

  g_camInitErr = esp_camera_init(&cfg);
  if (g_camInitErr != ESP_OK) {
    Serial.printf("[CAM] 摄像头初始化失败 err=0x%x (请检查排线接触/PSRAM/供电)\n", (unsigned int)g_camInitErr);
    return false;
  }

  sensor_t* s = esp_camera_sensor_get();
  if (s != nullptr) {
    g_sensorPid = s->id.PID;
    s->set_vflip(s, CAM_VFLIP_DEFAULT);
    s->set_hmirror(s, CAM_HMIRROR_DEFAULT);
    s->set_whitebal(s, 1);
    s->set_awb_gain(s, 1);
    s->set_exposure_ctrl(s, 1);
    s->set_gain_ctrl(s, 1);
    s->set_bpc(s, 1);
    s->set_wpc(s, 1);
    s->set_lenc(s, 1);
    s->set_gainceiling(s, GAINCEILING_8X);

    // 丢弃前 3 帧，等待 OV5640 PLL 与 AEC/AWB 稳定后再进入推流
    for (int i = 0; i < 3; ++i) {
      camera_fb_t* fb = esp_camera_fb_get();
      if (fb) {
        esp_camera_fb_return(fb);
      }
      delay(30);
    }

    Serial.printf("[CAM] 初始化成功! Sensor=%s (PID=0x%04x) XCLK=%dMHz PSRAM=%s (%u bytes)\n",
                  sensorPidToName(g_sensorPid),
                  g_sensorPid,
                  g_currentXclkMhz,
                  psramFound() ? "YES" : "NO",
                  (unsigned int)ESP.getFreePsram());
  } else {
    Serial.println("[CAM] 初始化完成，但获取 sensor_t 指针为空");
  }
  return true;
}

static void connectCarWifi() {
  IPAddress staticIp(CAM_STATIC_IP);
  IPAddress gateway(CAM_GATEWAY_IP);
  IPAddress subnet(CAM_SUBNET_MASK);

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  if (!WiFi.config(staticIp, gateway, subnet)) {
    Serial.println("[WiFi] 静态 IP 配置失败");
  }
  WiFi.begin(CAR_AP_SSID, CAR_AP_PASS);
  WiFi.setTxPower(CAM_TX_POWER);
  WiFi.setSleep(false);
  g_lastReconnectMs = millis();

  Serial.printf("[WiFi] 正在连接 %s (静态 IP=%s, TX=%s) ...\n",
                CAR_AP_SSID, staticIp.toString().c_str(), g_currentTxPowerStr);
}

static esp_err_t streamHandler(httpd_req_t* req) {
  if (!g_cameraReady) {
    httpd_resp_set_status(req, "503 Service Unavailable");
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_set_hdr(req, "Connection", "close");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    return httpd_resp_send(req, "NO_CAMERA", HTTPD_RESP_USE_STRLEN);
  }

  esp_err_t res = httpd_resp_set_type(req, STREAM_CONTENT_TYPE);
  if (res != ESP_OK) return res;
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");

  char partBuf[64];
  while (true) {
    uint32_t frameStartMs = millis();
    camera_fb_t* fb = esp_camera_fb_get();
    if (!fb) {
      Serial.println("[STREAM] 获取摄像头帧失败");
      res = ESP_FAIL;
      break;
    }

    size_t hlen = snprintf(partBuf, sizeof(partBuf), STREAM_PART, (unsigned int)fb->len);
    res = httpd_resp_send_chunk(req, STREAM_BOUNDARY, strlen(STREAM_BOUNDARY));
    if (res == ESP_OK) {
      res = httpd_resp_send_chunk(req, partBuf, hlen);
    }
    if (res == ESP_OK) {
      res = httpd_resp_send_chunk(req, (const char*)fb->buf, fb->len);
    }
    size_t sentLen = fb->len;
    esp_camera_fb_return(fb);

    if (res != ESP_OK) {
      break;
    }

    g_framesSent = g_framesSent + 1;
    g_lastFrameBytes = (uint32_t)sentLen;

    uint32_t elapsedMs = millis() - frameStartMs;
    if (elapsedMs < CAM_MIN_FRAME_INTERVAL_MS) {
      vTaskDelay(pdMS_TO_TICKS(CAM_MIN_FRAME_INTERVAL_MS - elapsedMs));
    }
  }
  return res;
}

static esp_err_t indexHandler(httpd_req_t* req) {
  httpd_resp_set_type(req, "text/html; charset=utf-8");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  return httpd_resp_send(req, kControlHtml, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t statusHandler(httpd_req_t* req) {
  sensor_t* s = g_cameraReady ? esp_camera_sensor_get() : nullptr;
  char json[640];
  int n = snprintf(
      json, sizeof(json),
      "{\"fw_ver\":\"%s\",\"camera_ready\":%s,\"init_err_hex\":\"0x%x\",\"sensor_pid_hex\":\"0x%04x\","
      "\"sensor_name\":\"%s\",\"psram\":%s,\"free_psram\":%u,\"ip\":\"%s\","
      "\"rssi\":%d,\"frames_sent\":%u,\"last_frame_bytes\":%u,"
      "\"xclk_mhz\":%d,\"tx_power\":\"%s\","
      "\"vflip\":%d,\"hmirror\":%d,\"quality\":%d,\"framesize\":%d,"
      "\"colorbar\":%d,\"gainceiling\":%d,\"brightness\":%d,\"contrast\":%d,\"saturation\":%d}",
      CAM_FW_VERSION,
      g_cameraReady ? "true" : "false",
      (unsigned int)g_camInitErr,
      g_sensorPid,
      sensorPidToName(g_sensorPid),
      psramFound() ? "true" : "false",
      (unsigned int)ESP.getFreePsram(),
      WiFi.localIP().toString().c_str(),
      WiFi.isConnected() ? (int)WiFi.RSSI() : 0,
      (unsigned int)g_framesSent,
      (unsigned int)g_lastFrameBytes,
      g_currentXclkMhz,
      g_currentTxPowerStr,
      s ? s->status.vflip : 0,
      s ? s->status.hmirror : 0,
      s ? s->status.quality : 0,
      s ? (int)s->status.framesize : 0,
      s ? s->status.colorbar : 0,
      s ? s->status.gainceiling : 0,
      s ? s->status.brightness : 0,
      s ? s->status.contrast : 0,
      s ? s->status.saturation : 0);

  httpd_resp_set_type(req, "application/json; charset=utf-8");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  return httpd_resp_send(req, json, (n > 0) ? (size_t)n : 0);
}

static esp_err_t captureHandler(httpd_req_t* req) {
  if (!g_cameraReady) {
    httpd_resp_set_status(req, "503 Service Unavailable");
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "NO_CAMERA", HTTPD_RESP_USE_STRLEN);
  }

  camera_fb_t* fb = esp_camera_fb_get();
  if (!fb) {
    httpd_resp_set_status(req, "500 Internal Server Error");
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "CAPTURE_FAIL", HTTPD_RESP_USE_STRLEN);
  }

  httpd_resp_set_type(req, "image/jpeg");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  esp_err_t res = httpd_resp_send(req, (const char*)fb->buf, fb->len);
  g_lastFrameBytes = (uint32_t)fb->len;
  esp_camera_fb_return(fb);
  return res;
}

static bool getQueryParam(httpd_req_t* req, const char* key, char* out, size_t outSize) {
  size_t qlen = httpd_req_get_url_query_len(req);
  if (qlen == 0 || qlen > 192) return false;
  char qbuf[196];
  if (httpd_req_get_url_query_str(req, qbuf, sizeof(qbuf)) != ESP_OK) return false;
  return httpd_query_key_value(qbuf, key, out, outSize) == ESP_OK;
}

static esp_err_t controlHandler(httpd_req_t* req) {
  if (!g_cameraReady) {
    httpd_resp_set_status(req, "503 Service Unavailable");
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "NO_CAMERA", HTTPD_RESP_USE_STRLEN);
  }

  sensor_t* s = esp_camera_sensor_get();
  if (s == nullptr) {
    httpd_resp_set_status(req, "500 Internal Server Error");
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "NO_SENSOR", HTTPD_RESP_USE_STRLEN);
  }

  char val[16];
  int applied = 0;

  if (getQueryParam(req, "vflip", val, sizeof(val))) {
    s->set_vflip(s, (atoi(val) != 0) ? 1 : 0);
    applied++;
  }
  if (getQueryParam(req, "hmirror", val, sizeof(val))) {
    s->set_hmirror(s, (atoi(val) != 0) ? 1 : 0);
    applied++;
  }
  if (getQueryParam(req, "colorbar", val, sizeof(val))) {
    s->set_colorbar(s, (atoi(val) != 0) ? 1 : 0);
    applied++;
  }
  if (getQueryParam(req, "quality", val, sizeof(val))) {
    int q = atoi(val);
    if (q < 10) q = 10;
    if (q > 40) q = 40;
    s->set_quality(s, q);
    applied++;
  }
  if (getQueryParam(req, "gainceiling", val, sizeof(val))) {
    int gc = atoi(val);
    if (gc < 0) gc = 0;
    if (gc > 6) gc = 6;
    s->set_gainceiling(s, (gainceiling_t)gc);
    applied++;
  }
  if (getQueryParam(req, "brightness", val, sizeof(val))) {
    int b = atoi(val);
    if (b < -2) b = -2;
    if (b > 2) b = 2;
    s->set_brightness(s, b);
    applied++;
  }
  if (getQueryParam(req, "contrast", val, sizeof(val))) {
    int c = atoi(val);
    if (c < -2) c = -2;
    if (c > 2) c = 2;
    s->set_contrast(s, c);
    applied++;
  }
  if (getQueryParam(req, "saturation", val, sizeof(val))) {
    int sat = atoi(val);
    if (sat < -2) sat = -2;
    if (sat > 2) sat = 2;
    s->set_saturation(s, sat);
    applied++;
  }
  if (getQueryParam(req, "framesize", val, sizeof(val))) {
    if (strcasecmp(val, "qvga") == 0) {
      s->set_framesize(s, FRAMESIZE_QVGA);
      applied++;
    } else if (strcasecmp(val, "hvga") == 0) {
      s->set_framesize(s, FRAMESIZE_HVGA);
      applied++;
    } else if (strcasecmp(val, "vga") == 0) {
      s->set_framesize(s, FRAMESIZE_VGA);
      applied++;
    } else if (strcasecmp(val, "svga") == 0) {
      s->set_framesize(s, FRAMESIZE_SVGA);
      applied++;
    }
  }
  if (getQueryParam(req, "xclk", val, sizeof(val))) {
    int mhz = atoi(val);
    if (mhz == 6 || mhz == 8 || mhz == 10 || mhz == 12 || mhz == 16 || mhz == 20) {
      if (s->set_xclk && s->set_xclk(s, LEDC_TIMER_0, mhz) == 0) {
        g_currentXclkMhz = mhz;
        // 强制 OV5640 重新计算内部 PLL 分频
        s->set_framesize(s, s->status.framesize);
        applied++;
      }
    }
  }
  if (getQueryParam(req, "txpower", val, sizeof(val))) {
    int p = atoi(val);
    if (p == 2) {
      g_currentTxPower = WIFI_POWER_2dBm;
      WiFi.setTxPower(g_currentTxPower);
      g_currentTxPowerStr = "2dBm";
      applied++;
    } else if (p == 5) {
      g_currentTxPower = WIFI_POWER_5dBm;
      WiFi.setTxPower(g_currentTxPower);
      g_currentTxPowerStr = "5dBm";
      applied++;
    } else if (p == 8) {
      g_currentTxPower = WIFI_POWER_8_5dBm;
      WiFi.setTxPower(g_currentTxPower);
      g_currentTxPowerStr = "8.5dBm";
      applied++;
    } else if (p == 11) {
      g_currentTxPower = WIFI_POWER_11dBm;
      WiFi.setTxPower(g_currentTxPower);
      g_currentTxPowerStr = "11dBm";
      applied++;
    } else if (p == 15) {
      g_currentTxPower = WIFI_POWER_15dBm;
      WiFi.setTxPower(g_currentTxPower);
      g_currentTxPowerStr = "15dBm";
      applied++;
    }
  }

  if (applied > 0) {
    // 丢弃最多 2 帧旧 PSRAM 双缓冲，确保紧接着的 /capture 拿到新参数画面
    for (int i = 0; i < 2; ++i) {
      camera_fb_t* fb = esp_camera_fb_get();
      if (!fb) break;
      esp_camera_fb_return(fb);
      delay(15);
    }
  }

  char resp[448];
  int n = snprintf(
      resp, sizeof(resp),
      "{\"ok\":true,\"fw_ver\":\"%s\",\"applied\":%d,\"vflip\":%d,\"hmirror\":%d,\"quality\":%d,\"framesize\":%d,"
      "\"xclk_mhz\":%d,\"tx_power\":\"%s\",\"colorbar\":%d,\"gainceiling\":%d,"
      "\"brightness\":%d,\"contrast\":%d,\"saturation\":%d}",
      CAM_FW_VERSION,
      applied,
      s->status.vflip,
      s->status.hmirror,
      s->status.quality,
      (int)s->status.framesize,
      g_currentXclkMhz,
      g_currentTxPowerStr,
      s->status.colorbar,
      s->status.gainceiling,
      s->status.brightness,
      s->status.contrast,
      s->status.saturation);
  httpd_resp_set_type(req, "application/json; charset=utf-8");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  return httpd_resp_send(req, resp, (n > 0) ? (size_t)n : 0);
}

static void startStreamServer() {
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.server_port = STREAM_HTTP_PORT;
  config.ctrl_port = 32769;
  config.core_id = 0;
  config.stack_size = 6144;
  config.lru_purge_enable = true;
  config.send_wait_timeout = 3;
  config.recv_wait_timeout = 3;

  if (httpd_start(&g_streamHttpd, &config) == ESP_OK) {
    const httpd_uri_t streamUri = {
      .uri = "/stream",
      .method = HTTP_GET,
      .handler = streamHandler,
      .user_ctx = nullptr
    };
    const httpd_uri_t rootUri = {
      .uri = "/",
      .method = HTTP_GET,
      .handler = streamHandler,
      .user_ctx = nullptr
    };
    httpd_register_uri_handler(g_streamHttpd, &streamUri);
    httpd_register_uri_handler(g_streamHttpd, &rootUri);
    Serial.printf("[STREAM] MJPEG 服务监听端口 %d (/stream)\n", STREAM_HTTP_PORT);
  } else {
    Serial.println("[STREAM] HTTP 81 启动失败");
  }
}

static void startStatusServer() {
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.server_port = STATUS_HTTP_PORT;
  config.ctrl_port = 32770;
  config.core_id = 1;
  config.stack_size = 6144;
  config.max_uri_handlers = 8;
  config.lru_purge_enable = true;

  if (httpd_start(&g_statusHttpd, &config) == ESP_OK) {
    const httpd_uri_t rootUri = {
      .uri = "/",
      .method = HTTP_GET,
      .handler = indexHandler,
      .user_ctx = nullptr
    };
    const httpd_uri_t uiUri = {
      .uri = "/ui",
      .method = HTTP_GET,
      .handler = indexHandler,
      .user_ctx = nullptr
    };
    const httpd_uri_t statusUri = {
      .uri = "/status",
      .method = HTTP_GET,
      .handler = statusHandler,
      .user_ctx = nullptr
    };
    const httpd_uri_t captureUri = {
      .uri = "/capture",
      .method = HTTP_GET,
      .handler = captureHandler,
      .user_ctx = nullptr
    };
    const httpd_uri_t controlUri = {
      .uri = "/control",
      .method = HTTP_GET,
      .handler = controlHandler,
      .user_ctx = nullptr
    };
    httpd_register_uri_handler(g_statusHttpd, &rootUri);
    httpd_register_uri_handler(g_statusHttpd, &uiUri);
    httpd_register_uri_handler(g_statusHttpd, &statusUri);
    httpd_register_uri_handler(g_statusHttpd, &captureUri);
    httpd_register_uri_handler(g_statusHttpd, &controlUri);
    Serial.printf("[STATUS] 调参控制台监听端口 %d (/, /ui, /status, /capture, /control)\n", STATUS_HTTP_PORT);
  } else {
    Serial.println("[STATUS] HTTP 80 启动失败");
  }
}

void setup() {
  Serial.begin(115200);
  delay(1500);
  Serial.printf("\n=== ESP32-S3-CAM (OV5640) 独立图传固件启动 [%s] ===\n", CAM_FW_VERSION);
  Serial.printf("[SYS] CPU=%u MHz, PSRAM=%s, FreePSRAM=%u bytes, FreeHeap=%u bytes\n",
                (unsigned int)getCpuFrequencyMhz(),
                psramFound() ? "可用" : "不可用",
                (unsigned int)ESP.getFreePsram(),
                (unsigned int)ESP.getFreeHeap());

  g_cameraReady = initCamera();
  connectCarWifi();
  startStreamServer();
  startStatusServer();
}

void loop() {
  uint32_t now = millis();
  static bool wasConnected = false;
  bool connected = WiFi.isConnected();

  if (connected && !wasConnected) {
    wasConnected = true;
    WiFi.setTxPower(g_currentTxPower);
    Serial.printf("[WiFi] 已连接! IP=%s RSSI=%d dBm TX=%s\n",
                  WiFi.localIP().toString().c_str(), (int)WiFi.RSSI(), g_currentTxPowerStr);
    Serial.printf("[HINT] 控制台: http://%s/  图传: http://%s:%d/stream\n",
                  WiFi.localIP().toString().c_str(),
                  WiFi.localIP().toString().c_str(),
                  STREAM_HTTP_PORT);
  } else if (!connected) {
    if (wasConnected) {
      wasConnected = false;
      Serial.println("[WiFi] 连接断开，准备重连...");
    }
    if ((int32_t)(now - g_lastReconnectMs) >= WIFI_RECONNECT_INTERVAL_MS) {
      g_lastReconnectMs = now;
      WiFi.disconnect(false);
      WiFi.begin(CAR_AP_SSID, CAR_AP_PASS);
    }
  }

  delay(250);
}
