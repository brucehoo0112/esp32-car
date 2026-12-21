# ESP32-CAR FPV 机甲遥控系统

基于 `ESP32-S3-N16R8` 的 4WD 520 麦克纳姆轮闭环 FPV 遥控车系统，包含：
- `firmware/`：ESP32-S3 4WD 闭环控制固件（SoftAP + UDP `8888` 全向控车遥测 + Yahboom `AT8236` `UART1` 闭环 + 三态安全状态机 + 两级看门狗 + 2MB PSRAM/FFat 黑匣子 + HTTP `80` 日志台）
- `firmware_cam/`：双板物理隔离的独立 `ESP32-S3-CAM`（`OV5640`，静态 IP `192.168.4.20`）HTTP `81` MJPEG 图传固件
- `app/`：Flutter iOS 横屏机甲 HUD v2 遥控 App（2D 全向摇杆、旋转滑杆、Orbit 环绕、实时遥测与故障透传）
- `docs/`：硬件接线、通信协议、演进路线图
- `upgrade_plan/`：升级方案文档库
  - **主升级方案（三层大脑终极架构：云端大脑 + 中脑 + ESP32 小脑）**：[upgrade_plan/three_tier_brain_plan.md](upgrade_plan/three_tier_brain_plan.md)
  - 现网 v2.2 4WD 闭环改造基线：[upgrade_plan/4wd_fpv_v2.md](upgrade_plan/4wd_fpv_v2.md)
  - 早期果蝇连接组轻量 SNN 归档参考：[upgrade_plan/4wd_mecanum_flybrain_plan.md](upgrade_plan/4wd_mecanum_flybrain_plan.md)
- `tools/`：黑匣子导出、分析与报表生成工具

## 无线与协议速查
- 热点：`ESP32_S3_CAR`，密码：`12345678`，主控网关：`192.168.4.1`
- UDP 控车端口：`8888`（上行 `C:<thr>,<str>,<light>,<mode>[,<strafe>,<macro>]\n`，`E\n` 急停，`R\n` 复位；下行 `T:<volt>,<rssi>,<fault>,<flags>\n`）
- 黑匣子控制台：`http://192.168.4.1/`（端口 `80`）
- 独立图传地址：`http://192.168.4.20:81/stream`（调参页端口 `80`）
- 详细协议见 [docs/protocol.md](docs/protocol.md)

## 引脚速查（v2.2 现网与后续预留）
| 功能 | GPIO | 状态 / 说明 |
|---|---|---|
| 电池电压监测 | `1` | 现网已用（`ADC1_CH0`，`100kΩ+10kΩ` `11:1` 分压） |
| 有源蜂鸣器 | `2` | 现网已用（`3.3V` 高电平响） |
| 云台舵机 PWM | `4 / 5` | 预留（可选 2-DOF 迷你云台） |
| 外接前照车灯 | `6` | 预留（`config.h` 当前 `PIN_HEADLIGHT = -1`） |
| I2C0 扩展总线 | `8 / 9` | 预留（`SDA / SCL`） |
| 九轴 AHRS `UART2` | `10 / 11` | **Phase 2A 预留**（`TX=10 / RX=11`） |
| Yahboom 驱动板 `UART1` | `17 / 18` | 现网已用（`TX=17 / RX=18`，`115200 8N1`） |
| 原生 USB CDC | `19 / 20` | **Phase 3 预留**（`D- / D+` 直连中脑，断 `VBUS`） |
| 调试串口 `UART0` | `43 / 44` | 现网已用（板载 CH343） |
| 板载状态灯 | `48` | 现网已用（WS2812 RGB） |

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
