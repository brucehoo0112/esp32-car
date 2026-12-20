#include <Arduino.h>
#include <WiFi.h>
#include <errno.h>
#include <fcntl.h>
#include <lwip/sockets.h>
#include "config.h"
#include "blackbox_service.h"
#include "motor.h"
#include "peripherals.h"
#include "camera_stream.h"

static int g_udpSock = -1;
static uint32_t lastLogMs = 0;
static bool lastLightLogged = false;
static int lastModeLogged = -1;
static bool lastArmedLogged = false;
static MotorFault lastFaultLogged = MOTOR_FAULT_NONE;

static int g_cachedLight = 0;
static int g_cachedMode  = 0;

// FW-L: 首控端 IP 绑定，防止多设备接入热点时控制权被抢夺 (断联 1.5s 自动释放)
static uint32_t g_boundClientIpAddr = 0;
static bool     g_hasBoundClient = false;
static uint32_t g_boundClientLastMs = 0;

enum PacketType : uint8_t {
  PKT_INVALID = 0,
  PKT_CONTROL,
  PKT_RESET,
  PKT_ESTOP
};

static PacketType parsePacket(const char* buf, int& throttle, int& steering,
                              int& light, int& speedMode, int& strafe, int& macro) {
  if (buf[0] == 'E' && (buf[1] == '\0' || buf[1] == '\n' || buf[1] == '\r')) {
    return PKT_ESTOP;
  }
  if (buf[0] == 'R' && (buf[1] == '\0' || buf[1] == '\n' || buf[1] == '\r')) {
    return PKT_RESET;
  }

  int t = 0, s = 0, l = 0, m = 0, stf = 0, mac = 0;
  int matched = sscanf(buf, "C:%d,%d,%d,%d,%d,%d", &t, &s, &l, &m, &stf, &mac);
  if (matched < 4) {
    return PKT_INVALID;
  }

  throttle  = constrain(t, -100, 100);
  steering  = constrain(s, -100, 100);
  light     = (l != 0) ? 1 : 0;
  speedMode = (m != 0) ? 1 : 0;
  strafe    = (matched >= 5) ? constrain(stf, -100, 100) : 0;
  macro     = (matched >= 6) ? constrain(mac, 0, 2) : 0;
  return PKT_CONTROL;
}

static bool initUdpSocket(uint16_t port) {
  int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  if (sock < 0) return false;

  int yes = 1;
  setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));

  struct sockaddr_in addr;
  memset(&addr, 0, sizeof(addr));
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_ANY);
  addr.sin_port = htons(port);

  if (bind(sock, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
    close(sock);
    return false;
  }

  int flags = fcntl(sock, F_GETFL, 0);
  if (flags >= 0) {
    fcntl(sock, F_SETFL, flags | O_NONBLOCK);
  }
  g_udpSock = sock;
  return true;
}

void setup() {
#if ARDUINO_USB_CDC_ON_BOOT && ARDUINO_USB_MODE
  Serial.setRxBufferSize(512);
  Serial.setTxBufferSize(2048);
#endif
  Serial.begin(SERIAL_BAUD);
  delay(250);
  Serial.println("\n=== ESP32-S3-N16R8 4WD 麦轮全向闭环安全固件 v2.1 启动 ===");
  Serial.printf("[系统] CPU=%u MHz, PSRAM=%s, FreePSRAM=%u bytes, FreeHeap=%u bytes\n",
                (unsigned int)getCpuFrequencyMhz(),
                psramFound() ? "可用" : "不可用",
                (unsigned int)ESP.getFreePsram(),
                (unsigned int)ESP.getFreeHeap());
#if BENCH_USB_NO_BATTERY_MODE
  Serial.println("[警告] 当前为 BENCH_USB_NO_BATTERY_MODE=1，电机硬件输出已被强制锁死为 0!");
#endif
#if CONNECTOR_DERATE_2A_MODE
  Serial.println("[保护] CONNECTOR_DERATE_2A_MODE=1 已启用 (适配 2A 端子安全降额)");
#endif

  headlightInit();
  buzzerInit();
  batteryInit();
  blackboxStorageInit();
  motorInit();
  blackboxSerialStart();

  WiFi.mode(WIFI_AP);
  IPAddress apIp(AP_IP_ADDR);
  IPAddress apGw(AP_GW_ADDR);
  IPAddress apSubnet(AP_SUBNET_ADDR);
  WiFi.softAPConfig(apIp, apGw, apSubnet);
  WiFi.softAP(AP_SSID, AP_PASS, AP_CHANNEL, 0, AP_MAX_CONN);
  WiFi.setTxPower(AP_TX_POWER);
  WiFi.setSleep(false);

  Serial.printf("[WiFi] SoftAP: %s   密码: %s   IP: %s\n",
                AP_SSID, AP_PASS, WiFi.softAPIP().toString().c_str());

  if (initUdpSocket(UDP_PORT)) {
    Serial.printf("[控制] UDP 服务已监听端口 %d\n", UDP_PORT);
  } else {
    Serial.printf("[控制] UDP 端口 %d 启动失败！\n", UDP_PORT);
  }

  blackboxHttpStart();
  cameraStreamInit();
  Serial.println("[就绪] 支持 C:<thr>,<str>,<light>,<mode>[,<strafe>,<macro>] / E(急停) / R(复位)");
}

