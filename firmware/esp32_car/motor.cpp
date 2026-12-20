#include "motor.h"
#include "blackbox_service.h"
#include "config.h"
#include "peripherals.h"
#include "yahboom_protocol.h"
#include <cmath>
#include <esp_task_wdt.h>

static constexpr int8_t  MOTOR_DIR_SIGN[4]     = {M1_DIR_SIGN, M2_DIR_SIGN, M3_DIR_SIGN, M4_DIR_SIGN};
static constexpr int8_t  ENC_DIR_SIGN[4]       = {ENC1_DIR_SIGN, ENC2_DIR_SIGN, ENC3_DIR_SIGN, ENC4_DIR_SIGN};
static constexpr int32_t WHEEL_DEADZONE_PWM[4] = {YAHBOOM_DEADZONE_PWM_FL, YAHBOOM_DEADZONE_PWM_FR,
                                                  YAHBOOM_DEADZONE_PWM_RL, YAHBOOM_DEADZONE_PWM_RR};

struct SharedControl {
  float    targetVx        = 0.0f;
  float    targetVy        = 0.0f;
  float    targetWz        = 0.0f;
  uint32_t neutralFrameSeq = 0;
  uint32_t lastCmdMs       = 0;
  bool     hasEverGotCmd   = false;
  bool     estopReq        = false;
  bool     manualResetReq  = false;
  int8_t   rawThr          = 0;
  int8_t   rawStr          = 0;
  int8_t   rawStrafe       = 0;
  bool     turboMode       = false;
  uint8_t  macro           = 0;
  bool     lightOn         = false;
  int8_t   wifiRssi        = 0;
  uint8_t  udpRxCount      = 0;
  MotorTelemetry telem     = {};
};

static ChassisConfig makeChassisConfigFromMacros() {
  ChassisConfig c;
  c.benchMode              = (BENCH_USB_NO_BATTERY_MODE != 0);
  c.openLoopCalibMode      = (OPEN_LOOP_CALIB_MODE != 0);
  c.controlDeadzone        = CONTROL_DEADZONE;
  c.armNeutralFrames       = ARM_NEUTRAL_FRAMES;
  c.cmdSoftTimeoutMs       = CMD_SOFT_TIMEOUT_MS;
  c.cmdHardTimeoutMs       = CMD_HARD_TIMEOUT_MS;
  c.ctrlDtS                = CTRL_PERIOD_MS / 1000.0f;
  c.wheelDiameterM         = WHEEL_DIAMETER_M;
  c.wheelbaseM             = WHEELBASE_M;
  c.trackWidthM            = TRACK_WIDTH_M;
  c.ticksPerRev            = (float)(ENC_BASE_PPR * MOTOR_GEAR_RATIO * ENC_QUAD_MULT);
  c.pwmSafeLimit           = PWM_SAFE_LIMIT;
  c.maxVxMps               = MAX_VX_MPS;
  c.maxVyMps               = MAX_VY_MPS;
  c.maxWzRadps             = MAX_WZ_RADPS;
  c.maxWheelMps            = MAX_WHEEL_MPS;
  c.ecoSpeedScale          = ECO_SPEED_SCALE;
  c.orbitTangentMps        = ORBIT_TANGENT_MPS;
  c.orbitRadiusM           = ORBIT_RADIUS_M;
  c.accelVxLimit           = ACCEL_VX_LIMIT;
  c.decelVxLimit           = DECEL_VX_LIMIT;
  c.accelVyLimit           = ACCEL_VY_LIMIT;
  c.decelVyLimit           = DECEL_VY_LIMIT;
  c.accelWzLimit           = ACCEL_WZ_LIMIT;
  c.decelWzLimit           = DECEL_WZ_LIMIT;
  c.reversalHoldCycles     = REVERSAL_HOLD_CYCLES;
  c.reversalSafeMps        = REVERSAL_SAFE_MPS;
  c.pidKff                 = PID_KFF;
  c.pidKp                  = PID_KP;
  c.pidKi                  = PID_KI;
  c.pidIntLimit            = PID_INT_LIMIT;
  c.stallWindowCycles      = STALL_WINDOW_CYCLES;
  c.stallMinTargetMps      = STALL_MIN_TARGET_MPS;
  c.stallSpeedRatio        = STALL_SPEED_RATIO;
  c.stallHighPwmRatio      = STALL_HIGH_PWM_RATIO;
  c.stallHighConfirmCycles = STALL_HIGH_CONFIRM_CYCLES;
  c.stallLowPwmRatio       = STALL_LOW_PWM_RATIO;
  c.stallLowConfirmCycles  = STALL_LOW_CONFIRM_CYCLES;
  c.polarityFaultPwmRatio  = POLARITY_FAULT_PWM_RATIO;
  c.polarityFaultMinMps    = POLARITY_FAULT_MIN_MPS;
  c.polarityConfirmCycles  = POLARITY_CONFIRM_CYCLES;
  c.vbatSensorMinV         = VBAT_SENSOR_MIN_V;
  c.vbatSensorMaxV         = VBAT_SENSOR_MAX_V;
  c.vbatSensorFaultCycles  = VBAT_SENSOR_FAULT_CYCLES;
  c.vbatRegenOvervoltV     = VBAT_REGEN_OVERVOLT_V;
  c.vbatRegenRecoverV      = VBAT_REGEN_RECOVER_V;
  c.vbatNominalV           = VBAT_NOMINAL_V;
  c.vbatWarnV              = VBAT_WARN_V;
  c.vbatCutoffV            = VBAT_CUTOFF_V;
  c.vbatRecoverV           = VBAT_RECOVER_V;
  c.vbatCutoffCycles       = VBAT_CUTOFF_CYCLES;
  return c;
}

