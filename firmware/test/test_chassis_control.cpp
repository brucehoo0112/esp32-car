#include "../esp32_car/chassis_control.h"
#include "../esp32_car/yahboom_protocol.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

int g_passed = 0;
int g_failed = 0;

#define EXPECT_TRUE(cond)                                                     \
  do {                                                                        \
    if (!(cond)) {                                                            \
      std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);    \
      g_failed++;                                                             \
      return;                                                                 \
    }                                                                         \
  } while (0)

#define EXPECT_EQ(a, b) EXPECT_TRUE((a) == (b))
#define EXPECT_NEAR(a, b, eps) EXPECT_TRUE(std::fabs((a) - (b)) <= (eps))

ChassisConfig defaultCfg() {
  ChassisConfig cfg;
  cfg.benchMode = false;
  cfg.openLoopCalibMode = false;
  return cfg;
}

void armChassis(ChassisControl& ctrl, uint32_t& nowMs, uint32_t& neutralSeq, float vbat = 11.8f) {
  for (int i = 0; i < 5; ++i) {
    nowMs += 20;
    neutralSeq++;
    ChassisInput in;
    in.nowMs = nowMs;
    in.lastCmdMs = nowMs;
    in.hasEverGotCmd = true;
    in.rawVbat = vbat;
    in.neutralSeq = neutralSeq;
    ctrl.step(in);
  }
}

void test_arming_handshake_and_neutral_requirement() {
  ChassisControl ctrl(defaultCfg());
  uint32_t nowMs = 100;
  uint32_t neutralSeq = 0;

  // 带杆连接 10 帧，绝不解锁
  for (int i = 0; i < 10; ++i) {
    nowMs += 20;
    ChassisInput in;
    in.nowMs = nowMs;
    in.lastCmdMs = nowMs;
    in.hasEverGotCmd = true;
    in.rawVbat = 11.8f;
    in.cmdVx = 0.30f;
    auto out = ctrl.step(in);
    EXPECT_TRUE(!out.armed);
    EXPECT_EQ(out.wheel[0].mode, WHEEL_MODE_COAST);
  }

  // 连续 4 帧回中仍未解锁，第 5 帧解锁
  for (int i = 0; i < 5; ++i) {
    nowMs += 20;
    neutralSeq++;
    ChassisInput in;
    in.nowMs = nowMs;
    in.lastCmdMs = nowMs;
    in.hasEverGotCmd = true;
    in.rawVbat = 11.8f;
    in.neutralSeq = neutralSeq;
    auto out = ctrl.step(in);
    if (i < 4) {
      EXPECT_TRUE(!out.armed);
    } else {
      EXPECT_TRUE(out.armed);
    }
  }
  g_passed++;
}

void test_estop_strict_latch_and_manual_reset() {
  ChassisControl ctrl(defaultCfg());
  uint32_t nowMs = 100, neutralSeq = 0;
  armChassis(ctrl, nowMs, neutralSeq);

  // 触发亚毫秒急停锁存
  auto estopOut = ctrl.triggerImmediateEstop();
  EXPECT_EQ(estopOut.fault, MOTOR_FAULT_ESTOP);
  EXPECT_TRUE(!estopOut.armed);
  EXPECT_EQ(estopOut.alertLevel, CHASSIS_ALERT_ESTOP_LOCKED);
  for (int i = 0; i < 4; ++i) EXPECT_EQ(estopOut.wheel[i].mode, WHEEL_MODE_COAST);

  // 连续发 10 帧 C:0 回中帧，绝不能自动恢复 ARMED
  for (int i = 0; i < 10; ++i) {
    nowMs += 20;
    neutralSeq++;
    ChassisInput in;
    in.nowMs = nowMs;
    in.lastCmdMs = nowMs;
    in.hasEverGotCmd = true;
    in.rawVbat = 11.8f;
    in.neutralSeq = neutralSeq;
    auto out = ctrl.step(in);
    EXPECT_EQ(out.fault, MOTOR_FAULT_ESTOP);
    EXPECT_TRUE(!out.armed);
  }

  // 发手动复位 R -> 清故障退回 DISARMED（仍未直接 ARMED）
  nowMs += 20;
  ChassisInput resetIn;
  resetIn.nowMs = nowMs;
  resetIn.lastCmdMs = nowMs;
  resetIn.hasEverGotCmd = true;
  resetIn.rawVbat = 11.8f;
  resetIn.neutralSeq = neutralSeq;
  resetIn.manualResetReq = true;
  auto afterReset = ctrl.step(resetIn);
  EXPECT_EQ(afterReset.fault, MOTOR_FAULT_NONE);
  EXPECT_TRUE(!afterReset.armed);

  // 再收 5 帧回中才恢复 ARMED
  armChassis(ctrl, nowMs, neutralSeq);
  nowMs += 20;
  ChassisInput checkIn;
  checkIn.nowMs = nowMs;
  checkIn.lastCmdMs = nowMs;
  checkIn.hasEverGotCmd = true;
  checkIn.rawVbat = 11.8f;
  checkIn.neutralSeq = neutralSeq;
  auto armedOut = ctrl.step(checkIn);
  EXPECT_TRUE(armedOut.armed);
  g_passed++;
}

