#pragma once
#include <cstdint>

enum MotorFault : uint8_t {
  MOTOR_FAULT_NONE        = 0,
  MOTOR_FAULT_STALL_FL    = 1,
  MOTOR_FAULT_STALL_FR    = 2,
  MOTOR_FAULT_STALL_RL    = 3,
  MOTOR_FAULT_STALL_RR    = 4,
  MOTOR_FAULT_LOW_VOLT    = 5,
  MOTOR_FAULT_VBAT_SENSOR = 6,  // 动力未接或电压分压上/下臂断路 (< 6.5V 或 > 14.5V)
  MOTOR_FAULT_ESTOP       = 7   // 显式急停锁定态 (需手动点击解除并回中解锁)
};

enum OrbitMacro : uint8_t {
  MACRO_NONE        = 0,
  MACRO_ORBIT_LEFT  = 1,
  MACRO_ORBIT_RIGHT = 2
};

enum ChassisAlertLevel : uint8_t {
  CHASSIS_ALERT_NONE = 0,
  CHASSIS_ALERT_LOW_VOLT_WARN,
  CHASSIS_ALERT_STALL_FAULT,
  CHASSIS_ALERT_LOW_VOLT_CUTOFF,
  CHASSIS_ALERT_SENSOR_OR_POWER_FAULT,
  CHASSIS_ALERT_ESTOP_LOCKED
};

enum ChassisEventCode : uint8_t {
  CHASSIS_EVT_NONE = 0,
  CHASSIS_EVT_ARMED = 1,
  CHASSIS_EVT_SOFT_WDT = 2,
  CHASSIS_EVT_HARD_WDT = 3,
  CHASSIS_EVT_ESTOP = 4,
  CHASSIS_EVT_RESET_OK = 5,
  CHASSIS_EVT_RESET_REJECTED = 6,
  CHASSIS_EVT_VBAT_SENSOR_FAULT = 7,
  CHASSIS_EVT_LOW_VOLT_CUTOFF = 8,
  CHASSIS_EVT_POLARITY_FAULT = 9,
  CHASSIS_EVT_HIGH_STALL_FAULT = 10,
  CHASSIS_EVT_LOW_STALL_FAULT = 11
};

enum WheelActuationMode : uint8_t {
  WHEEL_MODE_COAST = 0,          // IN1=0, IN2=0 高阻滑行/关断
  WHEEL_MODE_BRAKE_SLOW_DECAY,   // IN1=1, IN2=1 下管双导通内阻制动
  WHEEL_MODE_DRIVE_SLOW_DECAY    // 慢衰减闭环驱动 (1 / 1-PWM)
};

struct WheelCommand {
  WheelActuationMode mode = WHEEL_MODE_COAST;
  float dutyNorm = 0.0f;         // [-pwmSafeLimit, +pwmSafeLimit]
};

struct ChassisConfig {
  bool     benchMode              = false;
  bool     openLoopCalibMode      = false;

  int      controlDeadzone        = 8;
  uint8_t  armNeutralFrames       = 5;
  int32_t  cmdSoftTimeoutMs       = 300;
  int32_t  cmdHardTimeoutMs       = 1000;

  float    ctrlDtS                = 0.020f;
  float    wheelDiameterM         = 0.080f;
  float    wheelbaseM             = 0.125f;
  float    trackWidthM            = 0.190f;
  float    ticksPerRev            = 1320.0f;

  float    pwmSafeLimit           = 0.78f;
  float    maxVxMps               = 0.72f;
  float    maxVyMps               = 0.52f;
  float    maxWzRadps             = 2.80f;
  float    maxWheelMps            = 0.85f;
  float    ecoSpeedScale          = 0.50f;

  float    orbitTangentMps        = 0.40f;
  float    orbitRadiusM           = 0.55f;

  float    accelVxLimit           = 0.90f;
  float    decelVxLimit           = 2.00f;
  float    accelVyLimit           = 0.65f;
  float    decelVyLimit           = 1.60f;
  float    accelWzLimit           = 3.20f;
  float    decelWzLimit           = 5.00f;

  uint8_t  reversalHoldCycles     = 3;
  float    reversalSafeMps        = 0.08f;

  float    pidKff                 = 0.82f;
  float    pidKp                  = 0.50f;
  float    pidKi                  = 1.50f;
  float    pidIntLimit            = 0.32f;

  uint8_t  stallWindowCycles      = 8;     // <= kMaxStallWindow
  float    stallMinTargetMps      = 0.05f;
  float    stallSpeedRatio        = 0.25f;
  float    stallHighPwmRatio      = 0.45f;
  int      stallHighConfirmCycles = 25;
  float    stallLowPwmRatio       = 0.22f;
  int      stallLowConfirmCycles  = 50;
  float    polarityFaultPwmRatio  = 0.25f;
  float    polarityFaultMinMps    = 0.10f;
  int      polarityConfirmCycles  = 8;