static HardwareSerial    g_drvSerial(1);
static YahboomMtepParser g_mtepParser;
static ChassisControl    g_chassis(makeChassisConfigFromMacros());
static SharedControl     g_ctrl;
static portMUX_TYPE      g_ctrlMux = portMUX_INITIALIZER_UNLOCKED;
static TaskHandle_t      g_ctrlTaskHandle = nullptr;
static bool              s_lastPwmWasZero = false;
static uint8_t           s_zeroKeepaliveCnt = 0;
static bool              s_hasMallBaseline = false;
static int32_t           s_prevMall[4] = {0, 0, 0, 0};

// ======================== Yahboom 四路驱动板 UART1 硬件 Adapter ========================
static void sendDriverRaw(const char* cmd) {
  if (cmd == nullptr) return;
  g_drvSerial.write((const uint8_t*)cmd, strlen(cmd));
}

static void sendDriverStopBurst() {
  char stopBuf[24];
  yahboomFormatStopCommand(stopBuf, sizeof(stopBuf));
  for (int i = 0; i < 3; ++i) {
    sendDriverRaw(stopBuf);
    delay(4);
  }
}

static void initDriverUart() {
  s_lastPwmWasZero = false;
  s_zeroKeepaliveCnt = 0;
  s_hasMallBaseline = false;
  for (int i = 0; i < 4; ++i) s_prevMall[i] = 0;
  g_drvSerial.setRxBufferSize(512);
  g_drvSerial.begin(DRV_UART_BAUD, SERIAL_8N1, PIN_DRV_UART_RX, PIN_DRV_UART_TX);
  g_mtepParser.reset();

  // 启动/看门狗复位后第一毫秒立刻连发 3 帧急停，防止驱动板保持上一次 PWM
  sendDriverStopBurst();

  // 下发基础电机参数，优先开启累计总脉冲上报 ($upload:1,0,0# -> $MALL)
  char cfgBuf[32];
  sendDriverRaw("$mtype:1#");
  delay(20);
  snprintf(cfgBuf, sizeof(cfgBuf), "$mphase:%d#", MOTOR_GEAR_RATIO);
  sendDriverRaw(cfgBuf);
  delay(20);
  snprintf(cfgBuf, sizeof(cfgBuf), "$mline:%d#", ENC_BASE_PPR);
  sendDriverRaw(cfgBuf);
  delay(20);
  snprintf(cfgBuf, sizeof(cfgBuf), "$wdiameter:%.3f#", WHEEL_DIAMETER_M * 1000.0f);
  sendDriverRaw(cfgBuf);
  delay(20);
  // 驱动板侧保持 $deadzone:0#，死区补偿由 ESP32 侧受控逐轮映射完成，防止双重叠加越过安全上限
  sendDriverRaw("$deadzone:0#");
  delay(20);

  char upBuf[24];
  yahboomFormatUploadMallCommand(upBuf, sizeof(upBuf));
  sendDriverRaw(upBuf);
  delay(20);
  sendDriverStopBurst();
}

