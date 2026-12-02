#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include "config.h"
#include "motor.h"
#include "web_ui.h"

WebServer server(80);
static uint32_t lastCmdMs = 0;

static void handleRoot() {
  server.send(200, "text/html; charset=utf-8", INDEX_HTML);
}

static void handleStatus() {
  String j = "{\"ok\":true,\"up\":" + String(millis()) + ",\"heap\":" + String(ESP.getFreeHeap()) +
             ",\"moving\":" + (motorIsMoving() ? "true" : "false") +
             ",\"power\":" + (motorIsPowerOn() ? "true" : "false") +
             ",\"idle\":" + String(millis() - lastCmdMs) + "}";
  server.send(200, "application/json", j);
}

static void handlePower() {
  bool on = (server.arg("on") == "1" || server.arg("on") == "true");
  motorSetPower(on);
  Serial.printf("[使能] 电机驱动%s\n", on ? "打开" : "关闭");
  server.send(200, "application/json",
              String("{\"ok\":true,\"power\":") + (motorIsPowerOn() ? "true" : "false") + "}");
}

static void handleCmd() {
  String dir = server.arg("dir");
  int speed = constrain(server.arg("speed").toInt(), 0, 255);
  if (!motorIsPowerOn()) {
    // 与基线一致：未开电源时拒绝 (409)
    if (dir != "s") {
      server.send(409, "application/json", "{\"ok\":false,\"error\":\"power_off\"}");
      return;
    }
    motorStop();
    lastCmdMs = millis();
    server.send(200, "application/json", "{\"ok\":true}");
    return;
  }
  int throttle = 0, turn = 0;
  if (dir == "f") throttle = speed;
  else if (dir == "b") throttle = -speed;
  else if (dir == "l") turn = -speed;
  else if (dir == "r") turn = speed;
  else if (dir != "s") {
    server.send(400, "application/json", "{\"ok\":false}");
    return;
  }
  if (dir == "s") motorStop();
  else motorDrive(throttle, turn);
  lastCmdMs = millis();
  Serial.printf("[命令] dir=%s speed=%d -> pwm=%d\n", dir.c_str(), speed, min(speed, MAX_PWM));
  server.send(200, "application/json", "{\"ok\":true}");
}

static void handleNotFound() {
  server.send(404, "text/plain; charset=utf-8", "404");
}

void setup() {
  Serial.begin(SERIAL_BAUD);
  delay(300);
  motorInit();
  Serial.printf("电机使能：%s（软件开关，不需要继电器）\n", motorIsPowerOn() ? "开" : "关");
  Serial.println("=== ESP32-CAR 启动 ===");

  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASS, AP_CHANNEL, 0, AP_MAX_CONN);
  Serial.printf("热点: %s   密码: %s\n", AP_SSID, AP_PASS);
  Serial.printf("手机浏览器打开: http://%s\n", WiFi.softAPIP().toString().c_str());

  server.on("/", handleRoot);
  server.on("/cmd", handleCmd);
  server.on("/power", handlePower);
  server.on("/status", handleStatus);
  server.onNotFound(handleNotFound);
  server.begin();
  lastCmdMs = millis();
  Serial.println("Web 服务已启动，等待手机连接…");
}

void loop() {
  server.handleClient();
  if (motorIsMoving() && millis() - lastCmdMs > CMD_TIMEOUT_MS) {
    motorStop();
    Serial.println("[安全] 超时未收到指令，已自动停车");
  }
}
