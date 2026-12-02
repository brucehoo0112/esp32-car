# 硬件说明

## 主控
- ESP32-S3，16MB Flash，OPI PSRAM
- 分区方案 `app3M_fat9M_16MB`（nvs / otadata / app0 3MB / app1 3MB / ffat ~10MB / coredump）

## GPIO 分配
| 功能 | GPIO | TB6612FNG | L298N |
|---|---|---|---|
| 左轮 PWM | 4 | PWMA | ENA（拔跳线帽） |
| 左轮方向1 | 5 | AIN1 | IN1 |
| 左轮方向2 | 6 | AIN2 | IN2 |
| 右轮 PWM | 7 | PWMB | ENB（拔跳线帽） |
| 右轮方向1 | 15 | BIN1 | IN3 |
| 右轮方向2 | 16 | BIN2 | IN4 |
| 使能 | 8 | STBY | 不接 |

## 供电与接线注意
- ESP32 GND、驱动 GND、电池负极必须共地。
- 电机电源接驱动的电机供电端（VM / 12V 端）；TB6612 的 VCC 接 3.3V 逻辑电源。
- 电机启动电流大，建议电机与 ESP32 分开供电（或加降压模块+大电容），避免欠压重启。
- 若轮子转向相反，修改 `config.h` 中 `LEFT_MOTOR_INVERT` / `RIGHT_MOTOR_INVERT`。

## BOM（待填写）
| 部件 | 型号 | 备注 |
|---|---|---|
| 开发板 | ESP32-S3 | |
| 驱动模块 | 待确认 | |
| 电机 ×2 | 待确认 | |
| 底盘 | 待确认 | |
| 电池 | 待确认 | |
