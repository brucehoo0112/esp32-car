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

## HTTP 黑匣子日志控制台（端口 `80`，Core 0）
- `GET http://192.168.4.1/`：浏览器 Web 管理页（查看 PSRAM/FFat 占用、下载实时/历史 CSV 或 `.bbl`、查看事件环、手动落盘与一键清空历史日志）
- `GET /api/log/status`：JSON 状态与历史文件列表
- `GET /api/log/live.csv` / `GET /api/log/live.bin`：流式导出当前 PSRAM 环形缓冲
- `GET /api/log/events`：导出离散事件与驱动板非 `$MTEP` 原始回包
- `GET /api/log/file?name=run_0001.bbl[&format=csv]`：下载 Flash 历史会话
- `POST /api/log/flush` / `/api/log/clear` / `/api/log/delete?name=...` / `/api/log/purge_flash`：落盘与清空（Flash 写/删在行车时返回 `409 Conflict`）

## HTTP 图传通道（端口 `81`，方案 B 独立 ESP32-S3-CAM）
- 采用双板分离架构：独立 `ESP32-S3-CAM`（N16R8 + OV5640，固件位于 `firmware_cam/`）以 Wi-Fi STA 模式接入主控热点 `ESP32_S3_CAR`，静态 IP 固定为 **`192.168.4.20`**（避让 DHCP 顺序分配给手机/电脑的 `.2` 起地址）。
- `GET http://192.168.4.20:81/stream`（兼容 `/`）：返回 `multipart/x-mixed-replace;boundary=123456789000000000000987654321` MJPEG 视频流（OPI PSRAM 双缓冲，默认 10MHz XCLK、8.5dBm Wi-Fi 发射功率、vflip=1，默认 VGA / 质量 14 / 帧间隔 ≥ 45ms）；摄像头未就绪时返回 `503 Service Unavailable`（`NO_CAMERA`）。
- 调试与状态接口（端口 `80`）：
  - `GET http://192.168.4.20/`（或 `/ui`）：返回可视化调参控制台
  - `GET http://192.168.4.20/status`：JSON 诊断信息（固件版本、传感器 PID、名称、PSRAM、RSSI、已发帧数、时钟、发射功率与当前画质参数）
  - `GET http://192.168.4.20/capture`：单帧 JPEG 抓拍
  - `GET http://192.168.4.20/control`：支持在线调整 `vflip/hmirror/quality/framesize/xclk/txpower/colorbar/gainceiling/brightness/contrast/saturation`
- 主控 ESP32-S3 仍保持 `ENABLE_CAMERA=0`，不参与图传，控车与图传物理隔离。

## 安全机制
- 控制器与固件均设置 `±8%` 中心死区。
- 固件启用 `300ms` UDP 看门狗，超时未收到合法 `C:` 包立即 PWM 归零并拉低 `STBY` 停车。
- App 急停或退后台时连发 3 帧零油门指令并强制停止。