  float    vbatSensorMinV         = 6.50f;
  float    vbatSensorMaxV         = 14.50f;
  int      vbatSensorFaultCycles  = 10;
  float    vbatRegenOvervoltV     = 13.60f;
  float    vbatRegenRecoverV      = 13.20f;
  float    vbatNominalV           = 11.10f;
  float    vbatWarnV              = 10.80f;
  float    vbatCutoffV            = 10.50f;
  float    vbatRecoverV           = 10.95f;
  int      vbatCutoffCycles       = 40;
};

struct ChassisInput {
  uint32_t nowMs           = 0;
  int32_t  encDelta[4]     = {0, 0, 0, 0};
  float    rawVbat         = 0.0f;
  float    cmdVx           = 0.0f;
  float    cmdVy           = 0.0f;
  float    cmdWz           = 0.0f;
  uint32_t neutralSeq      = 0;
  uint32_t lastCmdMs       = 0;
  bool     hasEverGotCmd   = false;
  bool     estopReq        = false;
  bool     manualResetReq  = false;
};

struct ChassisStepOutput {
  WheelCommand      wheel[4];
  float             wheelRpm[4]        = {0, 0, 0, 0};
  int               wheelPwmPct[4]     = {0, 0, 0, 0};
  float             filteredVbat       = 0.0f;
  bool              lowVoltWarn        = false;
  bool              softWatchdogActive = false;
  bool              hardWatchdogTripped = true;
  bool              regenOvervoltActive = false;
  bool              armed              = false;
  bool              moving             = false;
  bool              benchMode          = false;
  MotorFault        fault              = MOTOR_FAULT_NONE;
  ChassisAlertLevel alertLevel         = CHASSIS_ALERT_NONE;
  const char*       eventMessage       = nullptr;
  // 只读黑匣子观测字段（不影响控制逻辑）
  float             rampVx             = 0.0f;
  float             rampVy             = 0.0f;
  float             rampWz             = 0.0f;
  float             wheelTargetMps[4]  = {0, 0, 0, 0};
  float             wheelActualMps[4]  = {0, 0, 0, 0};
  float             pidIntegral[4]     = {0, 0, 0, 0};
  float             pwmScale           = 1.0f;
  uint8_t           maxStallPct        = 0;
  ChassisEventCode  eventCode          = CHASSIS_EVT_NONE;
};

class ChassisControl {
 public:
  static constexpr uint8_t kMaxStallWindow = 16;

  explicit ChassisControl(const ChassisConfig& cfg);

  void reset();

  static int applyDeadzoneRemap(int val, int deadzone);

  void mapJoystick(int throttle, int steering, int strafe,
                   bool turboMode, uint8_t macro,
                   float& outVx, float& outVy, float& outWz,
                   bool& outIsNeutral) const;

  void clampVelocity(float vxMps, float vyMps, float wzRadps,
                     float& outVx, float& outVy, float& outWz,
                     bool& outIsNeutral) const;

  ChassisStepOutput triggerImmediateEstop();
  ChassisStepOutput step(const ChassisInput& in);

  static const char* faultToString(MotorFault fault);

 private:
  void resetMotionStates();
  ChassisStepOutput buildCoastOutput(const char* eventMsg) const;

  ChassisConfig cfg_;
  float wheelCircumferenceM_ = 0.0f;
  float kinematicL_          = 0.0f;
  uint8_t windowLen_         = 8;

  float   rampVx_ = 0.0f;
  float   rampVy_ = 0.0f;
  float   rampWz_ = 0.0f;
  float   pidIntegral_[4]      = {0, 0, 0, 0};
  int     highStallCounter_[4] = {0, 0, 0, 0};
  int     lowStallCounter_[4]  = {0, 0, 0, 0};
  int     polarityCounter_[4]  = {0, 0, 0, 0};
  int8_t  activeWheelDir_[4]   = {0, 0, 0, 0};
  uint8_t reversalHoldCnt_[4]  = {0, 0, 0, 0};

  int32_t tickWindow_[4][kMaxStallWindow] = {};
  uint8_t winHead_ = 0;

  MotorFault activeFault_       = MOTOR_FAULT_NONE;
  bool       isArmed_           = false;
  uint32_t   lastSeenNeutralSeq_ = 0;
  uint8_t    freshNeutralCount_ = 0;

  float filteredVbat_        = 0.0f;
  bool  vbatInitialized_     = false;
  int   lowVoltCounter_      = 0;
  int   sensorFaultCounter_  = 0;
  bool  regenOvervoltActive_ = false;
  bool  prevHardWatchdog_    = false;
  bool  prevSoftWatchdog_    = false;
};