void test_two_stage_watchdog_and_millis_wraparound() {
  ChassisControl ctrl(defaultCfg());
  uint32_t nowMs = 0xFFFFFF80u;  // 靠近 uint32_t 溢出边界
  uint32_t neutralSeq = 0;
  armChassis(ctrl, nowMs, neutralSeq);

  // 竞态场景: lastCmdMs 比 nowMs 大 1ms（有符号差值应按 0 处理，绝不下溢）
  ChassisInput raceIn;
  raceIn.nowMs = nowMs;
  raceIn.lastCmdMs = nowMs + 1u;
  raceIn.hasEverGotCmd = true;
  raceIn.rawVbat = 11.8f;
  raceIn.cmdVx = 0.25f;
  auto raceOut = ctrl.step(raceIn);
  EXPECT_TRUE(raceOut.armed);
  EXPECT_TRUE(!raceOut.softWatchdogActive);
  EXPECT_TRUE(!raceOut.hardWatchdogTripped);

  // 400ms 失联（跨越 uint32_t 溢出）-> 软超时，保持 ARMED 且速度归零刹停
  uint32_t lastCmd = nowMs;
  ChassisInput softIn;
  softIn.nowMs = lastCmd + 400u;
  softIn.lastCmdMs = lastCmd;
  softIn.hasEverGotCmd = true;
  softIn.rawVbat = 11.8f;
  softIn.cmdVx = 0.50f;
  auto softOut = ctrl.step(softIn);
  EXPECT_TRUE(softOut.armed);
  EXPECT_TRUE(softOut.softWatchdogActive);
  EXPECT_TRUE(!softOut.hardWatchdogTripped);

  // 1050ms 失联 -> 硬超时，彻底断电并退回 DISARMED
  ChassisInput hardIn;
  hardIn.nowMs = lastCmd + 1050u;
  hardIn.lastCmdMs = lastCmd;
  hardIn.hasEverGotCmd = true;
  hardIn.rawVbat = 11.8f;
  hardIn.cmdVx = 0.50f;
  auto hardOut = ctrl.step(hardIn);
  EXPECT_TRUE(!hardOut.armed);
  EXPECT_TRUE(hardOut.hardWatchdogTripped);
  for (int i = 0; i < 4; ++i) EXPECT_EQ(hardOut.wheel[i].mode, WHEEL_MODE_COAST);
  g_passed++;
}

