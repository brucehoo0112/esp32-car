#include "chassis_control.h"
#include <cmath>
#include <cstdlib>

namespace {

constexpr float kPi = 3.14159265358979323846f;

template <typename T>
inline T clampVal(T v, T lo, T hi) {
  return (v < lo) ? lo : ((v > hi) ? hi : v);
}

inline float slewLimitAsym(float current, float target,
                           float accelLimit, float decelLimit, float dt) {
  float diff = target - current;
  bool isAccelerating = (current * target >= 0.0f) && (std::fabs(target) > std::fabs(current));
  float maxDelta = (isAccelerating ? accelLimit : decelLimit) * dt;
  if (diff > maxDelta)  return current + maxDelta;
  if (diff < -maxDelta) return current - maxDelta;
  return target;
}

}  // namespace

ChassisControl::ChassisControl(const ChassisConfig& cfg) : cfg_(cfg) {
  wheelCircumferenceM_ = kPi * cfg_.wheelDiameterM;
  kinematicL_ = (cfg_.wheelbaseM * 0.5f) + (cfg_.trackWidthM * 0.5f);
  windowLen_ = clampVal<uint8_t>(cfg_.stallWindowCycles, 1, kMaxStallWindow);
  reset();
}

void ChassisControl::reset() {
  resetMotionStates();
  winHead_ = 0;
  activeFault_ = MOTOR_FAULT_NONE;
  isArmed_ = false;
  lastSeenNeutralSeq_ = 0;
  freshNeutralCount_ = 0;
  filteredVbat_ = 0.0f;
  vbatInitialized_ = false;
  lowVoltCounter_ = 0;
  sensorFaultCounter_ = 0;
  regenOvervoltActive_ = false;
  prevHardWatchdog_ = false;
  prevSoftWatchdog_ = false;
}

void ChassisControl::resetMotionStates() {
  rampVx_ = rampVy_ = rampWz_ = 0.0f;
  for (int i = 0; i < 4; ++i) {
    pidIntegral_[i]      = 0.0f;
    highStallCounter_[i] = 0;
    lowStallCounter_[i]  = 0;
    polarityCounter_[i]  = 0;
    activeWheelDir_[i]   = 0;
    reversalHoldCnt_[i]  = 0;
    for (uint8_t k = 0; k < kMaxStallWindow; ++k) {
      tickWindow_[i][k] = 0;
    }
  }
}

int ChassisControl::applyDeadzoneRemap(int val, int deadzone) {
  val = clampVal(val, -100, 100);
  int a = std::abs(val);
  if (a <= deadzone) return 0;
  int span = 100 - deadzone;
  if (span <= 0) return 0;
  int mapped = ((a - deadzone) * 100 + (span / 2)) / span;
  mapped = clampVal(mapped, 1, 100);
  return (val > 0) ? mapped : -mapped;
}

void ChassisControl::mapJoystick(int throttle, int steering, int strafe,
                                 bool turboMode, uint8_t macro,
                                 float& outVx, float& outVy, float& outWz,
                                 bool& outIsNeutral) const {
  int thr = applyDeadzoneRemap(throttle, cfg_.controlDeadzone);
  int str = applyDeadzoneRemap(steering, cfg_.controlDeadzone);
  int stf = applyDeadzoneRemap(strafe, cfg_.controlDeadzone);

  float modeScale = turboMode ? 1.0f : cfg_.ecoSpeedScale;
  outVx = (thr / 100.0f) * cfg_.maxVxMps * modeScale;
  outVy = 0.0f;
  outWz = 0.0f;

  if (macro == MACRO_ORBIT_LEFT) {
    outVy = cfg_.orbitTangentMps * modeScale;
    outWz = -outVy / cfg_.orbitRadiusM;
  } else if (macro == MACRO_ORBIT_RIGHT) {
    outVy = -cfg_.orbitTangentMps * modeScale;
    outWz = -outVy / cfg_.orbitRadiusM;
  } else {
    outVy = -(stf / 100.0f) * cfg_.maxVyMps * modeScale;
    // 纯倒车转向过零平滑过渡 (FW-J)
    float wzSign = -1.0f;
    if (stf == 0 && thr < 0) {
      float revBlend = clampVal((float)(-thr) / 20.0f, 0.0f, 1.0f);
      wzSign = -1.0f + 2.0f * revBlend;
    }
    outWz = wzSign * (str / 100.0f) * cfg_.maxWzRadps * modeScale;
  }

  outIsNeutral = (thr == 0 && str == 0 && stf == 0 && macro == MACRO_NONE);
}

