#pragma once
#include <cstddef>
#include <cstdint>

#pragma pack(push, 1)
struct BlackboxFileHeader {
  char     magic[4];         // {'B', 'B', 'L', '1'}
  uint16_t version;          // 1
  uint16_t recordSize;       // sizeof(BlackboxRecord) == 84
  uint32_t recordCount;
  uint32_t ctrlPeriodMs;
  uint32_t startTsMs;
  uint32_t endTsMs;
  uint16_t ticksPerRev;
  uint16_t wheelDiameterMm;
  uint32_t flags;            // bit0=benchMode, bit1=derate2A, bit2=openLoopCalib
};

struct BlackboxRecord {
  uint32_t tsMs;
  uint32_t tick50Hz;
  uint16_t cmdAgeMs;
  uint16_t loopExecUs;

  int8_t   rawThr;
  int8_t   rawStr;
  int8_t   rawStrafe;
  uint8_t  inputFlags;       // bit0=turbo, bit1..2=macro, bit3=light, bit4..7=udpRxCount(0..15)
  int8_t   wifiRssi;
  uint8_t  mtepFrameCount;
  uint8_t  uartBadFrames;
  uint8_t  txFlags;          // bit0=sentPwm, bit1=resentUpload, bit2=estopNow, bit3=zeroKeepalive

  int16_t  cmdVxMm;
  int16_t  cmdVyMm;
  int16_t  cmdWzMrad;
  int16_t  rampVxMm;
  int16_t  rampVyMm;
  int16_t  rampWzMrad;

  int16_t  targetWheelMm[4];
  int16_t  actualWheelMm[4];
  int16_t  rawEncDelta[4];
  int16_t  sentPwm[4];
  int16_t  pidIntMilli[4];

  uint16_t rawVbatMv;
  uint16_t filteredVbatMv;
  uint8_t  pwmScalePct;
  uint8_t  wheelModeBits;    // 2 bits per wheel: COAST=0, BRAKE=1, DRIVE=2
  uint8_t  stateFlags;       // bit0=armed, bit1=moving, bit2=softWdt, bit3=hardWdt,
                             // bit4=regenOv, bit5=lowVoltWarn, bit6=benchMode, bit7=openLoopCalib
  uint8_t  fault;
  uint8_t  eventCode;
  uint8_t  maxStallPct;
  uint16_t reserved;
};
#pragma pack(pop)

static_assert(sizeof(BlackboxFileHeader) == 32, "BlackboxFileHeader must be 32 bytes");
static_assert(sizeof(BlackboxRecord) == 84, "BlackboxRecord must be 84 bytes");

class BlackboxRingBuffer {
 public:
  void init(BlackboxRecord* storage, size_t capacity);
  void clear();
  void push(const BlackboxRecord& rec);

  size_t capacity() const { return cap_; }
  size_t count() const { return count_; }
  uint32_t totalPushed() const { return totalPushed_; }

  size_t copyOldest(size_t offset, BlackboxRecord* out, size_t maxCount) const;
  size_t pendingSessionCount() const;
  uint32_t sessionWindowStartSeq(size_t maxRecords) const;
  size_t copyFromSeq(uint32_t startSeq, BlackboxRecord* out, size_t maxCount) const;
  size_t copySessionWindow(size_t maxRecords, size_t offset,
                           BlackboxRecord* out, size_t maxCount) const;
  void markSessionFlushed();
  void markSessionFlushedUpTo(uint32_t endSeq);

  static bool shouldRecordTick(bool armed, bool moving, uint8_t fault,
                               uint8_t eventCode, bool hasCommAnomaly,
                               uint32_t tick50Hz);
  static size_t formatCsvHeader(char* out, size_t outSize);
  static size_t formatCsvRow(const BlackboxRecord& rec, char* out, size_t outSize);

 private:
  BlackboxRecord* storage_         = nullptr;
  size_t          cap_             = 0;
  size_t          writeIdx_        = 0;
  size_t          count_           = 0;
  uint32_t        totalPushed_     = 0;
  uint32_t        sessionStartSeq_ = 0;
};

class BlackboxTextRing {
 public:
  void init(char* storage, size_t capacity);
  void clear();
  void appendLine(uint32_t tsMs, const char* tag, const char* msg);
  size_t copyOrdered(char* out, size_t outSize) const;
  size_t usedBytes() const { return len_; }
  size_t capacity() const { return cap_; }

 private:
  void pushChar(char c);

  char*  buf_      = nullptr;
  size_t cap_      = 0;
  size_t writeIdx_ = 0;
  size_t len_      = 0;
  bool   wrapped_  = false;
};

struct BlackboxFileEntry {
  uint32_t runId     = 0;
  uint32_t sizeBytes = 0;
};

// 严格匹配 run_<digits>.bbl，拒绝路径穿越
bool blackboxParseRunFilename(const char* name, uint32_t& outRunId);

// 计算为写入 incomingBytes 新文件，需从最旧文件开始删除的个数（FIFO）
size_t blackboxPlanEvictions(const BlackboxFileEntry* sortedAsc,
                             size_t count,
                             uint32_t incomingBytes,
                             uint32_t maxFiles,
                             uint32_t quotaBytes,
                             uint32_t currentFreeBytes,
                             uint32_t minFreeReserveBytes);

// IEEE 802.3 CRC32 流式计算（初始值传 0xFFFFFFFFU，结束时调用 Final 取反）
uint32_t blackboxCrc32Update(uint32_t crc, const uint8_t* data, size_t len);
inline uint32_t blackboxCrc32Final(uint32_t crc) { return crc ^ 0xFFFFFFFFU; }

// 标准 Base64 编码（无换行，写末尾 '\0'）；返回编码后字符数，缓冲不足返回 0
size_t blackboxBase64Encode(const uint8_t* in, size_t inLen, char* out, size_t outSize);

// 原生 USB 串口黑匣子导出命令解析
enum class BlackboxSerialCmdType : uint8_t {
  kNone = 0,
  kPing,
  kStatus,
  kLive,
  kGet,
  kRead,
  kEvents,
  kFlush,
  kClear,
  kDelete,
  kPurge,
  kInvalid,
};

struct BlackboxSerialCmd {
  BlackboxSerialCmdType type = BlackboxSerialCmdType::kNone;
  uint32_t runId = 0;
  uint32_t offset = 0;
  uint32_t length = 0;
};

BlackboxSerialCmd blackboxParseSerialCmd(const char* line);