// 批量非阻塞排空 UART1 接收缓冲：优先使用 $MALL 累计总脉冲差分，若仅回 $MTEP 则按 20ms=2x10ms 均值归一化
static bool drainDriverEncoders(int32_t outDelta[4],
                                int32_t outRawDelta[4],
                                uint8_t& outMtepCount,
                                uint8_t& outBadCount,
                                uint32_t nowMs) {
  for (int i = 0; i < 4; ++i) {
    outDelta[i] = 0;
    outRawDelta[i] = 0;
  }
  outMtepCount = 0;
  outBadCount = 0;

  uint8_t mallCount = 0;
  uint8_t mtepCount = 0;
  int32_t latestMall[4] = {0, 0, 0, 0};
  int32_t mtepSumRaw[4] = {0, 0, 0, 0};
  int32_t frameData[4] = {0, 0, 0, 0};
  char rawFrame[96];

  uint8_t rxBuf[256];
  while (true) {
    int avail = g_drvSerial.available();
    if (avail <= 0) break;
    size_t want = (avail > (int)sizeof(rxBuf)) ? sizeof(rxBuf) : (size_t)avail;
    size_t got = g_drvSerial.read(rxBuf, want);
    if (got == 0) break;
    for (size_t k = 0; k < got; ++k) {
      auto res = g_mtepParser.feedByteEx(rxBuf[k], frameData, rawFrame, sizeof(rawFrame));
      if (res == YahboomMtepParser::ParseResult::kMall) {
        if (mallCount < 255) mallCount++;
        for (int i = 0; i < 4; ++i) latestMall[i] = frameData[i];
      } else if (res == YahboomMtepParser::ParseResult::kMtep) {
        if (mtepCount < 255) mtepCount++;
        for (int i = 0; i < 4; ++i) mtepSumRaw[i] += frameData[i];
      } else if (res == YahboomMtepParser::ParseResult::kOtherFrame) {
        blackboxLogEvent(nowMs, "UART_RX", rawFrame);
      } else if (res == YahboomMtepParser::ParseResult::kMalformed) {
        if (outBadCount < 255) outBadCount++;
      }
    }
  }

  if (mallCount > 0) {
    outMtepCount = mallCount;
    if (!s_hasMallBaseline) {
      for (int i = 0; i < 4; ++i) s_prevMall[i] = latestMall[i];
      s_hasMallBaseline = true;
      return true;
    }
    int32_t diff[4];
    bool jumpDetected = false;
    for (int i = 0; i < 4; ++i) {
      diff[i] = latestMall[i] - s_prevMall[i];
      if (std::abs(diff[i]) > 5000) {
        jumpDetected = true;
      }
    }
    for (int i = 0; i < 4; ++i) s_prevMall[i] = latestMall[i];
    if (jumpDetected) {
      blackboxLogEvent(nowMs, "DRV", "MALL jump reset");
      return true;
    }
    for (int i = 0; i < 4; ++i) {
      outRawDelta[i] = diff[i];
      outDelta[i] = diff[i] * (int32_t)ENC_DIR_SIGN[i];
    }
    return true;
  }

  if (mtepCount > 0) {
    outMtepCount = mtepCount;
    for (int i = 0; i < 4; ++i) {
      // Yahboom $MTEP 会高频重复发送 10ms 增量寄存器快照，超过 2 帧时按 20ms = 2×10ms 均值归一化
      int32_t normRaw = (mtepCount > 2)
                            ? (int32_t)std::lround((float)mtepSumRaw[i] * 2.0f / (float)mtepCount)
                            : mtepSumRaw[i];
      outRawDelta[i] = normRaw;
      outDelta[i] = normRaw * (int32_t)ENC_DIR_SIGN[i];
    }
    return true;
  }

  return false;
}

static void applyWheelOutputs(const WheelCommand wheel[4],
                              bool forceSend = false,
                              int32_t outSentPwm[4] = nullptr,
                              bool* outDidTx = nullptr,
                              bool* outZeroKeepalive = nullptr) {
  char cmdBuf[48];
  int32_t pwm[4] = {0, 0, 0, 0};
  yahboomFormatPwmCommandPerWheel(wheel, MOTOR_DIR_SIGN, PWM_SAFE_LIMIT,
                                  (BENCH_USB_NO_BATTERY_MODE != 0), cmdBuf, sizeof(cmdBuf),
                                  WHEEL_DEADZONE_PWM, pwm);
  if (outSentPwm != nullptr) {
    for (int i = 0; i < 4; ++i) outSentPwm[i] = pwm[i];
  }
  bool isZeroFrame = (strcmp(cmdBuf, "$pwm:0,0,0,0#") == 0);
  bool keepalive = (!forceSend && isZeroFrame && s_lastPwmWasZero && s_zeroKeepaliveCnt + 1 >= 10);
  bool shouldSend = forceSend || !isZeroFrame || !s_lastPwmWasZero || (++s_zeroKeepaliveCnt >= 10);
  if (shouldSend) {
    sendDriverRaw(cmdBuf);
    s_lastPwmWasZero = isZeroFrame;
    s_zeroKeepaliveCnt = 0;
  }
  if (outDidTx) *outDidTx = shouldSend;
  if (outZeroKeepalive) *outZeroKeepalive = keepalive;
}