void test_vbat_sensor_upper_and_lower_open_circuit() {
  // 1) 下臂 10kΩ 开路 -> 读满量程 ~34V > 14.5V，连续 200ms (10 拍) 锁故障码 6
  {
    ChassisControl ctrl(defaultCfg());
    uint32_t nowMs = 100, neutralSeq = 0;
    armChassis(ctrl, nowMs, neutralSeq, 11.8f);

    ChassisStepOutput out;
    for (int i = 0; i < 30; ++i) {
      nowMs += 20;
      ChassisInput in;
      in.nowMs = nowMs;
      in.lastCmdMs = nowMs;
      in.hasEverGotCmd = true;
      in.rawVbat = 34.0f;  // 下臂开路满量程
      out = ctrl.step(in);
      if (out.fault == MOTOR_FAULT_VBAT_SENSOR) break;
    }
    EXPECT_EQ(out.fault, MOTOR_FAULT_VBAT_SENSOR);
    EXPECT_TRUE(!out.armed);

    // 电压仍超上限时复位必须被拒绝
    nowMs += 20;
    ChassisInput rst;
    rst.nowMs = nowMs;
    rst.lastCmdMs = nowMs;
    rst.hasEverGotCmd = true;
    rst.rawVbat = 34.0f;
    rst.manualResetReq = true;
    auto rstOut = ctrl.step(rst);
    EXPECT_EQ(rstOut.fault, MOTOR_FAULT_VBAT_SENSOR);
  }

  // 2) 上臂 100kΩ 断线 -> 0V < 6.5V，锁故障码 6
  {
    ChassisControl ctrl(defaultCfg());
    uint32_t nowMs = 100;
    ChassisStepOutput out;
    for (int i = 0; i < 12; ++i) {
      nowMs += 20;
      ChassisInput in;
      in.nowMs = nowMs;
      in.lastCmdMs = nowMs;
      in.hasEverGotCmd = true;
      in.rawVbat = 0.0f;
      out = ctrl.step(in);
    }
    EXPECT_EQ(out.fault, MOTOR_FAULT_VBAT_SENSOR);
  }
  g_passed++;
}

void test_low_voltage_cutoff_no_auto_recovery() {
  ChassisControl ctrl(defaultCfg());
  uint32_t nowMs = 100, neutralSeq = 0;
  armChassis(ctrl, nowMs, neutralSeq, 10.6f);

  ChassisStepOutput out;
  for (int i = 0; i < 55; ++i) {
    nowMs += 20;
    ChassisInput in;
    in.nowMs = nowMs;
    in.lastCmdMs = nowMs;
    in.hasEverGotCmd = true;
    in.rawVbat = 10.3f;
    out = ctrl.step(in);
  }
  EXPECT_EQ(out.fault, MOTOR_FAULT_LOW_VOLT);
  EXPECT_TRUE(!out.armed);

  // 卸载回弹至 11.5V，连续 30 拍绝不自动清除故障
  for (int i = 0; i < 30; ++i) {
    nowMs += 20;
    neutralSeq++;
    ChassisInput in;
    in.nowMs = nowMs;
    in.lastCmdMs = nowMs;
    in.hasEverGotCmd = true;
    in.rawVbat = 11.5f;
    in.neutralSeq = neutralSeq;
    out = ctrl.step(in);
  }
  EXPECT_EQ(out.fault, MOTOR_FAULT_LOW_VOLT);
  EXPECT_TRUE(!out.armed);

  // 电压达标后手动复位 R 清除故障
  nowMs += 20;
  ChassisInput rst;
  rst.nowMs = nowMs;
  rst.lastCmdMs = nowMs;
  rst.hasEverGotCmd = true;
  rst.rawVbat = 11.5f;
  rst.manualResetReq = true;
  out = ctrl.step(rst);
  EXPECT_EQ(out.fault, MOTOR_FAULT_NONE);
  g_passed++;
}

