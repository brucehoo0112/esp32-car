#include "../esp32_car/blackbox_core.h"
#include "../esp32_car/yahboom_protocol.h"
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

int g_passed = 0;
int g_failed = 0;

#define EXPECT_TRUE(cond)                                                  \
  do {                                                                     \
    if (!(cond)) {                                                         \
      std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
      g_failed++;                                                          \
      return;                                                              \
    }                                                                      \
  } while (0)

#define EXPECT_EQ(a, b) EXPECT_TRUE((a) == (b))

BlackboxRecord makeRec(uint32_t ts, uint32_t tick) {
  BlackboxRecord r = {};
  r.tsMs = ts;
  r.tick50Hz = tick;
  return r;
}

void test_ring_wrap_and_session_window() {
  std::vector<BlackboxRecord> buf(5);
  BlackboxRingBuffer ring;
  ring.init(buf.data(), buf.size());

  for (uint32_t i = 1; i <= 7; ++i) {
    ring.push(makeRec(1000 + i * 20, i));
  }
  EXPECT_EQ(ring.count(), 5U);
  EXPECT_EQ(ring.totalPushed(), 7U);
  EXPECT_EQ(ring.pendingSessionCount(), 5U);

  BlackboxRecord out[5];
  size_t n = ring.copyOldest(0, out, 5);
  EXPECT_EQ(n, 5U);
  EXPECT_EQ(out[0].tick50Hz, 3U);
  EXPECT_EQ(out[4].tick50Hz, 7U);

  // 仅抓取最新 3 帧窗口
  BlackboxRecord win[3];
  EXPECT_EQ(ring.copySessionWindow(3, 0, win, 3), 3U);
  EXPECT_EQ(win[0].tick50Hz, 5U);
  EXPECT_EQ(win[2].tick50Hz, 7U);

  ring.markSessionFlushed();
  EXPECT_EQ(ring.pendingSessionCount(), 0U);
  ring.push(makeRec(2000, 8));
  EXPECT_EQ(ring.pendingSessionCount(), 1U);
  g_passed++;
}

void test_should_record_tick_gate() {
  // 待机未使能且无故障无异常：仅每 50 周期 (1Hz) 录一次
  EXPECT_TRUE(BlackboxRingBuffer::shouldRecordTick(false, false, 0, 0, false, 0));
  EXPECT_TRUE(!BlackboxRingBuffer::shouldRecordTick(false, false, 0, 0, false, 1));
  EXPECT_TRUE(!BlackboxRingBuffer::shouldRecordTick(false, false, 0, 0, false, 49));
  EXPECT_TRUE(BlackboxRingBuffer::shouldRecordTick(false, false, 0, 0, false, 50));

  // 使能、运动、故障、事件或通信异常：50Hz 全量录制
  EXPECT_TRUE(BlackboxRingBuffer::shouldRecordTick(true, false, 0, 0, false, 17));
  EXPECT_TRUE(BlackboxRingBuffer::shouldRecordTick(false, true, 0, 0, false, 17));
  EXPECT_TRUE(BlackboxRingBuffer::shouldRecordTick(false, false, 5, 0, false, 17));
  EXPECT_TRUE(BlackboxRingBuffer::shouldRecordTick(false, false, 0, 1, false, 17));
  EXPECT_TRUE(BlackboxRingBuffer::shouldRecordTick(false, false, 0, 0, true, 17));
  g_passed++;
}

void test_csv_format_consistency() {
  char hdr[512];
  char row[512];
  BlackboxRingBuffer::formatCsvHeader(hdr, sizeof(hdr));
  BlackboxRecord r = makeRec(1234, 56);
  r.rawThr = -40;
  r.sentPwm[0] = 1500;
  BlackboxRingBuffer::formatCsvRow(r, row, sizeof(row));

  auto countCommas = [](const char* s) {
    int c = 0;
    for (size_t i = 0; s[i]; ++i) {
      if (s[i] == ',') c++;
    }
    return c;
  };
  EXPECT_EQ(countCommas(hdr), countCommas(row));
  EXPECT_TRUE(std::strstr(row, "1234,56,") == row);
  g_passed++;
}

void test_text_ring_wrap() {
  std::vector<char> storage(48);
  BlackboxTextRing tr;
  tr.init(storage.data(), storage.size());
  tr.appendLine(100, "A", "first_line");
  tr.appendLine(200, "B", "second_line");
  tr.appendLine(300, "C", "third_line");

  char out[64];
  tr.copyOrdered(out, sizeof(out));
  EXPECT_TRUE(std::strstr(out, "[300][C] third_line") != nullptr);
  // 若发生环绕，首字符应从完整时间戳 '[' 开始
  if (std::strlen(out) > 0) {
    EXPECT_EQ(out[0], '[');
  }
  g_passed++;
}