static inline int16_t clampI16(long v) {
  if (v > 32767L) return 32767;
  if (v < -32768L) return -32768;
  return (int16_t)v;
}

static inline uint16_t clampU16(long v) {
  if (v < 0L) return 0;
  if (v > 65535L) return 65535U;
  return (uint16_t)v;
}

struct BlackboxAuxMeta {
  int8_t rawThr = 0;
  int8_t rawStr = 0;
  int8_t rawStrafe = 0;
  bool turbo = false;
  uint8_t macro = 0;
  bool light = false;
  int8_t rssi = 0;
  uint8_t udpRxCount = 0;
  uint8_t mtepCount = 0;
  uint8_t uartBadCount = 0;
  uint8_t txFlags = 0;
  uint16_t cmdAgeMs = 0;
  uint16_t loopExecUs = 0;
  int32_t rawEncDelta[4] = {0, 0, 0, 0};
  int32_t sentPwm[4] = {0, 0, 0, 0};
  float rawVbat = 0.0f;
  float cmdVx = 0.0f;
  float cmdVy = 0.0f;
  float cmdWz = 0.0f;
};

static BlackboxRecord buildBlackboxRecord(uint32_t nowMs,
                                          uint32_t tick50Hz,
                                          const ChassisStepOutput& out,
                                          const BlackboxAuxMeta& meta) {
  BlackboxRecord r = {};
  r.tsMs = nowMs;
  r.tick50Hz = tick50Hz;
  r.cmdAgeMs = meta.cmdAgeMs;
  r.loopExecUs = meta.loopExecUs;

  r.rawThr = meta.rawThr;
  r.rawStr = meta.rawStr;
  r.rawStrafe = meta.rawStrafe;
  uint8_t udpClamped = (meta.udpRxCount > 15) ? 15 : meta.udpRxCount;
  r.inputFlags = (meta.turbo ? 0x01U : 0U) |
                 ((meta.macro & 0x03U) << 1) |
                 (meta.light ? 0x08U : 0U) |
                 ((udpClamped & 0x0FU) << 4);
  r.wifiRssi = meta.rssi;
  r.mtepFrameCount = meta.mtepCount;
  r.uartBadFrames = meta.uartBadCount;
  r.txFlags = meta.txFlags;

  r.cmdVxMm = clampI16(std::lround(meta.cmdVx * 1000.0f));
  r.cmdVyMm = clampI16(std::lround(meta.cmdVy * 1000.0f));
  r.cmdWzMrad = clampI16(std::lround(meta.cmdWz * 1000.0f));
  r.rampVxMm = clampI16(std::lround(out.rampVx * 1000.0f));
  r.rampVyMm = clampI16(std::lround(out.rampVy * 1000.0f));
  r.rampWzMrad = clampI16(std::lround(out.rampWz * 1000.0f));

  uint8_t modeBits = 0;
  for (int i = 0; i < 4; ++i) {
    r.targetWheelMm[i] = clampI16(std::lround(out.wheelTargetMps[i] * 1000.0f));
    r.actualWheelMm[i] = clampI16(std::lround(out.wheelActualMps[i] * 1000.0f));
    r.rawEncDelta[i]   = clampI16(meta.rawEncDelta[i]);
    r.sentPwm[i]       = clampI16(meta.sentPwm[i]);
    r.pidIntMilli[i]   = clampI16(std::lround(out.pidIntegral[i] * 1000.0f));
    modeBits |= (uint8_t)(((uint8_t)out.wheel[i].mode & 0x03U) << (i * 2));
  }
  r.wheelModeBits = modeBits;

  r.rawVbatMv = clampU16(std::lround(meta.rawVbat * 1000.0f));
  r.filteredVbatMv = clampU16(std::lround(out.filteredVbat * 1000.0f));
  long scalePct = std::lround(out.pwmScale * 100.0f);
  r.pwmScalePct = (uint8_t)((scalePct < 0) ? 0 : ((scalePct > 100) ? 100 : scalePct));

  r.stateFlags = (out.armed ? 0x01U : 0U) |
                 (out.moving ? 0x02U : 0U) |
                 (out.softWatchdogActive ? 0x04U : 0U) |
                 (out.hardWatchdogTripped ? 0x08U : 0U) |
                 (out.regenOvervoltActive ? 0x10U : 0U) |
                 (out.lowVoltWarn ? 0x20U : 0U) |
                 (out.benchMode ? 0x40U : 0U) |
                 ((OPEN_LOOP_CALIB_MODE != 0) ? 0x80U : 0U);
  r.fault = (uint8_t)out.fault;
  r.eventCode = (uint8_t)out.eventCode;
  r.maxStallPct = out.maxStallPct;
  return r;
}

