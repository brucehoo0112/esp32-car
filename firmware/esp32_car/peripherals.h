#pragma once
#include <Arduino.h>

enum SafetyAlertLevel : uint8_t {
  ALERT_NONE = 0,
  ALERT_LOW_VOLT_WARN,
  ALERT_STALL_FAULT,
  ALERT_LOW_VOLT_CUTOFF,
  ALERT_SENSOR_OR_POWER_FAULT,
  ALERT_ESTOP_LOCKED
};

void headlightInit();
void headlightSet(bool on);
bool headlightIsOn();

void buzzerInit();
// 线程安全非阻塞短提示（默认 60ms，仅在 ALERT_NONE 时输出，绝不覆盖安全告警声）
void buzzerNotifyShortPip(uint16_t durationMs = 60);
void peripheralsUpdateSafetyAlert(SafetyAlertLevel level, uint32_t tick50Hz);

void batteryInit();
float batterySampleRawVoltage();
void batterySetFilteredVoltage(float v);
float batteryReadVoltage();

int wifiGetClientRssi();