void test_regen_overvoltage_coasting_guard() {
  ChassisControl ctrl(defaultCfg());
  uint32_t nowMs = 100, neutralSeq = 0;
  armChassis(ctrl, nowMs, neutralSeq, 12.4f);

  // 先建立正向行驶
  for (int i = 0; i < 15; ++i) {
    nowMs += 20;
    ChassisInput in;
    in.nowMs = nowMs;
    in.lastCmdMs = nowMs;
    in.hasEverGotCmd = true;
    in.rawVbat = 12.4f;
    in.cmdVx = 0.50f;
    for (int w = 0; w < 4; ++w) in.encDelta[w] = 40;
    ctrl.step(in);
  }

  // 急反转且母线瞬态抬升至 13.8V (>13.6V) -> 必须高阻滑行而非主动回灌制动
  nowMs += 20;
  ChassisInput ovIn;
  ovIn.nowMs = nowMs;
  ovIn.lastCmdMs = nowMs;
  ovIn.hasEverGotCmd = true;
  ovIn.rawVbat = 13.8f;
  ovIn.cmdVx = -0.50f;
  for (int w = 0; w < 4; ++w) ovIn.encDelta[w] = 40;
  auto ovOut = ctrl.step(ovIn);
  EXPECT_TRUE(ovOut.regenOvervoltActive);
  EXPECT_EQ(ovOut.fault, MOTOR_FAULT_NONE);
  for (int w = 0; w < 4; ++w) {
    EXPECT_EQ(ovOut.wheel[w].mode, WHEEL_MODE_COAST);
  }
  g_passed++;
}

void test_relative_stall_high_low_and_crawl_immunity() {
  // 1) 微速目标 0.03 m/s (< 0.05 m/s) 即使 0 ticks 也不应误报低占空比卡滞
  {
    ChassisControl ctrl(defaultCfg());
    uint32_t nowMs = 100, neutralSeq = 0;
    armChassis(ctrl, nowMs, neutralSeq);
    ChassisStepOutput out;
    for (int i = 0; i < 80; ++i) {
      nowMs += 20;
      ChassisInput in;
      in.nowMs = nowMs;
      in.lastCmdMs = nowMs;
      in.hasEverGotCmd = true;
      in.rawVbat = 11.8f;
      in.cmdVx = 0.03f;
      out = ctrl.step(in);
    }
    EXPECT_EQ(out.fault, MOTOR_FAULT_NONE);
  }

  // 2) 高占空比堵转（编码器为 0，目标 0.50 m/s）应在 500ms 左右锁存 STALL
  {
    ChassisControl ctrl(defaultCfg());
    uint32_t nowMs = 100, neutralSeq = 0;
    armChassis(ctrl, nowMs, neutralSeq);
    ChassisStepOutput out;
    int tripStep = -1;
    for (int i = 0; i < 60; ++i) {
      nowMs += 20;
      ChassisInput in;
      in.nowMs = nowMs;
      in.lastCmdMs = nowMs;
      in.hasEverGotCmd = true;
      in.rawVbat = 11.8f;
      in.cmdVx = 0.50f;
      out = ctrl.step(in);
      if (out.fault != MOTOR_FAULT_NONE) {
        tripStep = i;
        break;
      }
    }
    EXPECT_TRUE(tripStep > 0 && tripStep < 55);
    EXPECT_TRUE(out.fault >= MOTOR_FAULT_STALL_FL && out.fault <= MOTOR_FAULT_STALL_RR);
  }

  // 3) 极性反接正反馈反转（起转后编码器高速负转）应在 160ms 内锁存
  {
    ChassisControl ctrl(defaultCfg());
    uint32_t nowMs = 100, neutralSeq = 0;
    armChassis(ctrl, nowMs, neutralSeq);
    ChassisStepOutput out;
    for (int i = 0; i < 30; ++i) {
      nowMs += 20;
      ChassisInput in;
      in.nowMs = nowMs;
      in.lastCmdMs = nowMs;
      in.hasEverGotCmd = true;
      in.rawVbat = 11.8f;
      in.cmdVx = 0.50f;
      // 第 1~2 拍静止起转建立方向，随后极性接反导致编码器读出负向高速
      int32_t fb = (i < 2) ? 0 : -50;
      for (int w = 0; w < 4; ++w) in.encDelta[w] = fb;
      out = ctrl.step(in);
      if (out.fault != MOTOR_FAULT_NONE) break;
    }
    EXPECT_TRUE(out.fault >= MOTOR_FAULT_STALL_FL && out.fault <= MOTOR_FAULT_STALL_RR);
  }
  g_passed++;
}