void loop() {
  if (g_udpSock < 0) {
    delay(50);
    return;
  }

  fd_set readfds;
  FD_ZERO(&readfds);
  FD_SET(g_udpSock, &readfds);
  struct timeval tv;
  tv.tv_sec = 0;
  tv.tv_usec = 50000;

  int ready = select(g_udpSock + 1, &readfds, nullptr, nullptr, &tv);
  uint32_t now = millis();
  if (g_hasBoundClient && (int32_t)(now - g_boundClientLastMs) > UDP_CLIENT_BIND_TIMEOUT_MS) {
    g_hasBoundClient = false;
  }
  if (ready <= 0) {
    return;
  }

  bool gotControl = false;
  bool gotReset   = false;
  bool gotEstop   = false;
  int latestThr = 0, latestStr = 0, latestLight = g_cachedLight, latestMode = g_cachedMode;
  int latestStrafe = 0, latestMacro = 0;
  struct sockaddr_in replyAddr;
  memset(&replyAddr, 0, sizeof(replyAddr));
  bool hasReplyAddr = false;

  while (true) {
    char buf[96];
    struct sockaddr_in remoteAddr;
    socklen_t addrLen = sizeof(remoteAddr);
    ssize_t readLen = recvfrom(g_udpSock, buf, sizeof(buf) - 1, MSG_DONTWAIT,
                               (struct sockaddr*)&remoteAddr, &addrLen);
    if (readLen <= 0) {
      if (readLen < 0 && (errno == EWOULDBLOCK || errno == EAGAIN)) {
        break;
      }
      break;
    }
    buf[readLen] = '\0';

    int t = 0, s = 0, l = 0, m = 0, stf = 0, mac = 0;
    PacketType pt = parsePacket(buf, t, s, l, m, stf, mac);
    if (pt == PKT_INVALID) continue;

    // 急停帧始终无条件放行；其余帧受首控端 IP 会话绑定约束
    if (pt == PKT_ESTOP) {
      gotEstop = true;
      replyAddr = remoteAddr;
      hasReplyAddr = true;
      continue;
    }

    uint32_t remoteIpAddr = remoteAddr.sin_addr.s_addr;
    if (!g_hasBoundClient) {
      g_boundClientIpAddr = remoteIpAddr;
      g_hasBoundClient = true;
      g_boundClientLastMs = now;
    } else if (remoteIpAddr != g_boundClientIpAddr) {
      continue; // 忽略非首控端设备的控制与复位请求
    } else {
      g_boundClientLastMs = now;
    }

    if (pt == PKT_RESET) {
      gotReset = true;
      replyAddr = remoteAddr;
      hasReplyAddr = true;
    } else if (pt == PKT_CONTROL) {
      latestThr    = t;
      latestStr    = s;
      latestLight  = l;
      latestMode   = m;
      latestStrafe = stf;
      latestMacro  = mac;
      replyAddr    = remoteAddr;
      hasReplyAddr = true;
      gotControl   = true;
    }
  }

  // 修复同批 UDP 竞态: 只要本批队列含 E(急停) 或 R(复位)，优先级最高并丢弃同批所有运动指令 C!
  if (gotEstop) {
    motorEmergencyDisarm();
    latestThr = latestStr = latestStrafe = latestMacro = 0;
  } else if (gotReset) {
    motorRequestFaultReset();
    latestThr = latestStr = latestStrafe = latestMacro = 0;
  } else if (gotControl) {
    g_cachedLight = latestLight;
    g_cachedMode  = latestMode;
    motorDriveMecanum(latestThr, latestStr, latestStrafe, latestMode == 1, (uint8_t)latestMacro);
    headlightSet(latestLight == 1);
  }

  if (gotControl || gotReset || gotEstop) {
    MotorTelemetry mt;
    motorGetTelemetry(mt);
    int rssi = wifiGetClientRssi();
    motorSetTelemetryAux(g_cachedLight == 1, (int8_t)rssi);

    // FW-M: 第 4 字段标志位 (bit0: BENCH 模式, bit1: ARMED 状态), 向后兼容 2/3 字段解析
    uint8_t flags = (mt.benchMode ? 1 : 0) | (mt.armed ? 2 : 0);
    char resp[64];
    int respLen = snprintf(resp, sizeof(resp), "T:%.2f,%d,%d,%u\n",
                           mt.batteryVolt, rssi, (int)mt.fault, (unsigned)flags);
    if (respLen > 0 && hasReplyAddr) {
      sendto(g_udpSock, resp, (size_t)respLen, 0,
             (const struct sockaddr*)&replyAddr, sizeof(replyAddr));
    }

    if ((g_cachedLight == 1) != lastLightLogged ||
        g_cachedMode != lastModeLogged ||
        mt.armed != lastArmedLogged ||
        mt.fault != lastFaultLogged ||
        (now - lastLogMs >= 1000)) {
      lastLightLogged = (g_cachedLight == 1);
      lastModeLogged  = g_cachedMode;
      lastArmedLogged = mt.armed;
      lastFaultLogged = mt.fault;
      lastLogMs       = now;
      Serial.printf(
        "[遥测] %s | thr=%d stf=%d str=%d mac=%d mode=%s | RPM=[%.0f,%.0f,%.0f,%.0f] PWM%%=[%d,%d,%d,%d] | V=%.2fV RSSI=%ddBm Fault=%s\n",
        mt.armed ? "ARMED" : "DISARMED",
        latestThr, latestStrafe, latestStr, latestMacro, g_cachedMode ? "狂暴" : "经济",
        mt.wheelRpm[0], mt.wheelRpm[1], mt.wheelRpm[2], mt.wheelRpm[3],
        mt.wheelPwmPct[0], mt.wheelPwmPct[1], mt.wheelPwmPct[2], mt.wheelPwmPct[3],
        mt.batteryVolt, rssi, motorFaultToString(mt.fault)
      );
    }
  }
}
