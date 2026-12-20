#include "blackbox_core.h"
#include <cstdio>
#include <cstring>

void BlackboxRingBuffer::init(BlackboxRecord* storage, size_t capacity) {
  storage_ = storage;
  cap_ = (storage != nullptr) ? capacity : 0;
  clear();
}

void BlackboxRingBuffer::clear() {
  writeIdx_ = 0;
  count_ = 0;
  totalPushed_ = 0;
  sessionStartSeq_ = 0;
}

void BlackboxRingBuffer::push(const BlackboxRecord& rec) {
  if (storage_ == nullptr || cap_ == 0) return;
  storage_[writeIdx_] = rec;
  writeIdx_ = (writeIdx_ + 1) % cap_;
  if (count_ < cap_) {
    count_++;
  }
  totalPushed_++;
}

size_t BlackboxRingBuffer::copyOldest(size_t offset, BlackboxRecord* out, size_t maxCount) const {
  if (storage_ == nullptr || out == nullptr || maxCount == 0 || offset >= count_) {
    return 0;
  }
  size_t avail = count_ - offset;
  size_t toCopy = (avail < maxCount) ? avail : maxCount;
  size_t oldestIdx = (count_ == cap_) ? writeIdx_ : 0;
  size_t idx = (oldestIdx + offset) % cap_;
  for (size_t i = 0; i < toCopy; ++i) {
    out[i] = storage_[idx];
    idx = (idx + 1) % cap_;
  }
  return toCopy;
}

size_t BlackboxRingBuffer::pendingSessionCount() const {
  uint32_t diff = totalPushed_ - sessionStartSeq_;
  size_t pending = (size_t)diff;
  return (pending > count_) ? count_ : pending;
}

size_t BlackboxRingBuffer::copySessionWindow(size_t maxRecords, size_t offset,
                                             BlackboxRecord* out, size_t maxCount) const {
  if (storage_ == nullptr || out == nullptr || maxCount == 0 || maxRecords == 0) {
    return 0;
  }
  size_t pending = pendingSessionCount();
  if (pending == 0) return 0;

  size_t windowLen = (pending > maxRecords) ? maxRecords : pending;
  if (offset >= windowLen) return 0;

  size_t baseOffsetInRing = count_ - windowLen;
  return copyOldest(baseOffsetInRing + offset, out,
                    ((windowLen - offset) < maxCount) ? (windowLen - offset) : maxCount);
}

void BlackboxRingBuffer::markSessionFlushed() {
  sessionStartSeq_ = totalPushed_;
}

bool BlackboxRingBuffer::shouldRecordTick(bool armed, bool moving, uint8_t fault,
                                          uint8_t eventCode, bool hasCommAnomaly,
                                          uint32_t tick50Hz) {
  if (armed || moving || fault != 0 || eventCode != 0 || hasCommAnomaly) {
    return true;
  }
  return (tick50Hz % 50U) == 0U;
}

size_t BlackboxRingBuffer::formatCsvHeader(char* out, size_t outSize) {
  if (out == nullptr || outSize == 0) return 0;
  int n = std::snprintf(
      out, outSize,
      "ts_ms,tick,cmd_age_ms,loop_us,"
      "thr,str,stf,turbo,macro,light,udp_cnt,rssi,mtep_cnt,uart_bad,tx_flags,"
      "cmd_vx_mm,cmd_vy_mm,cmd_wz_mrad,ramp_vx_mm,ramp_vy_mm,ramp_wz_mrad,"
      "tgt_fl_mm,tgt_fr_mm,tgt_rl_mm,tgt_rr_mm,"
      "act_fl_mm,act_fr_mm,act_rl_mm,act_rr_mm,"
      "enc_fl,enc_fr,enc_rl,enc_rr,"
      "pwm_fl,pwm_fr,pwm_rl,pwm_rr,"
      "int_fl,int_fr,int_rl,int_rr,"
      "raw_vbat_mv,flt_vbat_mv,pwm_scale_pct,wheel_modes,state_flags,fault,event,stall_pct\n");
  if (n < 0) return 0;
  return ((size_t)n >= outSize) ? (outSize - 1) : (size_t)n;
}

size_t BlackboxRingBuffer::formatCsvRow(const BlackboxRecord& rec, char* out, size_t outSize) {
  if (out == nullptr || outSize == 0) return 0;
  unsigned turbo = (rec.inputFlags & 0x01U);
  unsigned macro = ((rec.inputFlags >> 1) & 0x03U);
  unsigned light = ((rec.inputFlags >> 3) & 0x01U);
  unsigned udpCnt = ((rec.inputFlags >> 4) & 0x0FU);
  int n = std::snprintf(
      out, outSize,
      "%lu,%lu,%u,%u,"
      "%d,%d,%d,%u,%u,%u,%u,%d,%u,%u,%u,"
      "%d,%d,%d,%d,%d,%d,"
      "%d,%d,%d,%d,"
      "%d,%d,%d,%d,"
      "%d,%d,%d,%d,"
      "%d,%d,%d,%d,"
      "%d,%d,%d,%d,"
      "%u,%u,%u,%u,%u,%u,%u,%u\n",
      (unsigned long)rec.tsMs, (unsigned long)rec.tick50Hz,
      (unsigned)rec.cmdAgeMs, (unsigned)rec.loopExecUs,
      (int)rec.rawThr, (int)rec.rawStr, (int)rec.rawStrafe,
      turbo, macro, light, udpCnt, (int)rec.wifiRssi,
      (unsigned)rec.mtepFrameCount, (unsigned)rec.uartBadFrames, (unsigned)rec.txFlags,
      (int)rec.cmdVxMm, (int)rec.cmdVyMm, (int)rec.cmdWzMrad,
      (int)rec.rampVxMm, (int)rec.rampVyMm, (int)rec.rampWzMrad,
      (int)rec.targetWheelMm[0], (int)rec.targetWheelMm[1],
      (int)rec.targetWheelMm[2], (int)rec.targetWheelMm[3],
      (int)rec.actualWheelMm[0], (int)rec.actualWheelMm[1],
      (int)rec.actualWheelMm[2], (int)rec.actualWheelMm[3],
      (int)rec.rawEncDelta[0], (int)rec.rawEncDelta[1],
      (int)rec.rawEncDelta[2], (int)rec.rawEncDelta[3],
      (int)rec.sentPwm[0], (int)rec.sentPwm[1],
      (int)rec.sentPwm[2], (int)rec.sentPwm[3],
      (int)rec.pidIntMilli[0], (int)rec.pidIntMilli[1],
      (int)rec.pidIntMilli[2], (int)rec.pidIntMilli[3],
      (unsigned)rec.rawVbatMv, (unsigned)rec.filteredVbatMv,
      (unsigned)rec.pwmScalePct, (unsigned)rec.wheelModeBits,
      (unsigned)rec.stateFlags, (unsigned)rec.fault,
      (unsigned)rec.eventCode, (unsigned)rec.maxStallPct);
  if (n < 0) return 0;
  return ((size_t)n >= outSize) ? (outSize - 1) : (size_t)n;
}