void test_reversal_interlock_60ms_brake() {
  ChassisControl ctrl(defaultCfg());
  uint32_t nowMs = 100, neutralSeq = 0;
  armChassis(ctrl, nowMs, neutralSeq);

  // 建立正转
  for (int i = 0; i < 15; ++i) {
    nowMs += 20;
    ChassisInput in;
    in.nowMs = nowMs;
    in.lastCmdMs = nowMs;
    in.hasEverGotCmd = true;
    in.rawVbat = 11.8f;
    in.cmdVx = 0.40f;
    for (int w = 0; w < 4; ++w) in.encDelta[w] = 35;
    ctrl.step(in);
  }

  // 突然反转目标（车体因惯性保持正转）-> 过零后必须进入至少 3 周期 (60ms) 慢衰减内阻制动
  int brakeCycles = 0;
  for (int i = 0; i < 25; ++i) {
    nowMs += 20;
    ChassisInput in;
    in.nowMs = nowMs;
    in.lastCmdMs = nowMs;
    in.hasEverGotCmd = true;
    in.rawVbat = 11.8f;
    in.cmdVx = -0.40f;
    // 过零前保持正向惯性速度 (>0.08 m/s)，随后在制动中降为 0
    int32_t decelTick = (i < 11) ? 20 : 0;
    for (int w = 0; w < 4; ++w) in.encDelta[w] = decelTick;
    auto out = ctrl.step(in);
    if (out.wheel[0].mode == WHEEL_MODE_BRAKE_SLOW_DECAY) {
      brakeCycles++;
    }
  }
  EXPECT_TRUE(brakeCycles >= 3);
  g_passed++;
}

void test_mecanum_orbit_ratio_and_reverse_steering_blend() {
  ChassisControl ctrl(defaultCfg());
  float vx = 0, vy = 0, wz = 0;
  bool neutral = false;

  // 左环绕后排/前排轮速比约为 1.80
  ctrl.mapJoystick(0, 0, 0, false, MACRO_ORBIT_LEFT, vx, vy, wz, neutral);
  EXPECT_TRUE(!neutral);
  float L = (0.125f * 0.5f) + (0.190f * 0.5f);
  float wFL = std::fabs(vx - vy - wz * L);
  float wRL = std::fabs(vx + vy - wz * L);
  EXPECT_NEAR(wRL / wFL, 1.80f, 0.05f);

  // 倒车转向平滑过渡：thr=0 时右打 str=100 -> wz < 0；thr=-10 左右接近 0；thr=-30 -> wz > 0
  float vx0, vy0, wz0, vxMid, vyMid, wzMid, vxRev, vyRev, wzRev;
  ctrl.mapJoystick(0, 100, 0, true, MACRO_NONE, vx0, vy0, wz0, neutral);
  ctrl.mapJoystick(-17, 100, 0, true, MACRO_NONE, vxMid, vyMid, wzMid, neutral);
  ctrl.mapJoystick(-40, 100, 0, true, MACRO_NONE, vxRev, vyRev, wzRev, neutral);
  EXPECT_TRUE(wz0 < -2.0f);
  EXPECT_TRUE(std::fabs(wzMid) < 0.3f);  // 重映射后 thr≈-10，处于平滑过零中点
  EXPECT_TRUE(wzRev > 2.0f);
  g_passed++;
}

void test_bench_mode_bypasses_vbat_fault() {
  ChassisConfig cfg = defaultCfg();
  cfg.benchMode = true;
  ChassisControl ctrl(cfg);

  uint32_t nowMs = 100, neutralSeq = 0;
  armChassis(ctrl, nowMs, neutralSeq, 0.0f);

  ChassisStepOutput out;
  for (int i = 0; i < 20; ++i) {
    nowMs += 20;
    ChassisInput in;
    in.nowMs = nowMs;
    in.lastCmdMs = nowMs;
    in.hasEverGotCmd = true;
    in.rawVbat = 0.0f;
    out = ctrl.step(in);
  }
  EXPECT_TRUE(out.benchMode);
  EXPECT_EQ(out.fault, MOTOR_FAULT_NONE);
  EXPECT_TRUE(out.armed);
  g_passed++;
}

