# ESP32-CAR

基于 ESP32-S3 的 Wi-Fi 网页遥控小车，长期迭代项目。基线固件由板载已烧录程序反汇编还原。

## 当前基线功能
- 上电开启热点：SSID `ESP32-CAR`，密码 `esp32car123`
- 手机连上后访问 `http://192.168.4.1` 打开遥控面板
- 软件电机电源开关、方向键、速度滑条；松手即停；450ms 无指令自动停车

## 引脚速查
| 功能 | GPIO | TB6612 | L298N |
|---|---|---|---|
| 左 PWM | 4 | PWMA | ENA |
| 左方向 | 5 / 6 | AIN1/AIN2 | IN1/IN2 |
| 右 PWM | 7 | PWMB | ENB |
| 右方向 | 15 / 16 | BIN1/BIN2 | IN3/IN4 |
| 使能 | 8 | STBY | 不接 |

## 目录
- `firmware/` 固件（Arduino / PlatformIO，`esp32_car/` 为源码）
- `docs/` 硬件、协议、路线图
- `tools/` 辅助脚本（串口监视器）

## 编译烧录
```
cd firmware && pio run -t upload
python3 tools/serial_monitor.py --reset
```
迭代计划见 [docs/roadmap.md](docs/roadmap.md)。
