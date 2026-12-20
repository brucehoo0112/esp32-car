#include "blackbox_service.h"
#include "config.h"
#include "motor.h"
#include "peripherals.h"

#if ENABLE_BLACKBOX_LOG == 1
#include <FFat.h>
#include <FS.h>
#include <algorithm>
#include <esp_heap_caps.h>
#include <esp_http_server.h>
#include <vector>

#if defined(ARDUINO_USB_CDC_ON_BOOT) && ARDUINO_USB_CDC_ON_BOOT && defined(ARDUINO_USB_MODE) && ARDUINO_USB_MODE
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wvolatile"
#include <hal/usb_serial_jtag_ll.h>
#pragma GCC diagnostic pop
#define BBX_USE_HWCDC_LL_RX 1
#else
#define BBX_USE_HWCDC_LL_RX 0
#endif

namespace {

constexpr const char* kLogDir     = "/logs";
constexpr const char* kTmpLogPath = "/logs/.writing.tmp";

portMUX_TYPE      g_bbMux         = portMUX_INITIALIZER_UNLOCKED;
SemaphoreHandle_t g_flashMutex    = nullptr;
TaskHandle_t      g_flushTask     = nullptr;
TaskHandle_t      g_serialTask    = nullptr;
httpd_handle_t    g_logHttpd      = nullptr;
volatile bool     g_serialExportBusy = false;

BlackboxRecord*   g_ringStorage   = nullptr;
size_t            g_ringCapacity  = 0;
bool              g_usingPsram    = false;
BlackboxRingBuffer g_ring;

char*             g_textStorage   = nullptr;
BlackboxTextRing  g_textRing;

bool              g_ffatReady     = false;
uint32_t          g_nextRunId     = 1;

uint32_t buildConfigFlags() {
  uint32_t f = 0;
  if (BENCH_USB_NO_BATTERY_MODE) f |= 1U;
  if (CONNECTOR_DERATE_2A_MODE)  f |= 2U;
  if (OPEN_LOOP_CALIB_MODE)      f |= 4U;
  return f;
}

BlackboxFileHeader makeFileHeader(uint32_t recordCount, uint32_t startTsMs, uint32_t endTsMs) {
  BlackboxFileHeader h;
  h.magic[0] = 'B';
  h.magic[1] = 'B';
  h.magic[2] = 'L';
  h.magic[3] = '1';
  h.version         = 1;
  h.recordSize      = (uint16_t)sizeof(BlackboxRecord);
  h.recordCount     = recordCount;
  h.ctrlPeriodMs    = CTRL_PERIOD_MS;
  h.startTsMs       = startTsMs;
  h.endTsMs         = endTsMs;
  h.ticksPerRev     = (uint16_t)(ENC_BASE_PPR * MOTOR_GEAR_RATIO * ENC_QUAD_MULT);
  h.wheelDiameterMm = (uint16_t)(WHEEL_DIAMETER_M * 1000.0f + 0.5f);
  h.flags           = buildConfigFlags();
  return h;
}

bool isChassisIdleSafe() {
  return motorIsStationary();
}

std::vector<BlackboxFileEntry> scanSortedFlashFiles(uint32_t* outTotalBytes = nullptr) {
  std::vector<BlackboxFileEntry> files;
  uint32_t total = 0;
  if (!g_ffatReady) {
    if (outTotalBytes) *outTotalBytes = 0;
    return files;
  }
  File dir = FFat.open(kLogDir);
  if (!dir || !dir.isDirectory()) {
    if (outTotalBytes) *outTotalBytes = 0;
    return files;
  }
  File entry = dir.openNextFile();
  while (entry) {
    if (!entry.isDirectory()) {
      const char* full = entry.name();
      const char* base = strrchr(full, '/');
      base = base ? (base + 1) : full;
      uint32_t runId = 0;
      if (blackboxParseRunFilename(base, runId)) {
        BlackboxFileEntry item;
        item.runId = runId;
        item.sizeBytes = (uint32_t)entry.size();
        files.push_back(item);
        total += item.sizeBytes;
      }
    }
    entry.close();
    entry = dir.openNextFile();
  }
  dir.close();
  std::sort(files.begin(), files.end(), [](const BlackboxFileEntry& a, const BlackboxFileEntry& b) {
    return a.runId < b.runId;
  });
  if (outTotalBytes) *outTotalBytes = total;
  return files;
}

void formatRunPath(uint32_t runId, char* out, size_t outSize) {
  snprintf(out, outSize, "%s/run_%04lu.bbl", kLogDir, (unsigned long)runId);
}

bool enforceFlashQuotaForIncoming(uint32_t incomingBytes) {
  if (!g_ffatReady) return false;
  auto files = scanSortedFlashFiles();
  uint32_t freeBytes = (uint32_t)FFat.freeBytes();
  size_t evict = blackboxPlanEvictions(
      files.empty() ? nullptr : files.data(),
      files.size(),
      incomingBytes,
      BLACKBOX_MAX_FLASH_FILES,
      BLACKBOX_FLASH_QUOTA_BYTES,
      freeBytes,
      BLACKBOX_MIN_FREE_RESERVE_BYTES);
  for (size_t i = 0; i < evict; ++i) {
    char path[40];
    formatRunPath(files[i].runId, path, sizeof(path));
    FFat.remove(path);
    Serial.printf("[黑匣子] 触发防爆盘轮转，已清理旧日志: %s (%lu B)\n",
                  path, (unsigned long)files[i].sizeBytes);
  }
  uint32_t freeAfter = (uint32_t)FFat.freeBytes();
  return freeAfter >= (incomingBytes + BLACKBOX_MIN_FREE_RESERVE_BYTES);
}

bool flushSessionToFlashInternal(bool isAuto, char* outMsg, size_t outMsgSize) {
  if (!g_ffatReady) {
    if (outMsg) snprintf(outMsg, outMsgSize, "FFat 未就绪");
    return false;
  }
  if (!isChassisIdleSafe()) {
    if (outMsg) snprintf(outMsg, outMsgSize, "车辆未停稳，禁止写 Flash");
    return false;
  }

  size_t pending = 0;
  size_t targetCount = 0;
  uint32_t startSeq = 0;
  const size_t maxWindow = BLACKBOX_MAX_SESSION_BYTES / sizeof(BlackboxRecord);
  portENTER_CRITICAL(&g_bbMux);
  pending = g_ring.pendingSessionCount();
  targetCount = (pending > maxWindow) ? maxWindow : pending;
  startSeq = g_ring.sessionWindowStartSeq(targetCount);
  portEXIT_CRITICAL(&g_bbMux);

  if (isAuto && pending < BLACKBOX_MIN_AUTO_FLUSH_RECORDS) {
    if (outMsg) snprintf(outMsg, outMsgSize, "本次会话帧数过少，跳过自动落盘");
    return false;
  }
  if (pending == 0) {
    if (outMsg) snprintf(outMsg, outMsgSize, "当前没有待保存的新增帧");
    return false;
  }

  const uint32_t incomingBytes =
      (uint32_t)(sizeof(BlackboxFileHeader) + targetCount * sizeof(BlackboxRecord));

  if (xSemaphoreTake(g_flashMutex, pdMS_TO_TICKS(1500)) != pdTRUE) {
    if (outMsg) snprintf(outMsg, outMsgSize, "Flash 正忙，请稍后重试");
    return false;
  }

  if (FFat.exists(kTmpLogPath)) {
    FFat.remove(kTmpLogPath);
  }

  if (!enforceFlashQuotaForIncoming(incomingBytes)) {
    xSemaphoreGive(g_flashMutex);
    blackboxLogEvent(millis(), "BBX", "Flash 空间不足，取消落盘");
    if (outMsg) snprintf(outMsg, outMsgSize, "Flash 剩余空间不足");
    return false;
  }

  // 先预读固定序列号窗口的首尾时间戳用于填充文件头
  BlackboxRecord firstRec = {};
  BlackboxRecord lastRec  = {};
  portENTER_CRITICAL(&g_bbMux);
  g_ring.copyFromSeq(startSeq, &firstRec, 1);
  g_ring.copyFromSeq(startSeq + (uint32_t)(targetCount - 1), &lastRec, 1);
  portEXIT_CRITICAL(&g_bbMux);

  File f = FFat.open(kTmpLogPath, FILE_WRITE);
  if (!f) {
    xSemaphoreGive(g_flashMutex);
    if (outMsg) snprintf(outMsg, outMsgSize, "无法创建临时日志文件");
    return false;
  }

  BlackboxFileHeader hdr = makeFileHeader((uint32_t)targetCount, firstRec.tsMs, lastRec.tsMs);
  bool writeOk = (f.write((const uint8_t*)&hdr, sizeof(hdr)) == sizeof(hdr));

  // 大块整簇写盘：堆申请 192 帧 (~16KB) 缓冲大幅减少 FAT 写放大，失败回退栈上 16 帧缓冲
  constexpr size_t kFastChunkRecords = 192;
  constexpr size_t kFallbackChunkRecords = 16;
  BlackboxRecord* heapChunk = (BlackboxRecord*)malloc(kFastChunkRecords * sizeof(BlackboxRecord));
  BlackboxRecord fallbackChunk[kFallbackChunkRecords];
  BlackboxRecord* chunk = (heapChunk != nullptr) ? heapChunk : fallbackChunk;
  const size_t chunkCap = (heapChunk != nullptr) ? kFastChunkRecords : kFallbackChunkRecords;

  size_t offset = 0;
  while (writeOk && offset < targetCount) {
    if (!isChassisIdleSafe()) {
      writeOk = false;
      break;
    }
    size_t remain = targetCount - offset;
    size_t want = (remain < chunkCap) ? remain : chunkCap;
    size_t got = 0;
    portENTER_CRITICAL(&g_bbMux);
    got = g_ring.copyFromSeq(startSeq + (uint32_t)offset, chunk, want);
    portEXIT_CRITICAL(&g_bbMux);
    if (got == 0) break;

    size_t bytesToWrite = got * sizeof(BlackboxRecord);
    if (f.write((const uint8_t*)chunk, bytesToWrite) != bytesToWrite) {
      writeOk = false;
      break;
    }
    offset += got;
    vTaskDelay(1);  // 让出调度权，保持低延迟控车响应
  }
  f.close();
  if (heapChunk != nullptr) {
    free(heapChunk);
  }

  if (!writeOk || offset != targetCount) {
    FFat.remove(kTmpLogPath);
    xSemaphoreGive(g_flashMutex);
    if (outMsg) snprintf(outMsg, outMsgSize, "落盘中断（写入失败或车辆重新解锁）");
    return false;
  }

  char finalPath[40];
  uint32_t runId = g_nextRunId++;
  formatRunPath(runId, finalPath, sizeof(finalPath));
  if (FFat.exists(finalPath)) {
    FFat.remove(finalPath);
  }
  if (!FFat.rename(kTmpLogPath, finalPath)) {
    FFat.remove(kTmpLogPath);
    xSemaphoreGive(g_flashMutex);
    if (outMsg) snprintf(outMsg, outMsgSize, "重命名日志文件失败");
    return false;
  }

  portENTER_CRITICAL(&g_bbMux);
  g_ring.markSessionFlushedUpTo(startSeq + (uint32_t)targetCount);
  portEXIT_CRITICAL(&g_bbMux);

  xSemaphoreGive(g_flashMutex);

  Serial.printf("[黑匣子] 已保存 %s (%lu 帧, %.1f KB)\n",
                finalPath, (unsigned long)targetCount, incomingBytes / 1024.0f);
  blackboxLogEvent(millis(), "BBX", finalPath);
  buzzerNotifyShortPip(60);
  if (outMsg) {
    snprintf(outMsg, outMsgSize, "已保存 run_%04lu.bbl (%lu 帧)",
             (unsigned long)runId, (unsigned long)targetCount);
  }
  return true;
}

void blackboxFlushTask(void* pv) {
  (void)pv;
  while (true) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    char msg[96];
    flushSessionToFlashInternal(true, msg, sizeof(msg));
  }
}