void test_yahboom_pwm_format_and_bench_lock() {
  WheelCommand w[4];
  w[0].mode = WHEEL_MODE_DRIVE_SLOW_DECAY; w[0].dutyNorm = 0.50f;   // 1800
  w[1].mode = WHEEL_MODE_DRIVE_SLOW_DECAY; w[1].dutyNorm = 0.90f;   // 限幅至 0.68 -> 2448, 且 dir=-1 -> -2448
  w[2].mode = WHEEL_MODE_DRIVE_SLOW_DECAY; w[2].dutyNorm = 0.01f;   // 36 < 56 静区 -> 0
  w[3].mode = WHEEL_MODE_BRAKE_SLOW_DECAY; w[3].dutyNorm = 0.50f;   // 制动/滑行 -> 0

  int8_t dir[4] = {1, -1, 1, 1};
  char buf[64];
  yahboomFormatPwmCommand(w, dir, 0.68f, false, buf, sizeof(buf));
  EXPECT_TRUE(std::strcmp(buf, "$pwm:1800,-2448,0,0#") == 0);

  // BENCH 模式物理锁死全 0
  yahboomFormatPwmCommand(w, dir, 0.68f, true, buf, sizeof(buf));
  EXPECT_TRUE(std::strcmp(buf, "$pwm:0,0,0,0#") == 0);

  // 窄拐点软斜坡死区映射: deadzonePwm = 1200, dKnee = 0.045f, floor = 0.72*dz, pwmSafeLimit = 0.78f (maxPwm = 2808)
  WheelCommand wd[4];
  wd[0].mode = WHEEL_MODE_DRIVE_SLOW_DECAY; wd[0].dutyNorm = 0.01f;  // 静区归零
  wd[1].mode = WHEEL_MODE_DRIVE_SLOW_DECAY; wd[1].dutyNorm = 0.20f;  // 1200 + (0.155/0.735)*1608 = 1539
  wd[2].mode = WHEEL_MODE_DRIVE_SLOW_DECAY; wd[2].dutyNorm = 0.90f;  // 限幅至 0.78 -> 2808
  wd[3].mode = WHEEL_MODE_BRAKE_SLOW_DECAY; wd[3].dutyNorm = 0.50f;  // 制动/滑行 -> 0
  int8_t dirDz[4] = {1, 1, -1, 1};
  yahboomFormatPwmCommand(wd, dirDz, 0.78f, false, buf, sizeof(buf), 1200);
  EXPECT_TRUE(std::strcmp(buf, "$pwm:0,1539,-2808,0#") == 0);

  yahboomFormatPwmCommand(wd, dirDz, 0.78f, true, buf, sizeof(buf), 1200);
  EXPECT_TRUE(std::strcmp(buf, "$pwm:0,0,0,0#") == 0);

  yahboomFormatStopCommand(buf, sizeof(buf));
  EXPECT_TRUE(std::strcmp(buf, "$pwm:0,0,0,0#") == 0);

  yahboomFormatUploadMtepCommand(buf, sizeof(buf));
  EXPECT_TRUE(std::strcmp(buf, "$upload:0,1,0#") == 0);

  yahboomFormatUploadMallCommand(buf, sizeof(buf));
  EXPECT_TRUE(std::strcmp(buf, "$upload:1,0,0#") == 0);

  // 逐轮独立死区补偿验证
  WheelCommand wp[4];
  for (int i = 0; i < 4; ++i) {
    wp[i].mode = WHEEL_MODE_DRIVE_SLOW_DECAY;
    wp[i].dutyNorm = 0.39f;  // 0.39 / 0.78 = 0.50
  }
  const int8_t dirAll[4] = {1, 1, 1, 1};
  const int32_t dzAll[4] = {1300, 1450, 1360, 1220};
  int32_t outPwm[4] = {};
  yahboomFormatPwmCommandPerWheel(wp, dirAll, 0.78f, false, buf, sizeof(buf), dzAll, outPwm);
  // maxPwm=2808, frac=(0.39-0.045)/(0.78-0.045)=0.345/0.735: FL=2008, FR=2087, RL=2040, RR=1965
  EXPECT_EQ(outPwm[0], 2008);
  EXPECT_EQ(outPwm[1], 2087);
  EXPECT_EQ(outPwm[2], 2040);
  EXPECT_EQ(outPwm[3], 1965);
  g_passed++;
}

