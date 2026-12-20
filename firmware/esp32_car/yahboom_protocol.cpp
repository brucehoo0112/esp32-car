#include "yahboom_protocol.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

inline float clampFloat(float v, float lo, float hi) {
  return (v < lo) ? lo : ((v > hi) ? hi : v);
}

inline int32_t clampI32(int32_t v, int32_t lo, int32_t hi) {
  return (v < lo) ? lo : ((v > hi) ? hi : v);
}

bool parseFourInts(const char* s, int32_t out[4]) {
  const char* p = s;
  for (int i = 0; i < 4; ++i) {
    while (*p == ' ' || *p == '\t') ++p;
    char* end = nullptr;
    long val = std::strtol(p, &end, 10);
    if (end == p) return false;
    out[i] = (int32_t)val;
    p = end;
    while (*p == ' ' || *p == '\t') ++p;
    if (i < 3) {
      if (*p != ',') return false;
      ++p;
    }
  }
  return (*p == '\0' || *p == '\r' || *p == '\n');
}

}  // namespace

int yahboomFormatPwmCommand(const WheelCommand wheel[4],
                            const int8_t dirSign[4],
                            float pwmSafeLimit,
                            bool benchMode,
                            char* outBuf,
                            size_t outSize,
                            int32_t deadzonePwm) {
  int32_t dummyPwm[4] = {0, 0, 0, 0};
  return yahboomFormatPwmCommandEx(wheel, dirSign, pwmSafeLimit, benchMode,
                                   outBuf, outSize, deadzonePwm, dummyPwm);
}

int yahboomFormatPwmCommandEx(const WheelCommand wheel[4],
                              const int8_t dirSign[4],
                              float pwmSafeLimit,
                              bool benchMode,
                              char* outBuf,
                              size_t outSize,
                              int32_t deadzonePwm,
                              int32_t outPwm[4]) {
  const int32_t dzArr[4] = {deadzonePwm, deadzonePwm, deadzonePwm, deadzonePwm};
  return yahboomFormatPwmCommandPerWheel(wheel, dirSign, pwmSafeLimit, benchMode,
                                         outBuf, outSize, dzArr, outPwm);
}

int yahboomFormatPwmCommandPerWheel(const WheelCommand wheel[4],
                                    const int8_t dirSign[4],
                                    float pwmSafeLimit,
                                    bool benchMode,
                                    char* outBuf,
                                    size_t outSize,
                                    const int32_t deadzonePwm[4],
                                    int32_t outPwm[4]) {
  int32_t pwm[4] = {0, 0, 0, 0};

  if (!benchMode) {
    float limit = clampFloat(pwmSafeLimit, 0.0f, 1.0f);
    int32_t maxPwm = clampI32((int32_t)std::lround(limit * (float)YAHBOOM_PWM_MAX), 0, YAHBOOM_PWM_MAX);
    for (int i = 0; i < 4; ++i) {
      int32_t dz = (deadzonePwm != nullptr) ? clampI32(deadzonePwm[i], 0, maxPwm) : 0;
      if (wheel[i].mode == WHEEL_MODE_DRIVE_SLOW_DECAY && maxPwm > 0) {
        float d = clampFloat(wheel[i].dutyNorm, -limit, limit) * (float)dirSign[i];
        int32_t rawScaled = (int32_t)std::lround(d * (float)YAHBOOM_PWM_MAX);
        // 与原 10-bit pwm < 16 (~1.56%) 静区阈值对齐
        if (std::abs(rawScaled) < YAHBOOM_ZERO_RAW_THRESHOLD) {
          pwm[i] = 0;
        } else if (dz > 0) {
          const float absD  = std::fabs(d);
          const float dZero = (float)YAHBOOM_ZERO_RAW_THRESHOLD / (float)YAHBOOM_PWM_MAX;
          const float dKnee = (YAHBOOM_DEADZONE_KNEE_DUTY < limit * 0.5f)
                                  ? YAHBOOM_DEADZONE_KNEE_DUTY
                                  : (limit * 0.5f);
          const int32_t dzFloor =
              clampI32((int32_t)std::lround((float)dz * YAHBOOM_DEADZONE_FLOOR_RATIO), 0, dz);
          int32_t mag = 0;
          if (dKnee > dZero && limit > dKnee) {
            if (absD < dKnee) {
              float t = clampFloat((absD - dZero) / (dKnee - dZero), 0.0f, 1.0f);
              mag = clampI32(dzFloor + (int32_t)std::lround(t * (float)(dz - dzFloor)), dzFloor, dz);
            } else {
              float frac = clampFloat((absD - dKnee) / (limit - dKnee), 0.0f, 1.0f);
              mag = clampI32(dz + (int32_t)std::lround(frac * (float)(maxPwm - dz)), dz, maxPwm);
            }
          } else {
            float frac = (limit > 0.0f) ? clampFloat(absD / limit, 0.0f, 1.0f) : 0.0f;
            mag = clampI32((int32_t)std::lround(frac * (float)maxPwm), 0, maxPwm);
          }
          pwm[i] = (d >= 0.0f) ? mag : -mag;
        } else {
          pwm[i] = clampI32(rawScaled, -maxPwm, maxPwm);
        }
      } else {
        // WHEEL_MODE_COAST 与 WHEEL_MODE_BRAKE_SLOW_DECAY 均下发 0 停止
        pwm[i] = 0;
      }
    }
  }

  if (outPwm != nullptr) {
    for (int i = 0; i < 4; ++i) outPwm[i] = pwm[i];
  }
  if (outBuf == nullptr || outSize == 0) return 0;

  return std::snprintf(outBuf, outSize, "$pwm:%ld,%ld,%ld,%ld#",
                       (long)pwm[0], (long)pwm[1], (long)pwm[2], (long)pwm[3]);
}

