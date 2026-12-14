#include <Arduino.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include "config.h"
#include "motor.h"
#include "peripherals.h"
#include "camera_stream.h"

static WiFiUDP udp;
static uint32_t lastUdpMs = 0;
static uint32_t lastLogMs = 0;
static bool lastLightLogged = false;
static int lastModeLogged = -1;

static bool parseCommandPacket(const char* buf, int& throttle, int& steering, int& light, int& speedMode) {
  int t = 0, s = 0, l = 0, m = 0;
  if (sscanf(buf, "C:%d,%d,%d,%d", &t, &s, &l, &m) != 4) {
    return false;
  }
  throttle = constrain(t, -100, 100);
  steering = constrain(s, -100, 100);
  light = (l != 0) ? 1 : 0;
  speedMode = (m != 0) ? 1 : 0;
  return true;
}

void setup() {
  Serial.begin(SERIAL_BAUD);
  delay(250);
  Serial.println("\n=== ESP32-S3-N16R8 FPV 机甲遥控固件启动 ===");
  Serial.printf("[系统] PSRAM=%s, FreePSRAM=%u bytes, FreeHeap=%u bytes\n",
                psramFound() ? "可用" : "不可用",
                (unsigned int)ESP.getFreePsram(),
                (unsigned int)ESP.getFreeHeap());

  motorInit();
  headlightInit();
  batteryInit();

  WiFi.mode(WIFI_AP);
  IPAddress apIp(AP_IP_ADDR);
  IPAddress apGw(AP_GW_ADDR);
  IPAddress apSubnet(AP_SUBNET_ADDR);
  WiFi.softAPConfig(apIp, apGw, apSubnet);
  WiFi.softAP(AP_SSID, AP_PASS, AP_CHANNEL, 0, AP_MAX_CONN);
  WiFi.setSleep(false);  // 关闭 Wi-Fi 省电休眠，消除 80~120ms 延迟尖峰

  Serial.printf("[WiFi] SoftAP: %s   密码: %s   IP: %s\n",
                AP_SSID, AP_PASS, WiFi.softAPIP().toString().c_str());

  if (udp.begin(UDP_PORT)) {
    Serial.printf("[控制] UDP 服务已监听端口 %d\n", UDP_PORT);
  } else {
    Serial.printf("[控制] UDP 端口 %d 启动失败！\n", UDP_PORT);
  }

  cameraStreamInit();
  lastUdpMs = millis();
  Serial.println("[就绪] 等待 App 连接并发送 C:<thr>,<str>,<light>,<mode>...");
}

void loop() {
  bool gotValidCmd = false;
  int latestThr = 0, latestStr = 0, latestLight = 0, latestMode = 0;
  IPAddress replyIp;
  uint16_t replyPort = 0;

  // 排空 UDP 接收队列，仅保留最新一帧指令以保证零滞后
  int packetSize = 0;
  while ((packetSize = udp.parsePacket()) > 0) {
    char buf[96];
    int readLen = udp.read(buf, min(packetSize, (int)sizeof(buf) - 1));
    if (readLen > 0) {
      buf[readLen] = '\0';
      int t = 0, s = 0, l = 0, m = 0;
      if (parseCommandPacket(buf, t, s, l, m)) {
        latestThr = t;
        latestStr = s;
        latestLight = l;
        latestMode = m;
        replyIp = udp.remoteIP();
        replyPort = udp.remotePort();
        gotValidCmd = true;
      }
    }
  }

  uint32_t now = millis();
  if (gotValidCmd) {
    lastUdpMs = now;
    motorDrivePercent(latestThr, latestStr, latestMode == 1);
    headlightSet(latestLight == 1);

    float volt = batteryReadVoltage();
    int rssi = wifiGetClientRssi();

    char resp[48];
    int respLen = snprintf(resp, sizeof(resp), "T:%.2f,%d\n", volt, rssi);
    if (respLen > 0 && replyPort > 0) {
      udp.beginPacket(replyIp, replyPort);
      udp.write((const uint8_t*)resp, (size_t)respLen);
      udp.endPacket();
    }

    if ((latestLight == 1) != lastLightLogged || latestMode != lastModeLogged || (now - lastLogMs >= 1000)) {
      lastLightLogged = (latestLight == 1);
      lastModeLogged = latestMode;
      lastLogMs = now;
      Serial.printf("[遥测] thr=%d str=%d light=%d mode=%s | PWM=(%d,%d) RSSI=%d dBm V=%.2f\n",
                    latestThr, latestStr, latestLight, latestMode ? "狂暴" : "经济",
                    motorGetLastLeftPwm(), motorGetLastRightPwm(), rssi, volt);
    }
  }

  // 300ms 硬件安全看门狗：超时未收到有效 UDP 控制包立即归零停车
  if (motorIsMoving() && (now - lastUdpMs > CMD_TIMEOUT_MS)) {
    motorStop();
    Serial.println("[安全] 300ms 看门狗触发，已立即归零停车");
  }
}
