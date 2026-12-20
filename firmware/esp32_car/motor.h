#pragma once
#include <Arduino.h>
#include "chassis_control.h"

struct MotorTelemetry {
  float      wheelRpm[4];         // FL, FR, RL, RR 实测转速 (RPM)
  int        wheelPwmPct[4];      // FL, FR, RL, RR 输出占空比 (-100 ~ +100)
  float      batteryVolt;
  bool       lowVoltWarn;
  bool       softWatchdogActive;  // 300ms 软超时减速保持中
  bool       watchdogTripped;     // 1000ms 硬超时触发
  bool       armed;               // 是否已完成回中握手处于使能态
  bool       moving;
  bool       benchMode;           // BENCH_USB_NO_BATTERY_MODE 是否启用
  MotorFault fault;
};

void motorInit();

// 显式急停锁止（仅通知控制任务亚毫秒内切断输出并锁存 MOTOR_FAULT_ESTOP）
void motorEmergencyDisarm();

// 新版 3-DOF + 宏指令入口（每次调用携带新鲜控制帧序号用于回中解锁握手）
void motorDriveMecanum(int throttle, int steering, int strafe, bool turboMode, uint8_t macro);

// 透传辅助遥测元数据（车灯开关与 Wi-Fi RSSI）供黑匣子记录
void motorSetTelemetryAux(bool lightOn, int8_t wifiRssi);

// 物理速度入口（供后续串口 / 类脑导航 / ROS2 直接调用）
void motorSetVelocity(float vxMps, float vyMps, float wzRadps);

// 响应 App 手动「复位」按钮：仅在安全前提满足时清故障退回 DISARMED 待命态（不直接启动电机）
void motorRequestFaultReset();

bool motorIsMoving();
bool motorIsArmed();
bool motorIsStationary();
MotorFault motorGetFault();
const char* motorFaultToString(MotorFault fault);
void motorGetTelemetry(MotorTelemetry& out);