int yahboomFormatStopCommand(char* outBuf, size_t outSize) {
  if (outBuf == nullptr || outSize == 0) return 0;
  return std::snprintf(outBuf, outSize, "$pwm:0,0,0,0#");
}

int yahboomFormatUploadMallCommand(char* outBuf, size_t outSize) {
  if (outBuf == nullptr || outSize == 0) return 0;
  return std::snprintf(outBuf, outSize, "$upload:1,0,0#");
}

int yahboomFormatUploadMtepCommand(char* outBuf, size_t outSize) {
  if (outBuf == nullptr || outSize == 0) return 0;
  return std::snprintf(outBuf, outSize, "$upload:0,1,0#");
}

void YahboomMtepParser::reset() {
  len_ = 0;
  inFrame_ = false;
}

bool YahboomMtepParser::feedByte(uint8_t byte, int32_t outDelta[4]) {
  return feedByteEx(byte, outDelta) == ParseResult::kMtep;
}

YahboomMtepParser::ParseResult YahboomMtepParser::feedByteEx(
    uint8_t byte, int32_t outDelta[4], char* outRawFrame, size_t outRawSize) {
  char c = (char)byte;
  if (c == '$') {
    bool wasInFrame = inFrame_;
    inFrame_ = true;
    len_ = 0;
    return wasInFrame ? ParseResult::kMalformed : ParseResult::kNone;
  }
  if (!inFrame_) {
    return ParseResult::kNone;
  }
  if (c == '#') {
    buf_[len_] = '\0';
    inFrame_ = false;
    size_t frameLen = len_;
    len_ = 0;
    if (std::strncmp(buf_, "MTEP:", 5) == 0) {
      return parseFourInts(buf_ + 5, outDelta) ? ParseResult::kMtep : ParseResult::kMalformed;
    }
    if (std::strncmp(buf_, "MALL:", 5) == 0) {
      return parseFourInts(buf_ + 5, outDelta) ? ParseResult::kMall : ParseResult::kMalformed;
    }
    if (outRawFrame != nullptr && outRawSize > 0) {
      std::snprintf(outRawFrame, outRawSize, "$%.*s#", (int)frameLen, buf_);
    }
    return ParseResult::kOtherFrame;
  }
  if (len_ + 1 < kBufSize) {
    buf_[len_++] = c;
  } else {
    inFrame_ = false;
    len_ = 0;
    return ParseResult::kMalformed;
  }
  return ParseResult::kNone;
}
