#include "peripherals.h"
#include "config.h"
#include <esp_wifi.h>

static bool lightState = false;
static bool lightInitialized = false;

static void applyHeadlightHardware(bool on) {
#if PIN_ONBOARD_RGB >= 0
  uint8_t level = on ? 180 : 0;
  rgbLedWrite(PIN_ONBOARD_RGB, level, level, level);
#endif
#if PIN_HEADLIGHT >= 0
  digitalWrite(PIN_HEADLIGHT, on ? HIGH : LOW);
#endif
}

void headlightInit() {
#if PIN_HEADLIGHT >= 0
  pinMode(PIN_HEADLIGHT, OUTPUT);
#endif
  lightState = false;
  lightInitialized = true;
  applyHeadlightHardware(false);
}

void headlightSet(bool on) {
  if (lightInitialized && lightState == on) {
    return;  // 状态未变，避免高频反复触发 RMT 驱动
  }
  lightState = on;
  lightInitialized = true;
  applyHeadlightHardware(on);
}

bool headlightIsOn() { return lightState; }

void batteryInit() {
#if PIN_VBAT_ADC >= 0
  analogReadResolution(12);
  analogSetPinAttenuation(PIN_VBAT_ADC, ADC_11db);
#endif
}

float batteryReadVoltage() {
#if PIN_VBAT_ADC < 0
  return 0.00f;
#else
  uint32_t mvSum = 0;
  for (int i = 0; i < 4; ++i) {
    mvSum += analogReadMilliVolts(PIN_VBAT_ADC);
  }
  float adcVolts = (mvSum / 4.0f) / 1000.0f;
  return adcVolts * VBAT_DIVIDER_RATIO;
#endif
}

int wifiGetClientRssi() {
  wifi_sta_list_t staList;
  memset(&staList, 0, sizeof(staList));
  if (esp_wifi_ap_get_sta_list(&staList) == ESP_OK && staList.num > 0) {
    return (int)staList.sta[0].rssi;
  }
  return 0;
}