static SafetyAlertLevel mapAlertLevel(ChassisAlertLevel lvl) {
  switch (lvl) {
    case CHASSIS_ALERT_LOW_VOLT_WARN:         return ALERT_LOW_VOLT_WARN;
    case CHASSIS_ALERT_STALL_FAULT:           return ALERT_STALL_FAULT;
    case CHASSIS_ALERT_LOW_VOLT_CUTOFF:       return ALERT_LOW_VOLT_CUTOFF;
    case CHASSIS_ALERT_SENSOR_OR_POWER_FAULT: return ALERT_SENSOR_OR_POWER_FAULT;
    case CHASSIS_ALERT_ESTOP_LOCKED:          return ALERT_ESTOP_LOCKED;
    case CHASSIS_ALERT_NONE:
    default:                                  return ALERT_NONE;
  }
}

static void publishTelemetry(const ChassisStepOutput& out) {
  portENTER_CRITICAL(&g_ctrlMux);
  for (int i = 0; i < 4; ++i) {
    g_ctrl.telem.wheelRpm[i]    = out.wheelRpm[i];
    g_ctrl.telem.wheelPwmPct[i] = out.wheelPwmPct[i];
  }
  g_ctrl.telem.batteryVolt        = out.filteredVbat;
  g_ctrl.telem.lowVoltWarn        = out.lowVoltWarn;
  g_ctrl.telem.softWatchdogActive = out.softWatchdogActive;
  g_ctrl.telem.watchdogTripped    = out.hardWatchdogTripped;
  g_ctrl.telem.armed              = out.armed;
  g_ctrl.telem.moving             = out.moving;
  g_ctrl.telem.benchMode          = out.benchMode;
  g_ctrl.telem.fault              = out.fault;
  portEXIT_CRITICAL(&g_ctrlMux);
}