void test_yahboom_mtep_stream_parser() {
  YahboomMtepParser parser;
  int32_t d[4] = {0, 0, 0, 0};

  // 含垃圾前缀 + 非MTEP帧 + 分片 + 粘包两帧 + 超长垃圾恢复
  const char* stream =
      "noise$Battery:11.84V#$MTEP:12,-5,0,33#"
      "$MTEP:100,200,-300,400#$MTEP:-1,-2,-3,-4#";
  int parsedFrames = 0;
  int32_t sum[4] = {0, 0, 0, 0};
  for (size_t i = 0; stream[i] != '\0'; ++i) {
    if (parser.feedByte((uint8_t)stream[i], d)) {
      parsedFrames++;
      for (int k = 0; k < 4; ++k) sum[k] += d[k];
    }
  }
  EXPECT_EQ(parsedFrames, 3);
  EXPECT_EQ(sum[0], 111);
  EXPECT_EQ(sum[1], 193);
  EXPECT_EQ(sum[2], -303);
  EXPECT_EQ(sum[3], 429);

  // 超长异常帧后应自动恢复解析下一帧
  for (int i = 0; i < 120; ++i) {
    EXPECT_TRUE(!parser.feedByte((uint8_t)(i == 0 ? '$' : 'A'), d));
  }
  const char* recovery = "$MTEP:5,6,7,8#";
  bool recovered = false;
  for (size_t i = 0; recovery[i] != '\0'; ++i) {
    if (parser.feedByte((uint8_t)recovery[i], d)) recovered = true;
  }
  EXPECT_TRUE(recovered);
  EXPECT_EQ(d[0], 5);
  EXPECT_EQ(d[3], 8);
  g_passed++;
}

void test_hard_braking_no_polarity_false_alarm() {
  ChassisConfig cfg = defaultCfg();
  ChassisControl ctrl(cfg);

  // 回中解锁
  ChassisInput in;
  in.rawVbat = 11.8f;
  in.hasEverGotCmd = true;
  for (int i = 1; i <= 5; ++i) {
    in.nowMs = i * 20;
    in.lastCmdMs = in.nowMs;
    in.neutralSeq = i;
    ctrl.step(in);
  }

  // 先建立正向速度 (-0.6 m/s)
  for (int i = 6; i <= 35; ++i) {
    in.nowMs = i * 20;
    in.lastCmdMs = in.nowMs;
    in.cmdVx = -0.60f;
    for (int k = 0; k < 4; ++k) in.encDelta[k] = -60;
    ctrl.step(in);
  }

  // 急刹：目标快速收敛到接近 0，而轮子仍保持高速负转（触发反向制动力矩）
  // 期望：绝不误触发 polarityCounter_ / fault
  ChassisStepOutput last;
  for (int i = 36; i <= 50; ++i) {
    in.nowMs = i * 20;
    in.lastCmdMs = in.nowMs;
    in.cmdVx = -0.02f;
    for (int k = 0; k < 4; ++k) in.encDelta[k] = -40;
    last = ctrl.step(in);
    EXPECT_EQ(last.fault, MOTOR_FAULT_NONE);
  }
  EXPECT_TRUE(last.maxStallPct == 0);
  g_passed++;
}

