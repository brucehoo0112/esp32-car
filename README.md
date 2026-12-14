# ESP32-CAR FPV 机甲遥控系统

基于 ESP32-S3-N16R8 的低延迟 Wi-Fi FPV 遥控车系统，包含：
- `firmware/`：ESP32-S3 固件（SoftAP + UDP 8888 双向控车遥测 + HTTP 81 PSRAM MJPEG 图传 + 300ms 安全看门狗）
- `app/`：Flutter iOS 横屏机甲 HUD 遥控 App（全屏 MJPEG 图传 / 雷达待机、磨砂玻璃双推杆、过零点震动反馈、实时遥测 HUD）
- `docs/`：硬件接线、通信协议、路线图
- `upgrade_plan/`：下一代 4WD 520 麦轮 + 果蝇类脑自动驾驶升级方案书（见 [upgrade_plan/4wd_mecanum_flybrain_plan.md](upgrade_plan/4wd_mecanum_flybrain_plan.md)）
- `tools/`：串口监视脚本

## 无线与协议速查
- 热点：`ESP32_S3_CAR`，密码：`12345678`，网关：`192.168.4.1`
- UDP 控车端口：`8888`（上行 `C:<thr>,<str>,<light>,<mode>\n`，下行 `T:<volt>,<rssi>\n`）
- HTTP 图传端口：`81`（`http://192.168.4.1:81/stream`）
- 详细协议见 [docs/protocol.md](docs/protocol.md)

## 引脚速查
| 功能 | GPIO | TB6612 | L298N |
|---|---|---|---|
| 左 PWM | 4 | PWMA | ENA |
| 左方向 | 5 / 6 | AIN1/AIN2 | IN1/IN2 |
| 右 PWM | 7 | PWMB | ENB |
| 右方向 | 15 / 16 | BIN1/BIN2 | IN3/IN4 |
| 使能 | 8 | STBY | 不接 |
| 板载车灯 | 48 | WS2812 RGB | — |

## 固件编译与烧录
```bash
cd firmware && pio run -t upload
python3 tools/serial_monitor.py --reset
```

## Flutter iOS 运行与测试
```bash
cd app && flutter analyze && flutter test
flutter run --release
```