// ======================== Core 1: 50Hz RTOS 调度与单一串口写入任务 ========================
static void motorControlTask(void* pvParameters) {
  (void)pvParameters;

  esp_task_wdt_config_t wdtCfg = {
    .timeout_ms = CTRL_TASK_WDT_TIMEOUT_MS,
    .idle_core_mask = 0,
    .trigger_panic = true,
  };
  if (esp_task_wdt_reconfigure(&wdtCfg) == ESP_ERR_INVALID_STATE) {
    esp_task_wdt_init(&wdtCfg);
  }
  esp_task_wdt_add(nullptr);

  const TickType_t periodTicks = pdMS_TO_TICKS(CTRL_PERIOD_MS);
  TickType_t nextWake = xTaskGetTickCount() + periodTicks;
  uint32_t tick50Hz = 0;
  uint32_t lastMtepMs = millis();
  uint32_t lastUploadRetryMs = 0;
  uint8_t  uploadRetryCnt = 0;
  bool     hadSessionActivity = false;
  uint32_t idleSinceMs = 0;
  uint32_t lastAutoFlushMs = 0;
  uint16_t faultBurstTicks = 0;
  MotorFault prevFault = MOTOR_FAULT_NONE;

  while (true) {
    while (true) {
      TickType_t nowTick = xTaskGetTickCount();
      int32_t remTicks = (int32_t)(nextWake - nowTick);
      if (remTicks <= 0) break;

      uint32_t notified = ulTaskNotifyTake(pdTRUE, (TickType_t)remTicks);
      if (notified > 0) {
        bool needImmediateEstop = false;
        portENTER_CRITICAL(&g_ctrlMux);
        if (g_ctrl.estopReq) {
          needImmediateEstop = true;
          g_ctrl.estopReq = false;
        }
        portEXIT_CRITICAL(&g_ctrlMux);

        if (needImmediateEstop) {
          ChassisStepOutput estopOut = g_chassis.triggerImmediateEstop();
          int32_t estopPwm[4] = {0, 0, 0, 0};
          applyWheelOutputs(estopOut.wheel, true, estopPwm);
          applyWheelOutputs(estopOut.wheel, true);
          publishTelemetry(estopOut);
          uint32_t estopNow = millis();
          BlackboxAuxMeta estopMeta;
          estopMeta.txFlags = 0x05U;  // sentPwm + estopNow
          estopMeta.rawVbat = estopOut.filteredVbat;
          blackboxRecordFromCtrl(buildBlackboxRecord(estopNow, tick50Hz, estopOut, estopMeta));
          if (estopOut.eventMessage != nullptr) {
            blackboxLogEvent(estopNow, "ESTOP", estopOut.eventMessage);
            Serial.println(estopOut.eventMessage);
          }
        }
      }
    }
    nextWake += periodTicks;
    if ((int32_t)(xTaskGetTickCount() - nextWake) > (int32_t)periodTicks) {
      nextWake = xTaskGetTickCount() + periodTicks;
    }

    uint32_t t0Us = micros();
    esp_task_wdt_reset();
    tick50Hz++;
    if (tick50Hz == 250) {
      Serial.printf("[系统] 控制任务栈最小余量 HighWaterMark = %u bytes\n",
                    (unsigned int)uxTaskGetStackHighWaterMark(nullptr));
    }

    uint32_t nowMs = millis();
    ChassisInput in;
    BlackboxAuxMeta meta;
    bool gotMtep = drainDriverEncoders(in.encDelta, meta.rawEncDelta,
                                       meta.mtepCount, meta.uartBadCount, nowMs);
    in.rawVbat = batterySampleRawVoltage();
    meta.rawVbat = in.rawVbat;

    portENTER_CRITICAL(&g_ctrlMux);
    in.cmdVx          = g_ctrl.targetVx;
    in.cmdVy          = g_ctrl.targetVy;
    in.cmdWz          = g_ctrl.targetWz;
    in.neutralSeq     = g_ctrl.neutralFrameSeq;
    in.lastCmdMs      = g_ctrl.lastCmdMs;
    in.hasEverGotCmd  = g_ctrl.hasEverGotCmd;
    in.estopReq       = g_ctrl.estopReq;
    in.manualResetReq = g_ctrl.manualResetReq;
    meta.rawThr       = g_ctrl.rawThr;
    meta.rawStr       = g_ctrl.rawStr;
    meta.rawStrafe    = g_ctrl.rawStrafe;
    meta.turbo        = g_ctrl.turboMode;
    meta.macro        = g_ctrl.macro;
    meta.light        = g_ctrl.lightOn;
    meta.rssi         = g_ctrl.wifiRssi;
    meta.udpRxCount   = g_ctrl.udpRxCount;
    g_ctrl.estopReq       = false;
    g_ctrl.manualResetReq = false;
    g_ctrl.udpRxCount     = 0;
    portEXIT_CRITICAL(&g_ctrlMux);

    in.nowMs = nowMs;
    meta.cmdVx = in.cmdVx;
    meta.cmdVy = in.cmdVy;
    meta.cmdWz = in.cmdWz;
    int32_t age = (int32_t)(nowMs - in.lastCmdMs);
    meta.cmdAgeMs = clampU16(age < 0 ? 0 : age);

    // 驱动板编码器上报保活：前 2 次发 $upload:1,0,0# ($MALL)，之后交替尝试 $upload:0,1,0# ($MTEP)
    bool resentUpload = false;
    if (gotMtep) {
      lastMtepMs = in.nowMs;
      uploadRetryCnt = 0;
    } else if ((int32_t)(in.nowMs - lastMtepMs) > DRV_MTEP_TIMEOUT_MS &&
               (int32_t)(in.nowMs - lastUploadRetryMs) > 1000) {
      lastUploadRetryMs = in.nowMs;
      char upBuf[24];
      bool tryMtep = (uploadRetryCnt >= 2) && ((uploadRetryCnt & 1U) == 0U);
      if (tryMtep) {
        yahboomFormatUploadMtepCommand(upBuf, sizeof(upBuf));
      } else {
        yahboomFormatUploadMallCommand(upBuf, sizeof(upBuf));
      }
      if (uploadRetryCnt < 255) uploadRetryCnt++;
      sendDriverRaw(upBuf);
      resentUpload = true;
      blackboxLogEvent(in.nowMs, "DRV",
                       tryMtep ? "ENC timeout >500ms, resent $upload:0,1,0#"
                               : "ENC timeout >500ms, resent $upload:1,0,0#");
      if (!blackboxIsSerialExporting()) {
        Serial.printf("[驱动板] 超过 500ms 未收到编码器回包，已重发 %s\n", upBuf);
      }
    }

    ChassisStepOutput out = g_chassis.step(in);
    batterySetFilteredVoltage(out.filteredVbat);

    bool didTx = false;
    bool zeroKeepalive = false;
    applyWheelOutputs(out.wheel, false, meta.sentPwm, &didTx, &zeroKeepalive);
    peripheralsUpdateSafetyAlert(mapAlertLevel(out.alertLevel), tick50Hz);
    publishTelemetry(out);

    if (out.eventMessage != nullptr) {
      blackboxLogEvent(in.nowMs, "CHASSIS", out.eventMessage);
      Serial.println(out.eventMessage);
    }

    meta.txFlags = (didTx ? 0x01U : 0U) |
                   (resentUpload ? 0x02U : 0U) |
                   (zeroKeepalive ? 0x08U : 0U);
    meta.loopExecUs = clampU16((long)(micros() - t0Us));

    bool isNewFault = (out.fault != MOTOR_FAULT_NONE && out.fault != prevFault);
    bool shouldRecordFaultActivity = isNewFault &&
                                     (out.fault != MOTOR_FAULT_VBAT_SENSOR || hadSessionActivity);
    if (shouldRecordFaultActivity) {
      faultBurstTicks = 100;  // 故障触发后 2 秒内保持 50Hz 全速录帧留证，随后降回 1Hz
    } else if (faultBurstTicks > 0) {
      faultBurstTicks--;
    }

    bool commAnomaly = (meta.uartBadCount > 0) || resentUpload ||
                       (out.armed && meta.mtepCount == 0);
    uint8_t recFault = (faultBurstTicks > 0) ? (uint8_t)out.fault : 0U;
    if (BlackboxRingBuffer::shouldRecordTick(out.armed, out.moving, recFault,
                                             (uint8_t)out.eventCode, commAnomaly, tick50Hz)) {
      blackboxRecordFromCtrl(buildBlackboxRecord(in.nowMs, tick50Hz, out, meta));
    }

    bool allWheelsStopped = true;
    for (int i = 0; i < 4; ++i) {
      if (std::fabs(out.wheelActualMps[i]) >= 0.02f) {
        allWheelsStopped = false;
        break;
      }
    }
    bool cmdZero = (std::fabs(in.cmdVx) < 0.005f &&
                    std::fabs(in.cmdVy) < 0.005f &&
                    std::fabs(in.cmdWz) < 0.005f);

    if (out.moving || shouldRecordFaultActivity) {
      hadSessionActivity = true;
      idleSinceMs = 0;
    } else if (hadSessionActivity && !out.moving && allWheelsStopped && cmdZero) {
      if (idleSinceMs == 0) {
        idleSinceMs = in.nowMs;
      } else if ((int32_t)(in.nowMs - idleSinceMs) >= BLACKBOX_IDLE_FLUSH_HOLD_MS &&
                 (lastAutoFlushMs == 0 ||
                  (int32_t)(in.nowMs - lastAutoFlushMs) >= BLACKBOX_FLUSH_COOLDOWN_MS)) {
        hadSessionActivity = false;
        idleSinceMs = 0;
        lastAutoFlushMs = in.nowMs;
        blackboxNotifyAutoFlush();
      }
    } else {
      idleSinceMs = 0;
    }
    prevFault = out.fault;
  }
}

