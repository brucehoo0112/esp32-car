# Domain Context — esp32-car

本文件记录 `esp32-car`（4WD 麦克纳姆轮 FPV 智能小车）的核心领域术语与架构 `seam`，供后续设计与代码评审共享统一语言。

## 核心领域术语

- **ChassisControl**：纯 C++17 底盘控制与安全状态机 `module`（无 Arduino/ESP-IDF/RTOS 依赖），封装摇杆死区重映射、目标环绕宏、倒车转向平滑、三态安全状态机、两级看门狗、母线电压保护、逐轮过零换向互锁、防饱和等比缩放与相对速度卡滞检测。
- **ChassisConfig**：注入 `ChassisControl` 的配置结构体；ESP32 生产端默认由 `config.h` 宏填充，主机单元测试可直接切换实车模式、`Bench Mode` 与开环校准模式。
- **Hardware IO Seam**：位于 `ChassisControl` 与 `motor.cpp` 之间的 `seam`，由两个 `adapter` 共同支撑——生产环境的 **ESP32-S3 Yahboom UART1 Adapter**（通过 `GPIO 17/18` 115200bps 下发 `$pwm` 并接收 `$MTEP` 10ms 脉冲增量，配合 ADC、TWDT、FreeRTOS 任务通知）与测试环境的 **Host C++ Test Adapter**。
- **Three-State Safety FSM**：车端三态安全状态机：`DISARMED`（待命未使能）→ 连续 5 帧真实回中 → `ARMED`（闭环运行）；任意保护或显式急停触发 `FAULT_LATCHED`（永久锁存，绝不自恢复，须 `R\n` 且供电安全才退回 `DISARMED`）。
- **Two-Stage Watchdog**：`300ms` 软超时（目标速归零柔和刹停并保持 `ARMED`）+ `1000ms` 硬超时（高阻断电并退回 `DISARMED`），采用有符号差值计算杜绝无符号下溢。
- **Strict E-Stop Latch**：显式急停帧 `E\n` 锁存故障码 `7`（`MOTOR_FAULT_ESTOP`），不受首控端 IP 绑定限制，须用户手动解除。
- **Bench Mode**：编译期开关 `BENCH_USB_NO_BATTERY_MODE = 1`，物理锁死 PWM 输出为 0 并跳过电池欠压/断线锁止，遥测第 4 字段 `flags` bit0 向 App 透传并显示琥珀色 `BENCH` 角标。
- **BlackboxLogger**：车端两级黑匣子系统，由纯 C++17 核心（`blackbox_core.cpp`，84 字节 `BlackboxRecord` + 环形缓冲 + FIFO 配额规划）与 ESP32 适配器（`blackbox_service.cpp`）组成。Core 1 50Hz 控制循环仅零阻塞写入 2MB PSRAM 环形缓冲；仅在停稳/故障锁存后由 Core 0 低优先级任务异步落盘至 9MB FFat（硬配额 4MB / 最多 12 个 `.bbl` 文件），并通过 Core 0 HTTP `80` 端口提供浏览器控制台与导出/清空接口。`FFat.begin(true)` 须在 `motorInit()` 之前执行，避免首次格式化阻塞 500ms TWDT。