void test_filename_validation_and_eviction() {
  uint32_t id = 0;
  EXPECT_TRUE(blackboxParseRunFilename("run_0001.bbl", id));
  EXPECT_EQ(id, 1U);
  EXPECT_TRUE(blackboxParseRunFilename("run_42.bbl", id));
  EXPECT_EQ(id, 42U);

  EXPECT_TRUE(!blackboxParseRunFilename("../run_0001.bbl", id));
  EXPECT_TRUE(!blackboxParseRunFilename("run_abc.bbl", id));
  EXPECT_TRUE(!blackboxParseRunFilename("run_0001.csv", id));
  EXPECT_TRUE(!blackboxParseRunFilename("run_.bbl", id));

  BlackboxFileEntry files[] = {
      {1, 1024 * 1024},
      {2, 1024 * 1024},
      {3, 1024 * 1024},
      {4, 1024 * 1024},
  };
  // 总计 4MB，已达 4MB 配额；新来 512KB，应淘汰前 1 个最旧文件 (1MB)
  size_t ev1 = blackboxPlanEvictions(files, 4, 512 * 1024, 12,
                                     4 * 1024 * 1024, 2 * 1024 * 1024, 512 * 1024);
  EXPECT_EQ(ev1, 1U);

  // 文件数上限为 4，新来 10KB 且配额够，但数量超限，仍须淘汰 1 个
  size_t ev2 = blackboxPlanEvictions(files, 4, 10 * 1024, 4,
                                     8 * 1024 * 1024, 4 * 1024 * 1024, 512 * 1024);
  EXPECT_EQ(ev2, 1U);
  g_passed++;
}

void test_yahboom_parser_ex() {
  YahboomMtepParser p;
  p.reset();
  int32_t d[4] = {};
  char raw[64] = {};

  const char* other = "$OK#";
  YahboomMtepParser::ParseResult last = YahboomMtepParser::ParseResult::kNone;
  for (size_t i = 0; other[i]; ++i) {
    last = p.feedByteEx((uint8_t)other[i], d, raw, sizeof(raw));
  }
  EXPECT_EQ(last, YahboomMtepParser::ParseResult::kOtherFrame);
  EXPECT_TRUE(std::strcmp(raw, "$OK#") == 0);

  const char* mtep = "$MTEP:10,-20,30,-40#";
  for (size_t i = 0; mtep[i]; ++i) {
    last = p.feedByteEx((uint8_t)mtep[i], d, raw, sizeof(raw));
  }
  EXPECT_EQ(last, YahboomMtepParser::ParseResult::kMtep);
  EXPECT_EQ(d[0], 10);
  EXPECT_EQ(d[3], -40);
  g_passed++;
}

void test_crc32_and_base64() {
  const char* msg = "123456789";
  uint32_t crc = blackboxCrc32Final(
      blackboxCrc32Update(0xFFFFFFFFU, reinterpret_cast<const uint8_t*>(msg), 9));
  EXPECT_EQ(crc, 0xCBF43926U);

  // 分块流式结果应一致
  uint32_t scrc = 0xFFFFFFFFU;
  scrc = blackboxCrc32Update(scrc, reinterpret_cast<const uint8_t*>(msg), 4);
  scrc = blackboxCrc32Update(scrc, reinterpret_cast<const uint8_t*>(msg + 4), 5);
  EXPECT_EQ(blackboxCrc32Final(scrc), 0xCBF43926U);

  char b64[32];
  size_t n1 = blackboxBase64Encode(reinterpret_cast<const uint8_t*>("f"), 1, b64, sizeof(b64));
  EXPECT_EQ(n1, 4U);
  EXPECT_TRUE(std::strcmp(b64, "Zg==") == 0);
  size_t n2 = blackboxBase64Encode(reinterpret_cast<const uint8_t*>("foobar"), 6, b64, sizeof(b64));
  EXPECT_EQ(n2, 8U);
  EXPECT_TRUE(std::strcmp(b64, "Zm9vYmFy") == 0);
  g_passed++;
}

