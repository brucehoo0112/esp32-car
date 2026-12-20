#pragma once
#include <cstddef>
#include <cstdint>
#include "chassis_control.h"

static constexpr int32_t YAHBOOM_PWM_MAX = 3600;
static constexpr int32_t YAHBOOM_ZERO_RAW_THRESHOLD = 56;     // ~1.56% 静区归零阈值 (与原 10-bit pwm < 16 对齐)
static constexpr float YAHBOOM_DEADZONE_KNEE_DUTY   = 0.045f; // 窄软斜坡拐点占空比: dZero..dKnee 线性过渡 dzFloor->dz
static constexpr float YAHBOOM_DEADZONE_FLOOR_RATIO = 0.72f;  // 软斜坡起转基底比例 (0.72*dz 避开低端无效静摩擦区)

// 格式化四路 PWM 控制帧: "$pwm:M1,M2,M3,M4#" (benchMode=true 时物理锁死输出为 0)
int yahboomFormatPwmCommand(const WheelCommand wheel[4],
                            const int8_t dirSign[4],
                            float pwmSafeLimit,
                            bool benchMode,
                            char* outBuf,
                            size_t outSize,
                            int32_t deadzonePwm = 0);

// 同上，同时通过 outPwm[4] 导出实际下发的整数 PWM (-3600..+3600) 供黑匣子记录
int yahboomFormatPwmCommandEx(const WheelCommand wheel[4],
                              const int8_t dirSign[4],
                              float pwmSafeLimit,
                              bool benchMode,
                              char* outBuf,
                              size_t outSize,
                              int32_t deadzonePwm,
                              int32_t outPwm[4]);

// 逐轮独立死区补偿版 PWM 控制帧格式化 (deadzonePwm[4] 顺序: FL, FR, RL, RR)
int yahboomFormatPwmCommandPerWheel(const WheelCommand wheel[4],
                                    const int8_t dirSign[4],
                                    float pwmSafeLimit,
                                    bool benchMode,
                                    char* outBuf,
                                    size_t outSize,
                                    const int32_t deadzonePwm[4],
                                    int32_t outPwm[4]);

// 格式化停止指令: "$pwm:0,0,0,0#"
int yahboomFormatStopCommand(char* outBuf, size_t outSize);

// 格式化开启累计编码器总脉冲回传指令: "$upload:1,0,0#" (回传 "$MALL:m1,m2,m3,m4#")
int yahboomFormatUploadMallCommand(char* outBuf, size_t outSize);

// 格式化开启 10ms 实时编码器脉冲增量回传指令: "$upload:0,1,0#"
int yahboomFormatUploadMtepCommand(char* outBuf, size_t outSize);

// 流式解析 Yahboom 驱动板串口回传的 "$MALL:..." / "$MTEP:..." 帧（抗粘包、半包、噪声前缀）
class YahboomMtepParser {
 public:
  enum class ParseResult : uint8_t {
    kNone = 0,
    kMtep = 1,
    kOtherFrame = 2,
    kMalformed = 3,
    kMall = 4
  };

  void reset();
  // 每喂入一个字节，若完整解析出一帧 "$MTEP:m1,m2,m3,m4#" 则返回 true 并写入 outDelta[4]
  bool feedByte(uint8_t byte, int32_t outDelta[4]);
  // 扩展接口：区分 MTEP、驱动板其它文本帧（可选拷贝原文）与畸形帧
  ParseResult feedByteEx(uint8_t byte, int32_t outDelta[4],
                         char* outRawFrame = nullptr, size_t outRawSize = 0);

 private:
  static constexpr size_t kBufSize = 96;
  char   buf_[kBufSize] = {};
  size_t len_           = 0;
  bool   inFrame_       = false;
};