void BlackboxTextRing::init(char* storage, size_t capacity) {
  buf_ = storage;
  cap_ = (storage != nullptr) ? capacity : 0;
  clear();
}

void BlackboxTextRing::clear() {
  writeIdx_ = 0;
  len_ = 0;
  wrapped_ = false;
}

void BlackboxTextRing::pushChar(char c) {
  if (buf_ == nullptr || cap_ == 0) return;
  buf_[writeIdx_] = c;
  writeIdx_ = (writeIdx_ + 1) % cap_;
  if (len_ < cap_) {
    len_++;
  } else {
    wrapped_ = true;
  }
}

void BlackboxTextRing::appendLine(uint32_t tsMs, const char* tag, const char* msg) {
  if (buf_ == nullptr || cap_ == 0) return;
  char line[224];
  const char* safeTag = (tag != nullptr) ? tag : "LOG";
  const char* safeMsg = (msg != nullptr) ? msg : "";
  int n = std::snprintf(line, sizeof(line), "[%lu][%s] %s\n",
                        (unsigned long)tsMs, safeTag, safeMsg);
  if (n <= 0) return;
  size_t count = ((size_t)n >= sizeof(line)) ? (sizeof(line) - 1) : (size_t)n;
  for (size_t i = 0; i < count; ++i) {
    char c = line[i];
    if (c == '\r') continue;
    pushChar(c);
  }
  if (line[count - 1] != '\n') {
    pushChar('\n');
  }
}

size_t BlackboxTextRing::copyOrdered(char* out, size_t outSize) const {
  if (out == nullptr || outSize == 0) return 0;
  if (buf_ == nullptr || len_ == 0) {
    out[0] = '\0';
    return 0;
  }
  size_t startIdx = (len_ == cap_) ? writeIdx_ : 0;
  size_t skip = 0;
  if (wrapped_) {
    // 丢弃可能被覆写截断的首半行，保证输出从完整时间戳行开始
    while (skip < len_) {
      char c = buf_[(startIdx + skip) % cap_];
      skip++;
      if (c == '\n') break;
    }
    if (skip >= len_) skip = 0;
  }
  size_t avail = len_ - skip;
  size_t toCopy = (avail < (outSize - 1)) ? avail : (outSize - 1);
  for (size_t i = 0; i < toCopy; ++i) {
    out[i] = buf_[(startIdx + skip + i) % cap_];
  }
  out[toCopy] = '\0';
  return toCopy;
}

bool blackboxParseRunFilename(const char* name, uint32_t& outRunId) {
  if (name == nullptr) return false;
  if (std::strncmp(name, "run_", 4) != 0) return false;
  const char* p = name + 4;
  if (*p < '0' || *p > '9') return false;
  uint64_t val = 0;
  while (*p >= '0' && *p <= '9') {
    val = val * 10ULL + (uint64_t)(*p - '0');
    if (val > 0xFFFFFFFFULL) return false;
    ++p;
  }
  if (std::strcmp(p, ".bbl") != 0) return false;
  outRunId = (uint32_t)val;
  return true;
}

size_t blackboxPlanEvictions(const BlackboxFileEntry* sortedAsc,
                             size_t count,
                             uint32_t incomingBytes,
                             uint32_t maxFiles,
                             uint32_t quotaBytes,
                             uint32_t currentFreeBytes,
                             uint32_t minFreeReserveBytes) {
  if (sortedAsc == nullptr || count == 0) return 0;

  uint64_t totalUsed = 0;
  for (size_t i = 0; i < count; ++i) {
    totalUsed += sortedAsc[i].sizeBytes;
  }
  uint64_t freeAfter = currentFreeBytes;
  size_t remainingFiles = count;
  size_t evictCount = 0;

  while (evictCount < count) {
    bool overCount = (maxFiles > 0) && (remainingFiles + 1 > maxFiles);
    bool overQuota = (totalUsed + incomingBytes > quotaBytes);
    bool underFree = (freeAfter < (uint64_t)incomingBytes + minFreeReserveBytes);
    if (!overCount && !overQuota && !underFree) {
      break;
    }
    uint32_t sz = sortedAsc[evictCount].sizeBytes;
    totalUsed = (totalUsed >= sz) ? (totalUsed - sz) : 0;
    freeAfter += sz;
    remainingFiles--;
    evictCount++;
  }
  return evictCount;
}