// ======================== HTTP 80 浏览器控制台 ========================
const char kIndexHtml[] = R"HTML(<!doctype html>
<html lang="zh-CN"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>ESP32-S3 黑匣子控制台</title>
<style>
body{font-family:-apple-system,BlinkMacSystemFont,sans-serif;background:#0f172a;color:#e2e8f0;margin:0;padding:16px}
.wrap{max-width:920px;margin:0 auto}
.card{background:#1e293b;border:1px solid #334155;border-radius:10px;padding:16px;margin-bottom:14px}
h1{font-size:20px;margin:0 0 12px}h2{font-size:15px;margin:0 0 10px;color:#93c5fd}
.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(220px,1fr));gap:10px}
.kv{background:#0f172a;padding:10px;border-radius:8px;font-size:13px}
.kv b{display:block;font-size:16px;margin-top:4px;color:#f8fafc}
.bar{height:8px;background:#334155;border-radius:99px;overflow:hidden;margin-top:6px}
.fill{height:100%;background:#38bdf8;transition:width .3s}
.btns{display:flex;flex-wrap:wrap;gap:8px}
button,a.btn{background:#2563eb;color:#fff;border:none;border-radius:7px;padding:8px 13px;font-size:13px;cursor:pointer;text-decoration:none;display:inline-block}
button.sec,a.btn.sec{background:#334155}button.warn{background:#dc2626}button.ok{background:#059669}
table{width:100%;border-collapse:collapse;font-size:13px}th,td{padding:8px 6px;border-bottom:1px solid #334155;text-align:left}
#msg{padding:9px 12px;border-radius:7px;background:#0f172a;border-left:4px solid #38bdf8;margin-bottom:12px;font-size:13px;display:none}
pre{background:#0f172a;padding:10px;border-radius:8px;max-height:240px;overflow:auto;font-size:12px;white-space:pre-wrap}
</style></head><body><div class="wrap">
<h1>ESP32-S3 机甲车黑匣子日志控制台</h1>
<div id="msg"></div>
<div class="card"><div class="grid">
<div class="kv">底盘状态<b id="st">-</b></div>
<div class="kv">PSRAM 实时缓冲<b id="ram">-</b><div class="bar"><div id="ramBar" class="fill" style="width:0%"></div></div></div>
<div class="kv">Flash 历史配额 (上限 4MB)<b id="fl">-</b><div class="bar"><div id="flBar" class="fill" style="width:0%;background:#10b981"></div></div></div>
</div></div>
<div class="card"><h2>实时缓冲操作</h2><div class="btns">
<a class="btn" href="/api/log/live.csv">下载实时 CSV</a>
<a class="btn sec" href="/api/log/live.bin">下载实时 .bbl</a>
<button class="ok" onclick="post('/api/log/flush')">立即保存到 Flash</button>
<button class="sec" onclick="loadEvents()">查看事件/异常回包</button>
<button class="warn" onclick="clearMem()">清空内存缓冲</button>
<button class="sec" onclick="refresh()">刷新状态</button>
</div></div>
<div class="card"><div style="display:flex;justify-content:space-between;align-items:center;margin-bottom:8px">
<h2 style="margin:0">Flash 历史会话 (自动 FIFO 轮转)</h2>
<button class="warn" onclick="purgeFlash()">一键清空全部历史日志</button></div>
<table><thead><tr><th>文件名</th><th>大小</th><th>约合 50Hz 时长</th><th>操作</th></tr></thead><tbody id="files"></tbody></table>
</div>
<div class="card" id="evtCard" style="display:none"><h2>离散事件与串口异常回包</h2><pre id="evtPre"></pre></div>
</div>
<script>
function tip(t,err){const m=document.getElementById('msg');m.style.display='block';m.style.borderLeftColor=err?'#ef4444':'#10b981';m.textContent=t}
async function post(url){const r=await fetch(url,{method:'POST'});const t=await r.text();tip(t,!r.ok);refresh()}
async function clearMem(){if(confirm('确认清空当前内存环形缓冲？'))await post('/api/log/clear')}
async function purgeFlash(){if(confirm('确认删除 Flash 中全部历史 .bbl 日志？此操作不可恢复'))await post('/api/log/purge_flash')}
async function delFile(n){if(confirm('删除 '+n+' ?'))await post('/api/log/delete?name='+encodeURIComponent(n))}
async function loadEvents(){const r=await fetch('/api/log/events');document.getElementById('evtCard').style.display='block';document.getElementById('evtPre').textContent=await r.text()||'(暂无事件)'}
async function refresh(){
  try{
    const r=await fetch('/api/log/status');const d=await r.json();
    document.getElementById('st').textContent=(d.armed?'ARMED':'DISARMED')+' | '+d.vbat.toFixed(2)+'V | Fault='+d.fault;
    const rp=d.ring_cap?Math.round(d.ring_count*100/d.ring_cap):0;
    document.getElementById('ram').textContent=d.ring_count+' / '+d.ring_cap+' 帧 (待落盘 '+d.pending_count+')';
    document.getElementById('ramBar').style.width=rp+'%';
    const fp=d.flash_quota_kb?Math.round(d.flash_used_kb*100/d.flash_quota_kb):0;
    document.getElementById('fl').textContent=d.flash_used_kb+' / '+d.flash_quota_kb+' KB ('+d.files.length+'/'+d.max_files+' 文件, 物理余 '+d.flash_free_kb+' KB)';
    document.getElementById('flBar').style.width=Math.min(100,fp)+'%';
    const tb=document.getElementById('files');tb.innerHTML='';
    d.files.slice().reverse().forEach(f=>{
      const sec=Math.max(0,(f.size-32)/84/50).toFixed(1);
      const tr=document.createElement('tr');
      tr.innerHTML=`<td>${f.name}</td><td>${(f.size/1024).toFixed(1)} KB</td><td>${sec} s</td><td class="btns">`+
        `<a class="btn" href="/api/log/file?name=${encodeURIComponent(f.name)}&format=csv">CSV</a>`+
        `<a class="btn sec" href="/api/log/file?name=${encodeURIComponent(f.name)}">.bbl</a>`+
        `<button class="warn" onclick="delFile('${f.name}')">删除</button></td>`;
      tb.appendChild(tr);
    });
  }catch(e){}
}
refresh();setInterval(refresh,3000);
</script></body></html>)HTML";

esp_err_t sendJsonError(httpd_req_t* req, const char* status, const char* msg) {
  httpd_resp_set_status(req, status);
  httpd_resp_set_type(req, "text/plain; charset=utf-8");
  return httpd_resp_send(req, msg, HTTPD_RESP_USE_STRLEN);
}

bool getQueryParam(httpd_req_t* req, const char* key, char* out, size_t outSize) {
  size_t qlen = httpd_req_get_url_query_len(req);
  if (qlen == 0 || qlen > 256) return false;
  char qbuf[260];
  if (httpd_req_get_url_query_str(req, qbuf, sizeof(qbuf)) != ESP_OK) return false;
  return httpd_query_key_value(qbuf, key, out, outSize) == ESP_OK;
}

esp_err_t handleIndex(httpd_req_t* req) {
  httpd_resp_set_type(req, "text/html; charset=utf-8");
  return httpd_resp_send(req, kIndexHtml, HTTPD_RESP_USE_STRLEN);
}

String buildStatusJson() {
  MotorTelemetry mt;
  motorGetTelemetry(mt);

  size_t ringCount = 0, ringCap = 0, pending = 0;
  portENTER_CRITICAL(&g_bbMux);
  ringCount = g_ring.count();
  ringCap = g_ring.capacity();
  pending = g_ring.pendingSessionCount();
  portEXIT_CRITICAL(&g_bbMux);

  uint32_t flashUsed = 0;
  std::vector<BlackboxFileEntry> files;
  uint32_t flashFree = 0;
  if (g_ffatReady && xSemaphoreTake(g_flashMutex, pdMS_TO_TICKS(300)) == pdTRUE) {
    files = scanSortedFlashFiles(&flashUsed);
    flashFree = (uint32_t)FFat.freeBytes();
    xSemaphoreGive(g_flashMutex);
  }

  String json;
  json.reserve(1024);
  json += "{\"armed\":";
  json += mt.armed ? "true" : "false";
  json += ",\"moving\":";
  json += mt.moving ? "true" : "false";
  json += ",\"vbat\":";
  json += String(mt.batteryVolt, 2);
  json += ",\"fault\":\"";
  json += motorFaultToString(mt.fault);
  json += "\",\"psram\":";
  json += g_usingPsram ? "true" : "false";
  json += ",\"ring_count\":";
  json += (unsigned long)ringCount;
  json += ",\"ring_cap\":";
  json += (unsigned long)ringCap;
  json += ",\"pending_count\":";
  json += (unsigned long)pending;
  json += ",\"ffat_ready\":";
  json += g_ffatReady ? "true" : "false";
  json += ",\"flash_used_kb\":";
  json += (unsigned long)(flashUsed / 1024U);
  json += ",\"flash_quota_kb\":";
  json += (unsigned long)(BLACKBOX_FLASH_QUOTA_BYTES / 1024U);
  json += ",\"flash_free_kb\":";
  json += (unsigned long)(flashFree / 1024U);
  json += ",\"max_files\":";
  json += BLACKBOX_MAX_FLASH_FILES;
  json += ",\"files\":[";
  for (size_t i = 0; i < files.size(); ++i) {
    if (i > 0) json += ",";
    char nameBuf[24];
    snprintf(nameBuf, sizeof(nameBuf), "run_%04lu.bbl", (unsigned long)files[i].runId);
    json += "{\"name\":\"";
    json += nameBuf;
    json += "\",\"size\":";
    json += (unsigned long)files[i].sizeBytes;
    json += "}";
  }
  json += "]}";
  return json;
}

esp_err_t handleStatus(httpd_req_t* req) {
  String json = buildStatusJson();
  httpd_resp_set_type(req, "application/json; charset=utf-8");
  return httpd_resp_send(req, json.c_str(), json.length());
}

esp_err_t handleLiveBin(httpd_req_t* req) {
  size_t totalCount = 0;
  BlackboxRecord firstRec = {}, lastRec = {};
  portENTER_CRITICAL(&g_bbMux);
  totalCount = g_ring.count();
  if (totalCount > 0) {
    g_ring.copyOldest(0, &firstRec, 1);
    g_ring.copyOldest(totalCount - 1, &lastRec, 1);
  }
  portEXIT_CRITICAL(&g_bbMux);

  httpd_resp_set_type(req, "application/octet-stream");
  httpd_resp_set_hdr(req, "Content-Disposition", "attachment; filename=\"esp32_car_live.bbl\"");

  BlackboxFileHeader hdr = makeFileHeader((uint32_t)totalCount, firstRec.tsMs, lastRec.tsMs);
  esp_err_t res = httpd_resp_send_chunk(req, (const char*)&hdr, sizeof(hdr));
  if (res != ESP_OK) return res;

  constexpr size_t kBatch = 16;
  BlackboxRecord batch[kBatch];
  size_t offset = 0;
  while (offset < totalCount) {
    size_t got = 0;
    portENTER_CRITICAL(&g_bbMux);
    got = g_ring.copyOldest(offset, batch, kBatch);
    portEXIT_CRITICAL(&g_bbMux);
    if (got == 0) break;
    res = httpd_resp_send_chunk(req, (const char*)batch, got * sizeof(BlackboxRecord));
    if (res != ESP_OK) return res;
    offset += got;
  }
  return httpd_resp_send_chunk(req, nullptr, 0);
}

esp_err_t handleLiveCsv(httpd_req_t* req) {
  size_t totalCount = 0;
  portENTER_CRITICAL(&g_bbMux);
  totalCount = g_ring.count();
  portEXIT_CRITICAL(&g_bbMux);

  httpd_resp_set_type(req, "text/csv; charset=utf-8");
  httpd_resp_set_hdr(req, "Content-Disposition", "attachment; filename=\"esp32_car_live.csv\"");

  char line[512];
  size_t hlen = BlackboxRingBuffer::formatCsvHeader(line, sizeof(line));
  esp_err_t res = httpd_resp_send_chunk(req, line, hlen);
  if (res != ESP_OK) return res;

  constexpr size_t kBatch = 16;
  BlackboxRecord batch[kBatch];
  size_t offset = 0;
  while (offset < totalCount) {
    size_t got = 0;
    portENTER_CRITICAL(&g_bbMux);
    got = g_ring.copyOldest(offset, batch, kBatch);
    portEXIT_CRITICAL(&g_bbMux);
    if (got == 0) break;
    for (size_t i = 0; i < got; ++i) {
      size_t n = BlackboxRingBuffer::formatCsvRow(batch[i], line, sizeof(line));
      res = httpd_resp_send_chunk(req, line, n);
      if (res != ESP_OK) return res;
    }
    offset += got;
  }
  return httpd_resp_send_chunk(req, nullptr, 0);
}

esp_err_t handleEvents(httpd_req_t* req) {
  char* out = (char*)malloc(BLACKBOX_TEXT_RING_BYTES + 1);
  if (!out) {
    return sendJsonError(req, "500 Internal Server Error", "Out of memory");
  }
  size_t len = 0;
  portENTER_CRITICAL(&g_bbMux);
  len = g_textRing.copyOrdered(out, BLACKBOX_TEXT_RING_BYTES + 1);
  portEXIT_CRITICAL(&g_bbMux);

  httpd_resp_set_type(req, "text/plain; charset=utf-8");
  esp_err_t res = httpd_resp_send(req, out, len);
  free(out);
  return res;
}

esp_err_t handleFileDownload(httpd_req_t* req) {
  if (!g_ffatReady) {
    return sendJsonError(req, "503 Service Unavailable", "FFat unavailable");
  }
  char name[32] = {};
  uint32_t runId = 0;
  if (!getQueryParam(req, "name", name, sizeof(name)) || !blackboxParseRunFilename(name, runId)) {
    return sendJsonError(req, "400 Bad Request", "非法文件名");
  }
  char fmt[12] = {};
  bool asCsv = getQueryParam(req, "format", fmt, sizeof(fmt)) && strcmp(fmt, "csv") == 0;

  char path[40];
  formatRunPath(runId, path, sizeof(path));

  if (xSemaphoreTake(g_flashMutex, pdMS_TO_TICKS(1500)) != pdTRUE) {
    return sendJsonError(req, "503 Service Unavailable", "Flash busy");
  }
  File f = FFat.open(path, FILE_READ);
  if (!f) {
    xSemaphoreGive(g_flashMutex);
    return sendJsonError(req, "404 Not Found", "文件不存在");
  }

  esp_err_t res = ESP_OK;
  if (!asCsv) {
    char disp[64];
    snprintf(disp, sizeof(disp), "attachment; filename=\"%s\"", name);
    httpd_resp_set_type(req, "application/octet-stream");
    httpd_resp_set_hdr(req, "Content-Disposition", disp);

    uint8_t buf[2048];
    while (f.available() > 0) {
      int n = f.read(buf, sizeof(buf));
      if (n <= 0) break;
      res = httpd_resp_send_chunk(req, (const char*)buf, (size_t)n);
      if (res != ESP_OK) break;
    }
    if (res == ESP_OK) res = httpd_resp_send_chunk(req, nullptr, 0);
  } else {
    char disp[64];
    snprintf(disp, sizeof(disp), "attachment; filename=\"run_%04lu.csv\"", (unsigned long)runId);
    httpd_resp_set_type(req, "text/csv; charset=utf-8");
    httpd_resp_set_hdr(req, "Content-Disposition", disp);

    BlackboxFileHeader hdr;
    if (f.read((uint8_t*)&hdr, sizeof(hdr)) != sizeof(hdr) ||
        memcmp(hdr.magic, "BBL1", 4) != 0 || hdr.recordSize != sizeof(BlackboxRecord)) {
      f.close();
      xSemaphoreGive(g_flashMutex);
      return sendJsonError(req, "422 Unprocessable Entity", "损坏的 BBL 文件头");
    }

    char line[512];
    size_t hlen = BlackboxRingBuffer::formatCsvHeader(line, sizeof(line));
    res = httpd_resp_send_chunk(req, line, hlen);
    BlackboxRecord rec;
    while (res == ESP_OK && f.read((uint8_t*)&rec, sizeof(rec)) == sizeof(rec)) {
      size_t n = BlackboxRingBuffer::formatCsvRow(rec, line, sizeof(line));
      res = httpd_resp_send_chunk(req, line, n);
    }
    if (res == ESP_OK) res = httpd_resp_send_chunk(req, nullptr, 0);
  }

  f.close();
  xSemaphoreGive(g_flashMutex);
  return res;
}

esp_err_t handleFlush(httpd_req_t* req) {
  if (!isChassisIdleSafe()) {
    return sendJsonError(req, "409 Conflict", "车辆未停稳（运动中或有摇杆输入），禁止写 Flash");
  }
  char msg[96];
  bool ok = flushSessionToFlashInternal(false, msg, sizeof(msg));
  httpd_resp_set_status(req, ok ? "200 OK" : "409 Conflict");
  httpd_resp_set_type(req, "text/plain; charset=utf-8");
  return httpd_resp_send(req, msg, HTTPD_RESP_USE_STRLEN);
}

esp_err_t handleClearMem(httpd_req_t* req) {
  portENTER_CRITICAL(&g_bbMux);
  g_ring.clear();
  g_textRing.clear();
  portEXIT_CRITICAL(&g_bbMux);
  httpd_resp_set_type(req, "text/plain; charset=utf-8");
  return httpd_resp_send(req, "已清空 PSRAM 实时缓冲与事件日志", HTTPD_RESP_USE_STRLEN);
}

esp_err_t handleDeleteFile(httpd_req_t* req) {
  if (!isChassisIdleSafe()) {
    return sendJsonError(req, "409 Conflict", "车辆未停稳，禁止删除 Flash 日志");
  }
  if (!g_ffatReady) {
    return sendJsonError(req, "503 Service Unavailable", "FFat 未就绪");
  }
  char name[32] = {};
  uint32_t runId = 0;
  if (!getQueryParam(req, "name", name, sizeof(name)) || !blackboxParseRunFilename(name, runId)) {
    return sendJsonError(req, "400 Bad Request", "非法文件名");
  }
  char path[40];
  formatRunPath(runId, path, sizeof(path));

  if (xSemaphoreTake(g_flashMutex, pdMS_TO_TICKS(1500)) != pdTRUE) {
    return sendJsonError(req, "503 Service Unavailable", "Flash 正忙");
  }
  bool ok = FFat.exists(path) && FFat.remove(path);
  xSemaphoreGive(g_flashMutex);

  httpd_resp_set_status(req, ok ? "200 OK" : "404 Not Found");
  httpd_resp_set_type(req, "text/plain; charset=utf-8");
  return httpd_resp_send(req, ok ? "已删除指定日志文件" : "文件不存在", HTTPD_RESP_USE_STRLEN);
}

bool purgeFlashFilesInternal(char* outMsg, size_t outMsgSize) {
  if (!isChassisIdleSafe()) {
    if (outMsg) snprintf(outMsg, outMsgSize, "车辆未停稳，禁止清空 Flash 历史日志");
    return false;
  }
  if (!g_ffatReady) {
    if (outMsg) snprintf(outMsg, outMsgSize, "FFat 未就绪");
    return false;
  }
  if (xSemaphoreTake(g_flashMutex, pdMS_TO_TICKS(2000)) != pdTRUE) {
    if (outMsg) snprintf(outMsg, outMsgSize, "Flash 正忙");
    return false;
  }
  auto files = scanSortedFlashFiles();
  for (const auto& f : files) {
    char path[40];
    formatRunPath(f.runId, path, sizeof(path));
    FFat.remove(path);
  }
  if (FFat.exists(kTmpLogPath)) {
    FFat.remove(kTmpLogPath);
  }
  g_nextRunId = 1;
  xSemaphoreGive(g_flashMutex);
  if (outMsg) {
    snprintf(outMsg, outMsgSize, "已清空全部 %u 个 Flash 历史日志文件，编号重置为 run_0001.bbl",
             (unsigned)files.size());
  }
  return true;
}

esp_err_t handlePurgeFlash(httpd_req_t* req) {
  char msg[96];
  bool ok = purgeFlashFilesInternal(msg, sizeof(msg));
  httpd_resp_set_status(req, ok ? "200 OK" : "409 Conflict");
  httpd_resp_set_type(req, "text/plain; charset=utf-8");
  return httpd_resp_send(req, msg, HTTPD_RESP_USE_STRLEN);
}

// ======================== Core 0 原生 USB 串口导出服务 ========================
void serialWriteAll(const uint8_t* data, size_t len) {
  if (data == nullptr || len == 0) return;
  size_t off = 0;
  uint32_t startMs = millis();
  while (off < len) {
    size_t n = Serial.write(data + off, len - off);
    if (n > 0) {
      off += n;
    } else {
      if ((int32_t)(millis() - startMs) > 1000) break;
      vTaskDelay(1);
    }
  }
}

struct SerialB64Streamer {
  static constexpr size_t kChunkRaw = 96;  // 96B -> 128 chars Base64
  uint8_t  pending[kChunkRaw];
  size_t   pendingLen = 0;
  uint32_t crc        = 0xFFFFFFFFU;
  uint32_t linesSent  = 0;

  void begin(const char* name, size_t totalBytes) {
    g_serialExportBusy = true;
    pendingLen = 0;
    crc = 0xFFFFFFFFU;
    linesSent = 0;
    char line[128];
    int n = snprintf(line, sizeof(line), "@@BBX_BEGIN %s %lu\n", name, (unsigned long)totalBytes);
    if (n > 0) {
      serialWriteAll((const uint8_t*)line, (size_t)n);
    }
  }

  void flushPending() {
    if (pendingLen == 0) return;
    char line[160];
    memcpy(line, "@@BBX_DATA ", 11);
    size_t b64Len = blackboxBase64Encode(pending, pendingLen, line + 11, sizeof(line) - 12);
    if (b64Len > 0) {
      size_t totalLen = 12 + b64Len;
      line[11 + b64Len] = '\n';
      // 流控：等待 HWCDC 发送缓冲有足够余量再入队，杜绝大文件高速导出触发背压丢字节
      uint32_t waitStart = millis();
      while (Serial.availableForWrite() < (int)totalLen) {
        if ((int32_t)(millis() - waitStart) > 500) break;
        vTaskDelay(1);
      }
      serialWriteAll((const uint8_t*)line, totalLen);
      linesSent++;
      if ((linesSent % 4U) == 0U) {
        vTaskDelay(1);
      }
    }
    pendingLen = 0;
  }

  void feed(const uint8_t* data, size_t len) {
    if (data == nullptr || len == 0) return;
    crc = blackboxCrc32Update(crc, data, len);
    size_t off = 0;
    while (off < len) {
      size_t space = kChunkRaw - pendingLen;
      size_t take = ((len - off) < space) ? (len - off) : space;
      memcpy(pending + pendingLen, data + off, take);
      pendingLen += take;
      off += take;
      if (pendingLen == kChunkRaw) {
        flushPending();
      }
    }
  }

  void end() {
    flushPending();
    uint32_t finalCrc = blackboxCrc32Final(crc);
    char line[64];
    int n = snprintf(line, sizeof(line), "@@BBX_END %08lx\n", (unsigned long)finalCrc);
    if (n > 0) {
      serialWriteAll((const uint8_t*)line, (size_t)n);
    }
    g_serialExportBusy = false;
  }
};

void serialHandleLive() {
  size_t totalCount = 0;
  BlackboxRecord firstRec = {}, lastRec = {};
  portENTER_CRITICAL(&g_bbMux);
  totalCount = g_ring.count();
  if (totalCount > 0) {
    g_ring.copyOldest(0, &firstRec, 1);
    g_ring.copyOldest(totalCount - 1, &lastRec, 1);
  }
  portEXIT_CRITICAL(&g_bbMux);

  size_t totalBytes = sizeof(BlackboxFileHeader) + totalCount * sizeof(BlackboxRecord);
  BlackboxFileHeader hdr = makeFileHeader((uint32_t)totalCount, firstRec.tsMs, lastRec.tsMs);

  SerialB64Streamer st;
  st.begin("live.bbl", totalBytes);
  st.feed((const uint8_t*)&hdr, sizeof(hdr));

  constexpr size_t kBatch = 16;
  BlackboxRecord batch[kBatch];
  size_t offset = 0;
  while (offset < totalCount) {
    size_t remain = totalCount - offset;
    size_t want = (remain < kBatch) ? remain : kBatch;
    size_t got = 0;
    portENTER_CRITICAL(&g_bbMux);
    got = g_ring.copyOldest(offset, batch, want);
    portEXIT_CRITICAL(&g_bbMux);
    if (got == 0) break;
    st.feed((const uint8_t*)batch, got * sizeof(BlackboxRecord));
    offset += got;
  }
  st.end();
}

void serialHandleGet(uint32_t runId) {
  if (!g_ffatReady) {
    Serial.println("@@BBX_ERR FFat 未就绪");
    return;
  }
  char name[24];
  snprintf(name, sizeof(name), "run_%04lu.bbl", (unsigned long)runId);
  char path[40];
  formatRunPath(runId, path, sizeof(path));

  if (xSemaphoreTake(g_flashMutex, pdMS_TO_TICKS(1500)) != pdTRUE) {
    Serial.println("@@BBX_ERR Flash 正忙");
    return;
  }
  File f = FFat.open(path, FILE_READ);
  if (!f) {
    xSemaphoreGive(g_flashMutex);
    Serial.println("@@BBX_ERR 文件不存在");
    return;
  }
  size_t fileSize = (size_t)f.size();
  SerialB64Streamer st;
  st.begin(name, fileSize);
  uint8_t buf[SerialB64Streamer::kChunkRaw];
  while (f.available() > 0) {
    int n = f.read(buf, sizeof(buf));
    if (n <= 0) break;
    st.feed(buf, (size_t)n);
  }
  st.end();
  f.close();
  xSemaphoreGive(g_flashMutex);
}

void serialHandleRead(uint32_t runId, uint32_t offset, uint32_t length) {
  if (!g_ffatReady) {
    Serial.println("@@BBX_ERR FFat 未就绪");
    return;
  }
  char name[24];
  snprintf(name, sizeof(name), "run_%04lu.bbl", (unsigned long)runId);
  char path[40];
  formatRunPath(runId, path, sizeof(path));

  if (xSemaphoreTake(g_flashMutex, pdMS_TO_TICKS(1500)) != pdTRUE) {
    Serial.println("@@BBX_ERR Flash 正忙");
    return;
  }
  File f = FFat.open(path, FILE_READ);
  if (!f) {
    xSemaphoreGive(g_flashMutex);
    Serial.println("@@BBX_ERR 文件不存在");
    return;
  }
  uint32_t fileSize = (uint32_t)f.size();
  uint32_t actualLen = (offset >= fileSize) ? 0U
                       : (((fileSize - offset) < length) ? (fileSize - offset) : length);
  SerialB64Streamer st;
  st.begin(name, actualLen);
  if (actualLen > 0 && f.seek(offset)) {
    uint32_t rem = actualLen;
    uint8_t buf[SerialB64Streamer::kChunkRaw];
    while (rem > 0) {
      size_t want = (rem < sizeof(buf)) ? (size_t)rem : sizeof(buf);
      int n = f.read(buf, want);
      if (n <= 0) break;
      st.feed(buf, (size_t)n);
      rem -= (uint32_t)n;
    }
  }
  st.end();
  f.close();
  xSemaphoreGive(g_flashMutex);
}

void serialHandleEvents() {
  char* out = (char*)malloc(BLACKBOX_TEXT_RING_BYTES + 1);
  if (!out) {
    Serial.println("@@BBX_ERR Out of memory");
    return;
  }
  size_t len = 0;
  portENTER_CRITICAL(&g_bbMux);
  len = g_textRing.copyOrdered(out, BLACKBOX_TEXT_RING_BYTES + 1);
  portEXIT_CRITICAL(&g_bbMux);

  SerialB64Streamer st;
  st.begin("events.txt", len);
  st.feed((const uint8_t*)out, len);
  st.end();
  free(out);
}

void processSerialLine(const char* line) {
  BlackboxSerialCmd cmd = blackboxParseSerialCmd(line);
  switch (cmd.type) {
    case BlackboxSerialCmdType::kNone:
      return;
    case BlackboxSerialCmdType::kPing:
      Serial.println("@@BBX_PONG");
      return;
    case BlackboxSerialCmdType::kStatus: {
      String json = buildStatusJson();
      Serial.print("@@BBX_JSON ");
      Serial.println(json);
      return;
    }
    case BlackboxSerialCmdType::kLive:
      serialHandleLive();
      return;
    case BlackboxSerialCmdType::kGet:
      serialHandleGet(cmd.runId);
      return;
    case BlackboxSerialCmdType::kRead:
      serialHandleRead(cmd.runId, cmd.offset, cmd.length);
      return;
    case BlackboxSerialCmdType::kEvents:
      serialHandleEvents();
      return;
    case BlackboxSerialCmdType::kFlush: {
      if (!isChassisIdleSafe()) {
        Serial.println("@@BBX_ERR 车辆未停稳（运动中或有摇杆输入），禁止写 Flash");
        return;
      }
      char msg[96];
      bool ok = flushSessionToFlashInternal(false, msg, sizeof(msg));
      Serial.printf("%s %s\n", ok ? "@@BBX_OK" : "@@BBX_ERR", msg);
      return;
    }
    case BlackboxSerialCmdType::kClear:
      portENTER_CRITICAL(&g_bbMux);
      g_ring.clear();
      g_textRing.clear();
      portEXIT_CRITICAL(&g_bbMux);
      Serial.println("@@BBX_OK 已清空 PSRAM 实时缓冲与事件日志");
      return;
    case BlackboxSerialCmdType::kDelete: {
      if (!isChassisIdleSafe()) {
        Serial.println("@@BBX_ERR 车辆未停稳，禁止删除 Flash 日志");
        return;
      }
      if (!g_ffatReady) {
        Serial.println("@@BBX_ERR FFat 未就绪");
        return;
      }
      char path[40];
      formatRunPath(cmd.runId, path, sizeof(path));
      if (xSemaphoreTake(g_flashMutex, pdMS_TO_TICKS(1500)) != pdTRUE) {
        Serial.println("@@BBX_ERR Flash 正忙");
        return;
      }
      bool ok = FFat.exists(path) && FFat.remove(path);
      xSemaphoreGive(g_flashMutex);
      Serial.println(ok ? "@@BBX_OK 已删除指定日志文件" : "@@BBX_ERR 文件不存在");
      return;
    }
    case BlackboxSerialCmdType::kPurge: {
      char msg[96];
      bool ok = purgeFlashFilesInternal(msg, sizeof(msg));
      Serial.printf("%s %s\n", ok ? "@@BBX_OK" : "@@BBX_ERR", msg);
      return;
    }
    case BlackboxSerialCmdType::kInvalid:
    default:
      Serial.println("@@BBX_ERR 无效命令（支持 PING/STATUS/LIVE/GET/EVENTS/FLUSH/CLEAR/DELETE/PURGE）");
      return;
  }
}

void blackboxSerialTask(void* pv) {
  (void)pv;
  char line[128];
  size_t lineLen = 0;
  bool overflow = false;

  auto feedByte = [&](uint8_t c) {
    if (c == '\r' || c == '\n') {
      if (!overflow && lineLen > 0) {
        line[lineLen] = '\0';
        processSerialLine(line);
      }
      lineLen = 0;
      overflow = false;
    } else if (!overflow) {
      if (lineLen + 1 < sizeof(line)) {
        line[lineLen++] = (char)c;
      } else {
        overflow = true;
      }
    }
  };

#if BBX_USE_HWCDC_LL_RX == 1
  // USB_UART_CHIP_RESET 不复位 USB-Serial/JTAG 外设，先排空残留的硬件 RX FIFO
  while (usb_serial_jtag_ll_rxfifo_data_available()) {
    uint8_t drain[64];
    if (usb_serial_jtag_ll_read_rxfifo(drain, sizeof(drain)) == 0) break;
  }
#endif
  while (Serial.available() > 0) {
    (void)Serial.read();
  }
  Serial.println("[黑匣子] BlackboxSerial Core 0 接收任务已启动");

  while (true) {
    bool gotAny = false;
    while (Serial.available() > 0) {
      int c = Serial.read();
      if (c < 0) break;
      gotAny = true;
      feedByte((uint8_t)c);
    }
#if BBX_USE_HWCDC_LL_RX == 1
    // 兜底直接轮询硬件 RX FIFO，避免 HWCDC 错过 OUT_RECV_PKT 边沿导致收不到指令
    while (usb_serial_jtag_ll_rxfifo_data_available()) {
      uint8_t raw[64];
      uint32_t n = usb_serial_jtag_ll_read_rxfifo(raw, sizeof(raw));
      if (n == 0) break;
      gotAny = true;
      for (uint32_t i = 0; i < n; ++i) {
        feedByte(raw[i]);
      }
    }
#endif
    if (!gotAny) {
      vTaskDelay(pdMS_TO_TICKS(15));
    }
  }
}

// 开机抢救因写盘途中突然断电遗留的 .writing.tmp 文件
void recoverInterruptedTmpFile() {
  if (!FFat.exists(kTmpLogPath)) return;
  File f = FFat.open(kTmpLogPath, "r+");
  if (!f) {
    FFat.remove(kTmpLogPath);
    return;
  }
  size_t fsz = (size_t)f.size();
  BlackboxFileHeader hdr;
  if (fsz < sizeof(BlackboxFileHeader) ||
      f.read((uint8_t*)&hdr, sizeof(hdr)) != sizeof(hdr) ||
      memcmp(hdr.magic, "BBL1", 4) != 0 ||
      hdr.recordSize != sizeof(BlackboxRecord)) {
    f.close();
    FFat.remove(kTmpLogPath);
    Serial.println("[黑匣子] 清理损坏的临时日志文件");
    return;
  }
  size_t fullRecsOnDisk = (fsz - sizeof(BlackboxFileHeader)) / sizeof(BlackboxRecord);
  size_t actualRecs = (fullRecsOnDisk < hdr.recordCount) ? fullRecsOnDisk : hdr.recordCount;
  if (actualRecs < BLACKBOX_MIN_AUTO_FLUSH_RECORDS) {
    f.close();
    FFat.remove(kTmpLogPath);
    Serial.println("[黑匣子] 临时日志文件帧数过少，已清理");
    return;
  }
  BlackboxRecord lastRec = {};
  size_t lastOff = sizeof(BlackboxFileHeader) + (actualRecs - 1) * sizeof(BlackboxRecord);
  if (f.seek(lastOff) && f.read((uint8_t*)&lastRec, sizeof(lastRec)) == sizeof(lastRec)) {
    hdr.recordCount = (uint32_t)actualRecs;
    hdr.endTsMs = lastRec.tsMs;
    if (f.seek(0)) {
      f.write((const uint8_t*)&hdr, sizeof(hdr));
    }
  }
  f.close();

  char finalPath[40];
  uint32_t runId = g_nextRunId++;
  formatRunPath(runId, finalPath, sizeof(finalPath));
  if (FFat.exists(finalPath)) {
    FFat.remove(finalPath);
  }
  if (FFat.rename(kTmpLogPath, finalPath)) {
    Serial.printf("[黑匣子] 已抢救上次断电未完成的日志: %s (%lu 帧)\n",
                  finalPath, (unsigned long)actualRecs);
  } else {
    FFat.remove(kTmpLogPath);
    Serial.println("[黑匣子] 抢救临时日志重命名失败，已清理");
  }
}

}  // namespace

void blackboxStorageInit() {
  if (g_flashMutex == nullptr) {
    g_flashMutex = xSemaphoreCreateMutex();
  }

  size_t capRecords = BLACKBOX_PSRAM_BYTES / sizeof(BlackboxRecord);
  if (psramFound()) {
    g_ringStorage = (BlackboxRecord*)ps_malloc(capRecords * sizeof(BlackboxRecord));
    g_usingPsram = (g_ringStorage != nullptr);
  }
  if (g_ringStorage == nullptr) {
    capRecords = BLACKBOX_DRAM_FALLBACK_BYTES / sizeof(BlackboxRecord);
    g_ringStorage = (BlackboxRecord*)malloc(capRecords * sizeof(BlackboxRecord));
    g_usingPsram = false;
  }
  g_ringCapacity = (g_ringStorage != nullptr) ? capRecords : 0;
  g_ring.init(g_ringStorage, g_ringCapacity);

  g_textStorage = (char*)malloc(BLACKBOX_TEXT_RING_BYTES);
  g_textRing.init(g_textStorage, g_textStorage ? BLACKBOX_TEXT_RING_BYTES : 0);

  g_ffatReady = FFat.begin(true);
  if (g_ffatReady) {
    if (!FFat.exists(kLogDir)) {
      FFat.mkdir(kLogDir);
    }
    auto files = scanSortedFlashFiles();
    if (!files.empty()) {
      g_nextRunId = files.back().runId + 1;
    }
    recoverInterruptedTmpFile();
    enforceFlashQuotaForIncoming(0);
    files = scanSortedFlashFiles();
    Serial.printf("[黑匣子] 存储就绪: %s=%lu 帧, FFat 总=%lu KB / 余=%lu KB, 历史=%u 文件\n",
                  g_usingPsram ? "PSRAM" : "DRAM",
                  (unsigned long)g_ringCapacity,
                  (unsigned long)(FFat.totalBytes() / 1024U),
                  (unsigned long)(FFat.freeBytes() / 1024U),
                  (unsigned)files.size());
  } else {
    Serial.println("[黑匣子] FFat 挂载失败，仅启用内存环形录制");
  }
}

void blackboxHttpStart() {
  if (g_flushTask == nullptr && g_ffatReady) {
    xTaskCreatePinnedToCore(blackboxFlushTask, "BlackboxFlush", 10240,
                            nullptr, 1, &g_flushTask, 0);
  }

  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.server_port = BLACKBOX_HTTP_PORT;
  config.ctrl_port = 32770;
  config.core_id = 0;
  config.stack_size = 8192;
  config.max_uri_handlers = 12;

  if (httpd_start(&g_logHttpd, &config) == ESP_OK) {
    const httpd_uri_t uris[] = {
      {"/", HTTP_GET, handleIndex, nullptr},
      {"/api/log/status", HTTP_GET, handleStatus, nullptr},
      {"/api/log/live.bin", HTTP_GET, handleLiveBin, nullptr},
      {"/api/log/live.csv", HTTP_GET, handleLiveCsv, nullptr},
      {"/api/log/events", HTTP_GET, handleEvents, nullptr},
      {"/api/log/file", HTTP_GET, handleFileDownload, nullptr},
      {"/api/log/flush", HTTP_POST, handleFlush, nullptr},
      {"/api/log/clear", HTTP_POST, handleClearMem, nullptr},
      {"/api/log/delete", HTTP_POST, handleDeleteFile, nullptr},
      {"/api/log/purge_flash", HTTP_POST, handlePurgeFlash, nullptr},
    };
    for (const auto& u : uris) {
      httpd_register_uri_handler(g_logHttpd, &u);
    }
    Serial.printf("[黑匣子] Web 控制台已启动: http://192.168.4.1:%d/\n", BLACKBOX_HTTP_PORT);
  } else {
    Serial.println("[黑匣子] HTTP 控制台启动失败（不影响控车）");
  }
}

void blackboxSerialStart() {
  if (g_serialTask == nullptr) {
    xTaskCreatePinnedToCore(blackboxSerialTask, "BlackboxSerial", 8192,
                            nullptr, 1, &g_serialTask, 0);
    Serial.println("[黑匣子] USB 串口导出服务已就绪 (BBX PING/STATUS/LIVE/GET/EVENTS/FLUSH/CLEAR/DELETE)");
  }
}

bool blackboxIsSerialExporting() {
  return g_serialExportBusy;
}

void blackboxRecordFromCtrl(const BlackboxRecord& rec) {
  portENTER_CRITICAL(&g_bbMux);
  g_ring.push(rec);
  portEXIT_CRITICAL(&g_bbMux);
}

void blackboxLogEvent(uint32_t tsMs, const char* tag, const char* msg) {
  portENTER_CRITICAL(&g_bbMux);
  g_textRing.appendLine(tsMs, tag, msg);
  portEXIT_CRITICAL(&g_bbMux);
}

void blackboxNotifyAutoFlush() {
#if BLACKBOX_AUTO_FLUSH_FFAT == 1
  if (g_flushTask != nullptr && g_ffatReady) {
    xTaskNotifyGive(g_flushTask);
  }
#endif
}

#else
void blackboxStorageInit() {}
void blackboxHttpStart() {}
void blackboxSerialStart() {}
bool blackboxIsSerialExporting() { return false; }
void blackboxRecordFromCtrl(const BlackboxRecord& rec) { (void)rec; }
void blackboxLogEvent(uint32_t tsMs, const char* tag, const char* msg) {
  (void)tsMs; (void)tag; (void)msg;
}
void blackboxNotifyAutoFlush() {}
#endif