void ChassisControl::clampVelocity(float vxMps, float vyMps, float wzRadps,
                                   float& outVx, float& outVy, float& outWz,
                                   bool& outIsNeutral) const {
  outVx = clampVal(vxMps, -cfg_.maxVxMps, cfg_.maxVxMps);
  outVy = clampVal(vyMps, -cfg_.maxVyMps, cfg_.maxVyMps);
  outWz = clampVal(wzRadps, -cfg_.maxWzRadps, cfg_.maxWzRadps);
  outIsNeutral = (std::fabs(outVx) < 0.001f &&
                  std::fabs(outVy) < 0.001f &&
                  std::fabs(outWz) < 0.001f);
}

ChassisStepOutput ChassisControl::buildCoastOutput(const char* eventMsg) const {
  ChassisStepOutput out;
  for (int i = 0; i < 4; ++i) {
    out.wheel[i].mode = WHEEL_MODE_COAST;
    out.wheel[i].dutyNorm = 0.0f;
    out.wheelPwmPct[i] = 0;
  }
  out.filteredVbat = filteredVbat_;
  out.armed = isArmed_;
  out.moving = false;
  out.benchMode = cfg_.benchMode;
  out.fault = activeFault_;
  out.regenOvervoltActive = regenOvervoltActive_;
  out.eventMessage = eventMsg;

  if (activeFault_ == MOTOR_FAULT_VBAT_SENSOR) {
    out.alertLevel = CHASSIS_ALERT_SENSOR_OR_POWER_FAULT;
  } else if (activeFault_ == MOTOR_FAULT_LOW_VOLT) {
    out.alertLevel = CHASSIS_ALERT_LOW_VOLT_CUTOFF;
  } else if (activeFault_ == MOTOR_FAULT_ESTOP) {
    out.alertLevel = CHASSIS_ALERT_ESTOP_LOCKED;
  } else if (activeFault_ != MOTOR_FAULT_NONE) {
    out.alertLevel = CHASSIS_ALERT_STALL_FAULT;
  } else {
    out.alertLevel = CHASSIS_ALERT_NONE;
  }
  return out;
}

ChassisStepOutput ChassisControl::triggerImmediateEstop() {
  if (activeFault_ != MOTOR_FAULT_LOW_VOLT && activeFault_ != MOTOR_FAULT_VBAT_SENSOR) {
    activeFault_ = MOTOR_FAULT_ESTOP;
  }
  isArmed_ = false;
  freshNeutralCount_ = 0;
  resetMotionStates();
  ChassisStepOutput out = buildCoastOutput("[安全] 收到急停指令 -> 已立即切断输出并锁存 (MOTOR_FAULT_ESTOP)");
  out.eventCode = CHASSIS_EVT_ESTOP;
  return out;
}