void test_serial_cmd_parser() {
  EXPECT_EQ(blackboxParseSerialCmd("").type, BlackboxSerialCmdType::kNone);
  EXPECT_EQ(blackboxParseSerialCmd("hello world").type, BlackboxSerialCmdType::kNone);
  EXPECT_EQ(blackboxParseSerialCmd("BBX PING").type, BlackboxSerialCmdType::kPing);
  EXPECT_EQ(blackboxParseSerialCmd("  BBX STATUS\r\n").type, BlackboxSerialCmdType::kStatus);
  EXPECT_EQ(blackboxParseSerialCmd("BBX LIVE").type, BlackboxSerialCmdType::kLive);
  EXPECT_EQ(blackboxParseSerialCmd("BBX EVENTS").type, BlackboxSerialCmdType::kEvents);
  EXPECT_EQ(blackboxParseSerialCmd("BBX FLUSH").type, BlackboxSerialCmdType::kFlush);
  EXPECT_EQ(blackboxParseSerialCmd("BBX CLEAR").type, BlackboxSerialCmdType::kClear);

  auto cGet = blackboxParseSerialCmd("BBX GET run_0012.bbl");
  EXPECT_EQ(cGet.type, BlackboxSerialCmdType::kGet);
  EXPECT_EQ(cGet.runId, 12U);

  auto cDel = blackboxParseSerialCmd("BBX DELETE run_0003.bbl");
  EXPECT_EQ(cDel.type, BlackboxSerialCmdType::kDelete);
  EXPECT_EQ(cDel.runId, 3U);
  EXPECT_EQ(blackboxParseSerialCmd("BBX PURGE").type, BlackboxSerialCmdType::kPurge);

  auto cRead = blackboxParseSerialCmd("BBX READ run_0001.bbl 4096 4096");
  EXPECT_EQ(cRead.type, BlackboxSerialCmdType::kRead);
  EXPECT_EQ(cRead.runId, 1U);
  EXPECT_EQ(cRead.offset, 4096U);
  EXPECT_EQ(cRead.length, 4096U);
  EXPECT_EQ(blackboxParseSerialCmd("BBX READ run_0001.bbl 0 0").type, BlackboxSerialCmdType::kInvalid);
  EXPECT_EQ(blackboxParseSerialCmd("BBX READ run_0001.bbl 0 20000").type, BlackboxSerialCmdType::kInvalid);
  EXPECT_EQ(blackboxParseSerialCmd("BBX READ ../x.bbl 0 4096").type, BlackboxSerialCmdType::kInvalid);

  EXPECT_EQ(blackboxParseSerialCmd("BBX GET ../run_0001.bbl").type, BlackboxSerialCmdType::kInvalid);
  EXPECT_EQ(blackboxParseSerialCmd("BBX UNKNOWN").type, BlackboxSerialCmdType::kInvalid);
  EXPECT_EQ(blackboxParseSerialCmd("BBX").type, BlackboxSerialCmdType::kInvalid);
  g_passed++;
}

void test_copy_from_seq_no_slide_and_mall_parse() {
  std::vector<BlackboxRecord> buf(10);
  BlackboxRingBuffer ring;
  ring.init(buf.data(), buf.size());
  for (uint32_t i = 1; i <= 5; ++i) {
    ring.push(makeRec(1000 + i * 20, i));
  }
  uint32_t startSeq = ring.sessionWindowStartSeq(5);
  EXPECT_EQ(startSeq, 0U);

  BlackboxRecord out[5];
  EXPECT_EQ(ring.copyFromSeq(startSeq, out, 2), 2U);
  EXPECT_EQ(out[0].tick50Hz, 1U);
  EXPECT_EQ(out[1].tick50Hz, 2U);

  // 模拟落盘分块期间 Core 1 继续写入新帧，copyFromSeq 按绝对序号读不发生滑窗
  ring.push(makeRec(1120, 6));
  ring.push(makeRec(1140, 7));
  EXPECT_EQ(ring.copyFromSeq(startSeq + 2, out, 3), 3U);
  EXPECT_EQ(out[0].tick50Hz, 3U);
  EXPECT_EQ(out[2].tick50Hz, 5U);

  ring.markSessionFlushedUpTo(startSeq + 5);
  EXPECT_EQ(ring.pendingSessionCount(), 2U);

  // 验证 $MALL 帧解析
  YahboomMtepParser p;
  int32_t d[4] = {};
  const char* mall = "$MALL:1234,-5678,0,99#";
  YahboomMtepParser::ParseResult last = YahboomMtepParser::ParseResult::kNone;
  for (size_t i = 0; mall[i]; ++i) {
    last = p.feedByteEx((uint8_t)mall[i], d);
  }
  EXPECT_EQ(last, YahboomMtepParser::ParseResult::kMall);
  EXPECT_EQ(d[0], 1234);
  EXPECT_EQ(d[1], -5678);
  EXPECT_EQ(d[2], 0);
  EXPECT_EQ(d[3], 99);
  g_passed++;
}

}  // namespace

int main() {
  test_ring_wrap_and_session_window();
  test_should_record_tick_gate();
  test_csv_format_consistency();
  test_text_ring_wrap();
  test_filename_validation_and_eviction();
  test_yahboom_parser_ex();
  test_crc32_and_base64();
  test_serial_cmd_parser();
  test_copy_from_seq_no_slide_and_mall_parse();
  std::printf("BlackboxCore host tests: %d passed, %d failed\n", g_passed, g_failed);
  return g_failed == 0 ? 0 : 1;
}