void test_yahboom_soft_deadzone_ramp() {
  const int8_t dirAll[4] = {1, 1, 1, 1};
  const int32_t dzR5[4] = {1300, 1610, 1520, 1150};
  int32_t outPwm[4] = {};
  WheelCommand w[4];
  char buf[64];

  // 1. 刚过静区阈值时从 0.72*dz 基底附近平滑起步（既不卡死在低端无效区，也不直接硬跳到 dz）
  for (int i = 0; i < 4; ++i) {
    w[i].mode = WHEEL_MODE_DRIVE_SLOW_DECAY;
    w[i].dutyNorm = 0.016f;
  }
  yahboomFormatPwmCommandPerWheel(w, dirAll, 0.78f, false, buf, sizeof(buf), dzR5, outPwm);
  EXPECT_TRUE(outPwm[0] >= 936 && outPwm[0] <= 965);

  // 2. 窄拐点 dKnee=0.045f 处严格等于逐轮死区
  for (int i = 0; i < 4; ++i) w[i].dutyNorm = 0.045f;
  yahboomFormatPwmCommandPerWheel(w, dirAll, 0.78f, false, buf, sizeof(buf), dzR5, outPwm);
  EXPECT_EQ(outPwm[0], 1300);
  EXPECT_EQ(outPwm[1], 1610);
  EXPECT_EQ(outPwm[2], 1520);
  EXPECT_EQ(outPwm[3], 1150);

  // 3. 全程严格单调递增并在 limit=0.78f 处到达 maxPwm=2808
  const float duties[] = {0.015f, 0.02f, 0.03f, 0.045f, 0.08f, 0.12f, 0.35f, 0.78f};
  int32_t prev = -1;
  for (float d : duties) {
    for (int i = 0; i < 4; ++i) w[i].dutyNorm = d;
    yahboomFormatPwmCommandPerWheel(w, dirAll, 0.78f, false, buf, sizeof(buf), dzR5, outPwm);
    EXPECT_TRUE(outPwm[0] > prev);
    prev = outPwm[0];
  }
  EXPECT_EQ(outPwm[0], 2808);

  // 4. 正负反对称
  const float symDuties[] = {0.03f, 0.20f};
  for (float d : symDuties) {
    int32_t posPwm[4] = {}, negPwm[4] = {};
    for (int i = 0; i < 4; ++i) w[i].dutyNorm = d;
    yahboomFormatPwmCommandPerWheel(w, dirAll, 0.78f, false, buf, sizeof(buf), dzR5, posPwm);
    for (int i = 0; i < 4; ++i) w[i].dutyNorm = -d;
    yahboomFormatPwmCommandPerWheel(w, dirAll, 0.78f, false, buf, sizeof(buf), dzR5, negPwm);
    for (int i = 0; i < 4; ++i) EXPECT_EQ(negPwm[i], -posPwm[i]);
  }

  // 5. 极小 limit 退化边界不除零、不越界
  for (int i = 0; i < 4; ++i) w[i].dutyNorm = 0.02f;
  yahboomFormatPwmCommandPerWheel(w, dirAll, 0.02f, false, buf, sizeof(buf), dzR5, outPwm);
  const int32_t maxSmall = 72;  // round(0.02 * 3600)
  for (int i = 0; i < 4; ++i) EXPECT_TRUE(outPwm[i] >= 0 && outPwm[i] <= maxSmall);
  g_passed++;
}

}  // namespace

int main() {
  test_arming_handshake_and_neutral_requirement();
  test_estop_strict_latch_and_manual_reset();
  test_two_stage_watchdog_and_millis_wraparound();
  test_vbat_sensor_upper_and_lower_open_circuit();
  test_low_voltage_cutoff_no_auto_recovery();
  test_regen_overvoltage_coasting_guard();
  test_relative_stall_high_low_and_crawl_immunity();
  test_reversal_interlock_60ms_brake();
  test_mecanum_orbit_ratio_and_reverse_steering_blend();
  test_bench_mode_bypasses_vbat_fault();
  test_yahboom_pwm_format_and_bench_lock();
  test_yahboom_mtep_stream_parser();
  test_hard_braking_no_polarity_false_alarm();
  test_yahboom_soft_deadzone_ramp();

  std::printf("ChassisControl host tests: %d passed, %d failed\n", g_passed, g_failed);
  return (g_failed == 0) ? 0 : 1;
}