ChassisStepOutput ChassisControl::step(const ChassisInput& in) {
  ChassisStepOutput out;
  out.benchMode = cfg_.benchMode;
  const char* eventMsg = nullptr;
  ChassisEventCode eventCode = CHASSIS_EVT_NONE;
  uint8_t maxStallPct = 0;

  // 1. 编码器增量与 160ms 滑动窗口净位移
  float actualMps[4] = {0, 0, 0, 0};
  int32_t windowNetTicks[4] = {0, 0, 0, 0};
  for (int i = 0; i < 4; ++i) {
    tickWindow_[i][winHead_] = in.encDelta[i];
    for (uint8_t k = 0; k < windowLen_; ++k) {
      windowNetTicks[i] += tickWindow_[i][k];
    }
    float revPerSec = ((float)in.encDelta[i] / cfg_.ticksPerRev) / cfg_.ctrlDtS;
    actualMps[i] = revPerSec * wheelCircumferenceM_;
    out.wheelRpm[i] = revPerSec * 60.0f;
    out.wheelActualMps[i] = actualMps[i];
  }
  winHead_ = (uint8_t)((winHead_ + 1) % windowLen_);

  // 2. 电池电压滤波、上下限采样断线锁止、瞬态过压回退与 3S 欠压永久锁存
  if (!vbatInitialized_) {
    filteredVbat_ = in.rawVbat;
    vbatInitialized_ = true;
  } else {
    filteredVbat_ = filteredVbat_ * 0.88f + in.rawVbat * 0.12f;
  }
  out.filteredVbat = filteredVbat_;

  if (in.rawVbat > cfg_.vbatRegenOvervoltV) {
    regenOvervoltActive_ = true;
  } else if (in.rawVbat <= cfg_.vbatRegenRecoverV) {
    regenOvervoltActive_ = false;
  }
  out.regenOvervoltActive = regenOvervoltActive_;

  bool lowVoltWarn = false;
  if (!cfg_.benchMode) {
    if (filteredVbat_ < cfg_.vbatSensorMinV || filteredVbat_ > cfg_.vbatSensorMaxV) {
      lowVoltCounter_ = 0;
      if (++sensorFaultCounter_ >= cfg_.vbatSensorFaultCycles) {
        sensorFaultCounter_ = cfg_.vbatSensorFaultCycles;
        if (activeFault_ != MOTOR_FAULT_VBAT_SENSOR) {
          activeFault_ = MOTOR_FAULT_VBAT_SENSOR;
          isArmed_ = false;
          freshNeutralCount_ = 0;
          resetMotionStates();
          eventMsg = "[保护] 动力未接或分压上/下臂断线，已锁止驱动!";
          eventCode = CHASSIS_EVT_VBAT_SENSOR_FAULT;
        }
      }
    } else {
      sensorFaultCounter_ = 0;
      if (filteredVbat_ < cfg_.vbatWarnV) {
        lowVoltWarn = true;
      }
      if (filteredVbat_ < cfg_.vbatCutoffV) {
        if (++lowVoltCounter_ >= cfg_.vbatCutoffCycles) {
          lowVoltCounter_ = cfg_.vbatCutoffCycles;
          if (activeFault_ != MOTOR_FAULT_LOW_VOLT) {
            activeFault_ = MOTOR_FAULT_LOW_VOLT;
            isArmed_ = false;
            freshNeutralCount_ = 0;
            resetMotionStates();
            eventMsg = "[保护] 3S 电池欠压锁死，请立即停机充电!";
            eventCode = CHASSIS_EVT_LOW_VOLT_CUTOFF;
          }
        }
      } else {
        lowVoltCounter_ = 0;
      }
    }
  }

  // 3. 显式急停与两级看门狗失联检查 (有符号差值防无符号下溢)
  float cmdVx = in.cmdVx;
  float cmdVy = in.cmdVy;
  float cmdWz = in.cmdWz;

  if (in.estopReq) {
    if (activeFault_ != MOTOR_FAULT_LOW_VOLT && activeFault_ != MOTOR_FAULT_VBAT_SENSOR) {
      activeFault_ = MOTOR_FAULT_ESTOP;
    }
    isArmed_ = false;
    freshNeutralCount_ = 0;
    lastSeenNeutralSeq_ = in.neutralSeq;
    resetMotionStates();
    eventMsg = "[安全] 收到急停指令 -> 已锁存急停状态 (需手动解除)";
    eventCode = CHASSIS_EVT_ESTOP;
  }

  int32_t cmdAgeMs = (int32_t)(in.nowMs - in.lastCmdMs);
  if (cmdAgeMs < 0) cmdAgeMs = 0;

  bool hardWatchdogTripped = (!in.hasEverGotCmd) || (cmdAgeMs > cfg_.cmdHardTimeoutMs);
  bool softWatchdogActive  = (!hardWatchdogTripped) && (cmdAgeMs > cfg_.cmdSoftTimeoutMs);

  if (hardWatchdogTripped) {
    if (in.hasEverGotCmd && !prevHardWatchdog_ && (isArmed_ || std::fabs(rampVx_) > 0.01f)) {
      eventMsg = "[安全] 1000ms 硬超时失联触发，切断输出并退回待命态 (DISARMED)";
      eventCode = CHASSIS_EVT_HARD_WDT;
      prevHardWatchdog_ = true;
    }
    isArmed_ = false;
    freshNeutralCount_ = 0;
    lastSeenNeutralSeq_ = in.neutralSeq;
    cmdVx = cmdVy = cmdWz = 0.0f;
    resetMotionStates();
    prevSoftWatchdog_ = false;
  } else {
    prevHardWatchdog_ = false;
    if (softWatchdogActive) {
      if (!prevSoftWatchdog_ && isArmed_) {
        eventMsg = "[安全] 300ms 软超时触发，柔和刹停保持 ARMED";
        eventCode = CHASSIS_EVT_SOFT_WDT;
        prevSoftWatchdog_ = true;
      }
      cmdVx = cmdVy = cmdWz = 0.0f;
    } else {
      prevSoftWatchdog_ = false;
    }
  }

  // 4. 手动复位请求处理
  if (in.manualResetReq && activeFault_ != MOTOR_FAULT_NONE) {
    bool powerSafeToClear = true;
    if (!cfg_.benchMode) {
      if (activeFault_ == MOTOR_FAULT_LOW_VOLT || activeFault_ == MOTOR_FAULT_VBAT_SENSOR) {
        powerSafeToClear = (filteredVbat_ >= cfg_.vbatRecoverV &&
                            filteredVbat_ <= cfg_.vbatSensorMaxV);
      } else {
        powerSafeToClear = (filteredVbat_ >= cfg_.vbatCutoffV &&
                            filteredVbat_ <= cfg_.vbatSensorMaxV);
      }
    }
    if (powerSafeToClear) {
      activeFault_ = MOTOR_FAULT_NONE;
      lowVoltCounter_ = 0;
      sensorFaultCounter_ = 0;
      isArmed_ = false;
      freshNeutralCount_ = 0;
      lastSeenNeutralSeq_ = in.neutralSeq;
      resetMotionStates();
      eventMsg = "[安全] 复位成功 -> 进入待命态(需摇杆回中解锁)";
      eventCode = CHASSIS_EVT_RESET_OK;
    } else {
      eventMsg = "[拒绝复位] 当前电压未处于安全恢复区间，保持锁止!";
      eventCode = CHASSIS_EVT_RESET_REJECTED;
    }
  }

  // 5. DISARMED -> ARMED 连续新鲜回中帧握手
  if (activeFault_ == MOTOR_FAULT_NONE && !hardWatchdogTripped && !isArmed_) {
    bool cmdIsZero = (std::fabs(cmdVx) < 0.001f &&
                      std::fabs(cmdVy) < 0.001f &&
                      std::fabs(cmdWz) < 0.001f);
    if (cmdIsZero && in.neutralSeq != lastSeenNeutralSeq_) {
      lastSeenNeutralSeq_ = in.neutralSeq;
      if (++freshNeutralCount_ >= cfg_.armNeutralFrames) {
        isArmed_ = true;
        freshNeutralCount_ = cfg_.armNeutralFrames;
        eventMsg = "[安全] 连续收到新鲜回中帧，底盘已解锁使能 (ARMED)";
        eventCode = CHASSIS_EVT_ARMED;
      }
    } else if (!cmdIsZero) {
      freshNeutralCount_ = 0;
      lastSeenNeutralSeq_ = in.neutralSeq;
    }
  }

  // 6. 运动学逆解、过零换向互锁、防饱和畸变缩放、闭环 PI 与三重故障检测
  float outPwm[4] = {0, 0, 0, 0};
  bool isMoving = false;

  if (activeFault_ != MOTOR_FAULT_NONE || !isArmed_ ||
      (std::fabs(cmdVx) < 0.005f && std::fabs(cmdVy) < 0.005f && std::fabs(cmdWz) < 0.005f &&
       std::fabs(rampVx_) < 0.005f && std::fabs(rampVy_) < 0.005f && std::fabs(rampWz_) < 0.005f)) {
    for (int i = 0; i < 4; ++i) {
      out.wheel[i].mode = WHEEL_MODE_COAST;
      out.wheel[i].dutyNorm = 0.0f;
    }
    resetMotionStates();
  } else {
    rampVx_ = slewLimitAsym(rampVx_, cmdVx, cfg_.accelVxLimit, cfg_.decelVxLimit, cfg_.ctrlDtS);
    rampVy_ = slewLimitAsym(rampVy_, cmdVy, cfg_.accelVyLimit, cfg_.decelVyLimit, cfg_.ctrlDtS);
    rampWz_ = slewLimitAsym(rampWz_, cmdWz, cfg_.accelWzLimit, cfg_.decelWzLimit, cfg_.ctrlDtS);

    float wTarget[4];
    wTarget[0] = rampVx_ - rampVy_ - rampWz_ * kinematicL_; // FL
    wTarget[1] = rampVx_ + rampVy_ + rampWz_ * kinematicL_; // FR
    wTarget[2] = rampVx_ + rampVy_ - rampWz_ * kinematicL_; // RL
    wTarget[3] = rampVx_ - rampVy_ + rampWz_ * kinematicL_; // RR

    float maxAbsTarget = 0.0f;
    for (int i = 0; i < 4; ++i) {
      float a = std::fabs(wTarget[i]);
      if (a > maxAbsTarget) maxAbsTarget = a;
    }
    if (maxAbsTarget > cfg_.maxWheelMps) {
      float scale = cfg_.maxWheelMps / maxAbsTarget;
      for (int i = 0; i < 4; ++i) wTarget[i] *= scale;
    }

    MotorFault detectedFault = MOTOR_FAULT_NONE;
    bool brakingWheel[4] = {false, false, false, false};
    float uRaw[4] = {0, 0, 0, 0};

    for (int i = 0; i < 4; ++i) {
      if (std::fabs(wTarget[i]) < 0.015f) {
        pidIntegral_[i]      = 0.0f;
        highStallCounter_[i] = 0;
        lowStallCounter_[i]  = 0;
        polarityCounter_[i]  = 0;
        if (std::fabs(actualMps[i]) < cfg_.reversalSafeMps) {
          activeWheelDir_[i] = 0;
        }
        uRaw[i] = 0.0f;
        continue;
      }

      int8_t reqDir = (wTarget[i] > 0.0f) ? 1 : -1;

      if (activeWheelDir_[i] != 0 && reqDir != activeWheelDir_[i]) {
        reversalHoldCnt_[i] = cfg_.reversalHoldCycles;
        activeWheelDir_[i]  = 0;
        pidIntegral_[i]     = 0.0f;
      }

      if (reversalHoldCnt_[i] > 0 ||
          (activeWheelDir_[i] == 0 && (reqDir * actualMps[i] < -cfg_.reversalSafeMps))) {
        if (reversalHoldCnt_[i] > 0) reversalHoldCnt_[i]--;
        pidIntegral_[i]      = 0.0f;
        highStallCounter_[i] = 0;
        lowStallCounter_[i]  = 0;
        polarityCounter_[i]  = 0;
        uRaw[i]              = 0.0f;
        brakingWheel[i]      = true;
        continue;
      }

      activeWheelDir_[i] = reqDir;

      if (cfg_.openLoopCalibMode) {
        uRaw[i] = clampVal(wTarget[i] / cfg_.maxWheelMps, -cfg_.pwmSafeLimit, cfg_.pwmSafeLimit);
      } else {
        float err = wTarget[i] - actualMps[i];
        pidIntegral_[i] = clampVal(pidIntegral_[i] + err * cfg_.pidKi * cfg_.ctrlDtS,
                                   -cfg_.pidIntLimit, cfg_.pidIntLimit);
        float voltComp = (filteredVbat_ >= cfg_.vbatSensorMinV)
                             ? clampVal(cfg_.vbatNominalV / filteredVbat_, 0.85f, 1.25f)
                             : 1.0f;
        uRaw[i] = (cfg_.pidKff * wTarget[i] + cfg_.pidKp * err + pidIntegral_[i]) * voltComp;
      }
    }

    // 四轮整体防饱和畸变缩放 (FW-I)
    float maxAbsU = 0.0f;
    for (int i = 0; i < 4; ++i) {
      float a = std::fabs(uRaw[i]);
      if (a > maxAbsU) maxAbsU = a;
    }
    float pwmScale = (maxAbsU > cfg_.pwmSafeLimit) ? (cfg_.pwmSafeLimit / maxAbsU) : 1.0f;
    out.pwmScale = pwmScale;
    out.rampVx = rampVx_;
    out.rampVy = rampVy_;
    out.rampWz = rampWz_;
    for (int i = 0; i < 4; ++i) {
      outPwm[i] = uRaw[i] * pwmScale;
      out.wheelTargetMps[i] = wTarget[i];
      out.pidIntegral[i] = pidIntegral_[i];
    }

    // 三重故障检测 (相对速度判据 FW-D)
    for (int i = 0; i < 4; ++i) {
      if (brakingWheel[i] || std::fabs(wTarget[i]) < 0.015f) continue;

      float absPwm = std::fabs(outPwm[i]);
      float windowAvgMps =
          ((std::fabs((float)windowNetTicks[i]) / cfg_.ticksPerRev) /
           ((float)windowLen_ * cfg_.ctrlDtS)) *
          wheelCircumferenceM_;
      float absTargetMps = std::fabs(wTarget[i]);

      if (absPwm >= cfg_.polarityFaultPwmRatio &&
          (outPwm[i] * wTarget[i] > 0.0f) &&
          (outPwm[i] * actualMps[i] < 0.0f) &&
          std::fabs(actualMps[i]) >= cfg_.polarityFaultMinMps) {
        if (++polarityCounter_[i] >= cfg_.polarityConfirmCycles) {
          detectedFault = (MotorFault)(MOTOR_FAULT_STALL_FL + i);
          eventMsg = "[保护] 触发极性反接正反馈反转，四轮已高阻断电并永久锁存!";
          eventCode = CHASSIS_EVT_POLARITY_FAULT;
        }
      } else {
        polarityCounter_[i] = 0;
      }

      if (absTargetMps >= cfg_.stallMinTargetMps &&
          windowAvgMps < absTargetMps * cfg_.stallSpeedRatio) {
        if (absPwm >= cfg_.stallHighPwmRatio) {
          if (++highStallCounter_[i] >= cfg_.stallHighConfirmCycles) {
            detectedFault = (MotorFault)(MOTOR_FAULT_STALL_FL + i);
            eventMsg = "[保护] 触发大电流快速堵转，四轮已高阻断电并永久锁存!";
            eventCode = CHASSIS_EVT_HIGH_STALL_FAULT;
          }
        } else {
          highStallCounter_[i] = 0;
        }

        if (absPwm >= cfg_.stallLowPwmRatio) {
          if (++lowStallCounter_[i] >= cfg_.stallLowConfirmCycles) {
            detectedFault = (MotorFault)(MOTOR_FAULT_STALL_FL + i);
            eventMsg = "[保护] 触发低占空比持续卡滞过流，四轮已高阻断电并永久锁存!";
            eventCode = CHASSIS_EVT_LOW_STALL_FAULT;
          }
        } else {
          lowStallCounter_[i] = 0;
        }
      } else {
        highStallCounter_[i] = 0;
        lowStallCounter_[i] = 0;
      }

      auto updatePct = [&](int cnt, int limit) {
        if (limit <= 0) return;
        int pct = (cnt * 100) / limit;
        if (pct > 100) pct = 100;
        if (pct > (int)maxStallPct) maxStallPct = (uint8_t)pct;
      };
      updatePct(polarityCounter_[i], cfg_.polarityConfirmCycles);
      updatePct(highStallCounter_[i], cfg_.stallHighConfirmCycles);
      updatePct(lowStallCounter_[i], cfg_.stallLowConfirmCycles);
    }

    if (detectedFault != MOTOR_FAULT_NONE) {
      activeFault_ = detectedFault;
      isArmed_ = false;
      freshNeutralCount_ = 0;
      resetMotionStates();
      for (int i = 0; i < 4; ++i) {
        outPwm[i] = 0.0f;
        out.wheel[i].mode = WHEEL_MODE_COAST;
        out.wheel[i].dutyNorm = 0.0f;
      }
    } else {
      for (int i = 0; i < 4; ++i) {
        if (brakingWheel[i]) {
          out.wheel[i].mode = regenOvervoltActive_ ? WHEEL_MODE_COAST : WHEEL_MODE_BRAKE_SLOW_DECAY;
          out.wheel[i].dutyNorm = 0.0f;
          isMoving = true;
        } else if (regenOvervoltActive_ &&
                   ((outPwm[i] * actualMps[i] < 0.0f) ||
                    (std::fabs(wTarget[i]) < std::fabs(actualMps[i])))) {
          out.wheel[i].mode = WHEEL_MODE_COAST;
          out.wheel[i].dutyNorm = 0.0f;
        } else {
          out.wheel[i].mode = WHEEL_MODE_DRIVE_SLOW_DECAY;
          out.wheel[i].dutyNorm = outPwm[i];
          if (std::fabs(outPwm[i]) > 0.02f) isMoving = true;
        }
      }
    }
  }

  for (int i = 0; i < 4; ++i) {
    out.wheelPwmPct[i] = (int)std::lround(outPwm[i] * 100.0f);
  }
  out.lowVoltWarn = lowVoltWarn;
  out.softWatchdogActive = softWatchdogActive;
  out.hardWatchdogTripped = hardWatchdogTripped;
  out.armed = isArmed_;
  out.moving = isMoving;
  out.fault = activeFault_;
  out.eventMessage = eventMsg;
  out.eventCode = eventCode;
  out.maxStallPct = maxStallPct;

  if (activeFault_ == MOTOR_FAULT_VBAT_SENSOR) {
    out.alertLevel = CHASSIS_ALERT_SENSOR_OR_POWER_FAULT;
  } else if (activeFault_ == MOTOR_FAULT_LOW_VOLT) {
    out.alertLevel = CHASSIS_ALERT_LOW_VOLT_CUTOFF;
  } else if (activeFault_ == MOTOR_FAULT_ESTOP) {
    out.alertLevel = CHASSIS_ALERT_ESTOP_LOCKED;
  } else if (activeFault_ != MOTOR_FAULT_NONE) {
    out.alertLevel = CHASSIS_ALERT_STALL_FAULT;
  } else if (lowVoltWarn) {
    out.alertLevel = CHASSIS_ALERT_LOW_VOLT_WARN;
  } else {
    out.alertLevel = CHASSIS_ALERT_NONE;
  }

  return out;
}

const char* ChassisControl::faultToString(MotorFault fault) {
  switch (fault) {
    case MOTOR_FAULT_NONE:        return "OK";
    case MOTOR_FAULT_STALL_FL:    return "STALL_FL";
    case MOTOR_FAULT_STALL_FR:    return "STALL_FR";
    case MOTOR_FAULT_STALL_RL:    return "STALL_RL";
    case MOTOR_FAULT_STALL_RR:    return "STALL_RR";
    case MOTOR_FAULT_LOW_VOLT:    return "LOW_VOLT";
    case MOTOR_FAULT_VBAT_SENSOR: return "NO_12V_OR_ADC_OPEN";
    case MOTOR_FAULT_ESTOP:       return "ESTOP_LOCKED";
    default:                      return "UNKNOWN";
  }
}
