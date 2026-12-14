# 通信协议

## Wi-Fi SoftAP
- 模式：`WIFI_AP`（关闭省电休眠 `WiFi.setSleep(false)`）
- SSID：`ESP32_S3_CAR`
- 密码：`12345678`
- 信道：`6`，最大连接数：`4`
- 固定 IP / 网关：`192.168.4.1`，子网掩码：`255.255.255.0`

## UDP 控制与遥测通道（端口 `8888`）
- **上行控制包（App -> ESP32，每 `30ms` 发送）**：
  ```text
  C:<throttle>,<steering>,<light>,<speed_mode>\n
  ```
  - `throttle`：`-100 .. 100`（正数前进、负数后退）
  - `steering`：`-100 .. 100`（正数右转、负数左转）
  - `light`：`0`（关）/ `1`（开）
  - `speed_mode`：`0`（50% 经济模式）/ `1`（100% 狂暴模式）
- **下行遥测包（ESP32 -> App，收到合法 `C:` 包立即回传）**：
  ```text
  T:<battery_voltage>,<rssi>\n
  ```
  - `battery_voltage`：两位小数电压（未接 ADC 分压采样时上报 `0.00`）
  - `rssi`：客户端 Wi-Fi 信号强度（dBm）

## HTTP 图传通道（端口 `81`）
- `GET http://192.168.4.1:81/stream`（兼容 `/`）
- 摄像头就绪时返回 `multipart/x-mixed-replace;boundary=123456789000000000000987654321` MJPEG 视频流（利用 ESP32-S3 PSRAM 双缓冲）。
- 未启用或未检测到摄像头时安全跳过硬件探测，返回 `503 Service Unavailable`（`NO_CAMERA`），不影响控车。

## 安全机制
- 控制器与固件均设置 `±8%` 中心死区。
- 固件启用 `300ms` UDP 看门狗，超时未收到合法 `C:` 包立即 PWM 归零并拉低 `STBY` 停车。
- App 急停或退后台时连发 3 帧零油门指令并强制停止。
