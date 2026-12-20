#include "peripherals.h"
#include "config.h"
#include <esp_wifi.h>
#include <esp_arduino_version.h>

static volatile bool g_lightState = false;
static uint8_t lastRgbR = 255, lastRgbG = 255, lastRgbB = 255;
static bool lastBuzzerOn = false;

static portMUX_TYPE g_vbatMux = portMUX_INITIALIZER_UNLOCKED;
static float g_filteredVbat = 0.0f;
static portMUX_TYPE g_pipMux = portMUX_INITIALIZER_UNLOCKED;
static bool g_pipActive = false;
static uint32_t g_pipUntilMs = 0;

static void writeRgbIfChanged(uint8_t r, uint8_t g, uint8_t b) {
#if PIN_ONBOARD_RGB >= 0
  if (r == lastRgbR && g == lastRgbG && b == lastRgbB) return;
  lastRgbR = r;
  lastRgbG = g;
  lastRgbB = b;
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  rgbLedWrite(PIN_ONBOARD_RGB, r, g, b);
#else
  neopixelWrite(PIN_ONBOARD_RGB, r, g, b);
#endif
#else
  (void)r;
  (void)g;
  (void)b;
#endif
}

static void writeBuzzerIfChanged(bool on) {
#if PIN_BUZZER >= 0
  if (on == lastBuzzerOn) return;
  lastBuzzerOn = on;
  digitalWrite(PIN_BUZZER, on ? HIGH : LOW);
#else
  (void)on;
#endif
}

static void applyNormalHeadlight() {
  bool on = g_lightState;
  uint8_t level = on ? 180 : 0;
  writeRgbIfChanged(level, level, level);
#if PIN_HEADLIGHT >= 0
  digitalWrite(PIN_HEADLIGHT, on ? HIGH : LOW);
#endif
}

void headlightInit() {
#if PIN_HEADLIGHT >= 0
  digitalWrite(PIN_HEADLIGHT, LOW);
  pinMode(PIN_HEADLIGHT, OUTPUT);
#endif
  g_lightState = false;
  applyNormalHeadlight();
}

void headlightSet(bool on) {
  g_lightState = on;
#if PIN_HEADLIGHT >= 0
  digitalWrite(PIN_HEADLIGHT, on ? HIGH : LOW);
#endif
}

bool headlightIsOn() {
  return g_lightState;
}

void buzzerInit() {
#if PIN_BUZZER >= 0
  digitalWrite(PIN_BUZZER, LOW);
  pinMode(PIN_BUZZER, OUTPUT);
  lastBuzzerOn = false;
#endif
}

void buzzerNotifyShortPip(uint16_t durationMs) {
  portENTER_CRITICAL(&g_pipMux);
  g_pipUntilMs = millis() + durationMs;
  g_pipActive = true;
  portEXIT_CRITICAL(&g_pipMux);
}

void peripheralsUpdateSafetyAlert(SafetyAlertLevel level, uint32_t tick50Hz) {
  switch (level) {
    case ALERT_STALL_FAULT: {
      // 堵转/卡滞/极性故障: 红灯 + 蜂鸣器 5Hz 急促双闪鸣响
      bool phase = ((tick50Hz / 5) % 2) == 0;
      writeRgbIfChanged(phase ? 220 : 0, 0, 0);
      writeBuzzerIfChanged(phase);
      break;
    }
    case ALERT_LOW_VOLT_CUTOFF: {
      // 欠压锁死: 紫红灯 + 蜂鸣器 ~2Hz 持续告警
      bool phase = ((tick50Hz / 12) % 2) == 0;
      writeRgbIfChanged(phase ? 200 : 0, 0, phase ? 140 : 0);
      writeBuzzerIfChanged(phase);
      break;
    }
    case ALERT_SENSOR_OR_POWER_FAULT: {
      // 采样断线或未接 12V 动力电: 琥珀黄灯慢闪，蜂鸣器仅每 3 秒短提示 1 声避免桌面吵闹
      bool ledPhase = ((tick50Hz / 25) % 2) == 0;
      bool shortPip = (tick50Hz % 150) < 4;
      writeRgbIfChanged(ledPhase ? 180 : 0, ledPhase ? 90 : 0, 0);
      writeBuzzerIfChanged(shortPip);
      break;
    }
    case ALERT_ESTOP_LOCKED: {
      // 急停严格锁存: 绯红灯慢闪，蜂鸣器每 3 秒短提示 1 声
      bool ledPhase = ((tick50Hz / 15) % 2) == 0;
      bool shortPip = (tick50Hz % 150) < 4;
      writeRgbIfChanged(ledPhase ? 220 : 40, 0, 0);
      writeBuzzerIfChanged(shortPip);
      break;
    }
    case ALERT_LOW_VOLT_WARN: {
      // 低电量预警: 每 2 秒短鸣一次并闪橙光
      bool beep = (tick50Hz % 100) < 8;
      writeBuzzerIfChanged(beep);
      if (beep) {
        writeRgbIfChanged(200, 110, 0);
      } else {
        applyNormalHeadlight();
      }
      break;
    }
    case ALERT_NONE:
    default: {
      bool pipOn = false;
      portENTER_CRITICAL(&g_pipMux);
      if (g_pipActive) {
        if ((int32_t)(g_pipUntilMs - millis()) > 0) {
          pipOn = true;
        } else {
          g_pipActive = false;
        }
      }
      portEXIT_CRITICAL(&g_pipMux);
      writeBuzzerIfChanged(pipOn);
      applyNormalHeadlight();
      break;
    }
  }
}

void batteryInit() {
#if PIN_VBAT_ADC >= 0
  analogReadResolution(12);
  analogSetPinAttenuation(PIN_VBAT_ADC, ADC_11db);
#endif
}

float batterySampleRawVoltage() {
#if PIN_VBAT_ADC < 0
  return 0.00f;
#else
  uint32_t mvSum = 0;
  for (int i = 0; i < 4; ++i) {
    mvSum += analogReadMilliVolts(PIN_VBAT_ADC);
  }
  return ((mvSum / 4.0f) / 1000.0f) * VBAT_DIVIDER_RATIO;
#endif
}

void batterySetFilteredVoltage(float v) {
  portENTER_CRITICAL(&g_vbatMux);
  g_filteredVbat = v;
  portEXIT_CRITICAL(&g_vbatMux);
}

float batteryReadVoltage() {
#if PIN_VBAT_ADC < 0
  return 0.00f;
#else
  portENTER_CRITICAL(&g_vbatMux);
  float v = g_filteredVbat;
  portEXIT_CRITICAL(&g_vbatMux);
  return v;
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
