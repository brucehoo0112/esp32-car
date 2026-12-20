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
void peripheralsUpdateSafetyAlert(SafetyAlertLevel level, uint32_t tick50Hz);

void batteryInit();
float batterySampleRawVoltage();
void batterySetFilteredVoltage(float v);
float batteryReadVoltage();

int wifiGetClientRssi();