// ======================== 对外公开接口 ========================
void motorInit() {
  g_chassis.reset();
  initDriverUart();

  portENTER_CRITICAL(&g_ctrlMux);
  g_ctrl.lastCmdMs = millis();
  g_ctrl.hasEverGotCmd = false;
  g_ctrl.telem.benchMode = (BENCH_USB_NO_BATTERY_MODE != 0);
  portEXIT_CRITICAL(&g_ctrlMux);

  xTaskCreatePinnedToCore(motorControlTask, "MotorCtrl50Hz", CTRL_TASK_STACK_BYTES,
                          nullptr, 3, &g_ctrlTaskHandle, 1);
}

void motorEmergencyDisarm() {
  portENTER_CRITICAL(&g_ctrlMux);
  g_ctrl.targetVx  = 0.0f;
  g_ctrl.targetVy  = 0.0f;
  g_ctrl.targetWz  = 0.0f;
  g_ctrl.estopReq  = true;
  g_ctrl.lastCmdMs = millis();
  portEXIT_CRITICAL(&g_ctrlMux);
  if (g_ctrlTaskHandle != nullptr) {
    xTaskNotifyGive(g_ctrlTaskHandle);
  }
}

void motorDriveMecanum(int throttle, int steering, int strafe, bool turboMode, uint8_t macro) {
  float vx = 0.0f, vy = 0.0f, wz = 0.0f;
  bool isNeutral = false;
  g_chassis.mapJoystick(throttle, steering, strafe, turboMode, macro, vx, vy, wz, isNeutral);

  portENTER_CRITICAL(&g_ctrlMux);
  g_ctrl.targetVx      = vx;
  g_ctrl.targetVy      = vy;
  g_ctrl.targetWz      = wz;
  g_ctrl.hasEverGotCmd = true;
  g_ctrl.lastCmdMs     = millis();
  g_ctrl.rawThr        = (int8_t)((throttle < -100) ? -100 : ((throttle > 100) ? 100 : throttle));
  g_ctrl.rawStr        = (int8_t)((steering < -100) ? -100 : ((steering > 100) ? 100 : steering));
  g_ctrl.rawStrafe     = (int8_t)((strafe < -100) ? -100 : ((strafe > 100) ? 100 : strafe));
  g_ctrl.turboMode     = turboMode;
  g_ctrl.macro         = macro;
  if (g_ctrl.udpRxCount < 255) g_ctrl.udpRxCount++;
  if (isNeutral) {
    g_ctrl.neutralFrameSeq++;
  }
  portEXIT_CRITICAL(&g_ctrlMux);
}

void motorSetTelemetryAux(bool lightOn, int8_t wifiRssi) {
  portENTER_CRITICAL(&g_ctrlMux);
  g_ctrl.lightOn  = lightOn;
  g_ctrl.wifiRssi = wifiRssi;
  portEXIT_CRITICAL(&g_ctrlMux);
}

void motorSetVelocity(float vxMps, float vyMps, float wzRadps) {
  float vx = 0.0f, vy = 0.0f, wz = 0.0f;
  bool isNeutral = false;
  g_chassis.clampVelocity(vxMps, vyMps, wzRadps, vx, vy, wz, isNeutral);

  portENTER_CRITICAL(&g_ctrlMux);
  g_ctrl.targetVx      = vx;
  g_ctrl.targetVy      = vy;
  g_ctrl.targetWz      = wz;
  g_ctrl.hasEverGotCmd = true;
  g_ctrl.lastCmdMs     = millis();
  if (isNeutral) {
    g_ctrl.neutralFrameSeq++;
  }
  portEXIT_CRITICAL(&g_ctrlMux);
}

void motorRequestFaultReset() {
  portENTER_CRITICAL(&g_ctrlMux);
  g_ctrl.targetVx       = 0.0f;
  g_ctrl.targetVy       = 0.0f;
  g_ctrl.targetWz       = 0.0f;
  g_ctrl.manualResetReq = true;
  g_ctrl.hasEverGotCmd  = true;
  g_ctrl.lastCmdMs      = millis();
  portEXIT_CRITICAL(&g_ctrlMux);
}

bool motorIsMoving() {
  portENTER_CRITICAL(&g_ctrlMux);
  bool m = g_ctrl.telem.moving;
  portEXIT_CRITICAL(&g_ctrlMux);
  return m;
}

bool motorIsArmed() {
  portENTER_CRITICAL(&g_ctrlMux);
  bool a = g_ctrl.telem.armed;
  portEXIT_CRITICAL(&g_ctrlMux);
  return a;
}

bool motorIsStationary() {
  portENTER_CRITICAL(&g_ctrlMux);
  bool moving = g_ctrl.telem.moving;
  bool cmdZero = (std::fabs(g_ctrl.targetVx) < 0.005f &&
                  std::fabs(g_ctrl.targetVy) < 0.005f &&
                  std::fabs(g_ctrl.targetWz) < 0.005f);
  bool wheelsStopped = true;
  for (int i = 0; i < 4; ++i) {
    if (std::fabs(g_ctrl.telem.wheelRpm[i]) >= 5.0f) {
      wheelsStopped = false;
      break;
    }
  }
  portEXIT_CRITICAL(&g_ctrlMux);
  return !moving && cmdZero && wheelsStopped;
}

MotorFault motorGetFault() {
  portENTER_CRITICAL(&g_ctrlMux);
  MotorFault f = g_ctrl.telem.fault;
  portEXIT_CRITICAL(&g_ctrlMux);
  return f;
}

const char* motorFaultToString(MotorFault fault) {
  return ChassisControl::faultToString(fault);
}

void motorGetTelemetry(MotorTelemetry& out) {
  portENTER_CRITICAL(&g_ctrlMux);
  out = g_ctrl.telem;
  portEXIT_CRITICAL(&g_ctrlMux);
}
