#pragma once
// ESP32-S3-N16R8 4WD 麦克纳姆轮 FPV 机甲遥控系统集中配置 (v2.2 Yahboom 串口闭环驱动板适配版)
// 硬件: 4x GM37-520 (12V 320RPM-i30, 11PPR霍尔) + 亚博 Yahboom 四路编码器电机驱动模块(AT8236/UART) + 3S 锂电(配BMS)

// ======================== 0. 调试与端子降额安全编译门禁 ========================
// 严禁在实车运行时开启! 设为 1 仅用于纯 USB 无电池桌面验证通信状态机(此时串口恒发 $pwm:0,0,0,0#)
#define BENCH_USB_NO_BATTERY_MODE  0

// 若电机动力线仍走板载 PH2.0-6P 一体座，保持 1 启用 2A 降额；
// 若已改走板上预留的独立 2P 动力口 (M1+/M1- 等) 且实测散热达标，可设为 0。
#define CONNECTOR_DERATE_2A_MODE   1

// Stage 3 单轮/四轮架空开环极性校准开关: 设为 1 时跳过 PID 闭环，直接按摇杆比例开环输出
#define OPEN_LOOP_CALIB_MODE       0

// ======================== 1. Wi-Fi SoftAP 与网络端口 ========================
#define AP_SSID                    "ESP32_S3_CAR"
#define AP_PASS                    "12345678"
#define AP_CHANNEL                 6
#define AP_MAX_CONN                4
// 近距/室内遥控发射功率 (15dBm 可显著降低射频发热约 20~35%; 户外远距可改回 WIFI_POWER_19_5dBm)
#define AP_TX_POWER                WIFI_POWER_15dBm
#define AP_IP_ADDR                 192, 168, 4, 1
#define AP_GW_ADDR                 192, 168, 4, 1
#define AP_SUBNET_ADDR             255, 255, 255, 0

#define UDP_PORT                   8888
#define STREAM_HTTP_PORT           81
// 两级失联看门狗 (FW-F): 300ms 软超时归零速度柔和刹停(保持 ARMED), 1000ms 硬超时断电退回 DISARMED
#define CMD_SOFT_TIMEOUT_MS        300
#define CMD_HARD_TIMEOUT_MS        1000
// 首控端 IP 绑定释放超时 (FW-L): 断联超过 1.5s 自动释放绑定，避免重连卡死
#define UDP_CLIENT_BIND_TIMEOUT_MS 1500
#define ARM_NEUTRAL_FRAMES         5       // 待命态需连续收到 5 帧真实回中指令才解锁 ARMED
#define CONTROL_DEADZONE           4       // ±4% 中心死区 (仅固件侧唯一死区)
#define SERIAL_BAUD                115200

// ======================== 2. 底盘机械与编码器参数 ========================
#define WHEEL_DIAMETER_M           0.080f  // 80mm 麦克纳姆轮
#define WHEELBASE_M                0.125f  // 前后轴距 125mm
#define TRACK_WIDTH_M              0.190f  // 左右轮距 190mm
#define ENC_BASE_PPR               11      // 11 线霍尔编码器
#define MOTOR_GEAR_RATIO           30      // 减速比 1:30 (i30)
#define ENC_QUAD_MULT              4       // AB 相 4 倍频正交解码 (1320 ticks/rev)

// ======================== 3. Yahboom 四路编码器驱动板 UART1 通信引脚 ========================
// 铁律: 仅连 TX/RX/GND 三线! 严禁把驱动板 UART 口的 5V 与 ESP32 外部 DC-DC 5V 对接!
// 接线: ESP32 GPIO 17 (TX) -> 驱动板 RX; ESP32 GPIO 18 (RX) <- 驱动板 TX; 共 GND
#define PIN_DRV_UART_TX            17
#define PIN_DRV_UART_RX            18
#define DRV_UART_BAUD              115200
#define DRV_MTEP_TIMEOUT_MS        500     // 超过 500ms 未收到驱动板 $MTEP 回包时自动重发 $upload:0,1,0#
// ESP32 侧受控起转死区补偿（驱动板侧保持 $deadzone:0# 防止双重叠加越过安全上限）
// 逐轮标定数组 (0=FL/M1, 1=FR/M2, 2=RL/M3, 3=RR/M4)
// 第五轮调优：匹配第四轮稳态回归截距 {1239,1664,1596,1122}（适度抬高 FR 防原地旋转卡滞），配合 0.72*dz->dz 窄拐点软斜坡
#define YAHBOOM_DEADZONE_PWM       1250
#define YAHBOOM_DEADZONE_PWM_FL    1300
#define YAHBOOM_DEADZONE_PWM_FR    1610
#define YAHBOOM_DEADZONE_PWM_RL    1520
#define YAHBOOM_DEADZONE_PWM_RR    1150

// 轮序: 0=FL(M1 左前), 1=FR(M2 右前), 2=RL(M3 左后), 3=RR(M4 右后)
// 装车极性校准（Stage 3 架空校准时，若某轮转向或编码器正负相反则改为 -1）
#define M1_DIR_SIGN                -1
#define M2_DIR_SIGN                1
#define M3_DIR_SIGN                1
#define M4_DIR_SIGN                -1

#define ENC1_DIR_SIGN              -1
#define ENC2_DIR_SIGN              1
#define ENC3_DIR_SIGN              1
#define ENC4_DIR_SIGN              -1

// ======================== 4. 闭环周期、任务看门狗与全向控制参数 ========================
#define CTRL_PERIOD_MS             20      // Core 1 独立 50Hz 确定性控制周期
#define CTRL_TASK_STACK_BYTES      6144    // 控制任务栈 (含 printf 浮点裕量)
#define CTRL_TASK_WDT_TIMEOUT_MS   500     // Task Watchdog 超时 (阻塞 500ms 触发硬件复位并立刻发停机帧)

#if CONNECTOR_DERATE_2A_MODE
  #define PWM_SAFE_LIMIT           0.78f   // PH2.0 2A 降额模式最大占空比上限 78%
  #define MAX_VX_MPS               0.72f   // 降额模式狂暴档最大前进线速度 (m/s)
  #define MAX_VY_MPS               0.52f   // 降额模式狂暴档最大横移线速度 (m/s)
  #define MAX_WZ_RADPS             2.80f   // 降额模式狂暴档最大旋转角速度 (rad/s)
  #define MAX_WHEEL_MPS            0.85f   // 单轮饱和线速度上限 (m/s)
#else
  #define PWM_SAFE_LIMIT           0.85f   // 独立 2P 动力端子模式最大占空比上限 85%
  #define MAX_VX_MPS               0.90f   // 狂暴档最大前进线速度 (m/s)
  #define MAX_VY_MPS               0.65f   // 狂暴档最大横移线速度 (m/s)
  #define MAX_WZ_RADPS             3.50f   // 狂暴档最大旋转角速度 (rad/s)
  #define MAX_WHEEL_MPS            1.05f   // 单轮饱和线速度上限 (m/s)
#endif

#define ECO_SPEED_SCALE            0.50f   // 经济模式限速比例 (50%)

// 目标环绕（Orbit）专属参数
#define ORBIT_TANGENT_MPS          0.40f   // 狂暴档环绕切向速度 (经济档自动×0.5)
#define ORBIT_RADIUS_M             0.55f   // 目标环绕中心距车体中心半径 (m)

// 三轴非对称斜坡限幅（平滑起步与减速）
#define ACCEL_VX_LIMIT             0.90f
#define DECEL_VX_LIMIT             2.00f
#define ACCEL_VY_LIMIT             0.65f
#define DECEL_VY_LIMIT             1.60f
#define ACCEL_WZ_LIMIT             3.20f
#define DECEL_WZ_LIMIT             5.00f

// 逐轮过零换向互锁参数（杜绝高速反打 2x 堵转电流冲击）
#define REVERSAL_HOLD_CYCLES       3       // 换向强制零激励/制动最少保持 3 周期 (60ms)
#define REVERSAL_SAFE_MPS          0.08f   // 实测轮速降至 0.08 m/s 以下才允许施加反向驱动

// 四轮独立速度闭环 PI + 前馈参数（第三轮收官定型：狂暴高速段 RMSE 0.045~0.060 m/s，偏置 ±0.001 m/s）
#define PID_KFF                    0.70f
#define PID_KP                     0.60f
#define PID_KI                     2.00f
#define PID_INT_LIMIT              0.35f

// 三重电机故障锁死保护（160ms 滑动窗口相对速度判据，免疫微速爬行误报与编码器边界抖动）
#define STALL_WINDOW_CYCLES        8       // 8 周期 (160ms) 滑动窗口
#define STALL_MIN_TARGET_MPS       0.05f   // 仅当目标轮速 >= 0.05 m/s 时执行卡滞监测
#define STALL_SPEED_RATIO          0.25f   // 窗口实测平均速度 < 目标速度 × 25% 判定为未有效转动
#define STALL_HIGH_PWM_RATIO       0.45f   // 高占空比快速堵转监测阈值 (45%)
#define STALL_HIGH_CONFIRM_CYCLES  25      // 高占空比卡死 500ms 立即四轮同步断电锁存
#define STALL_LOW_PWM_RATIO        0.22f   // 低占空比闷流卡滞监测阈值 (22%, 保护端子与绕组)
#define STALL_LOW_CONFIRM_CYCLES   50      // 低占空比卡滞 1000ms 同步断电锁存
#define POLARITY_FAULT_PWM_RATIO   0.25f   // 极性反接自检阈值 (25%)
#define POLARITY_FAULT_MIN_MPS     0.10f   // 实测反向速度超过 0.10 m/s
#define POLARITY_CONFIRM_CYCLES    8       // 连续 160ms 正反馈反转立即锁死防暴冲

// ======================== 5. 外设与 3S 锂电采样/欠压/过压保护 ========================
#define PIN_ONBOARD_RGB            48      // DevKitC-1 板载 WS2812 RGB（v1.1 板可改为 38）
#define PIN_HEADLIGHT              -1      // 外接车灯 MOSFET 引脚（-1 未接）
#define PIN_BUZZER                 2       // 3.3V 有源蜂鸣器（高电平响；未接设为 -1）
#define PIN_VBAT_ADC               1       // ADC1_CH0，100kΩ+10kΩ (11.0:1) 分压采样
#define VBAT_DIVIDER_RATIO         11.00f  // (100 + 10) / 10 = 11.00 (TVS 32.4V 钳位下引脚仅 2.95V)

// 上下限采样断线锁止: <6.5V 判未接动力/上臂断线; >14.5V 判下臂 10kΩ 开路!
#define VBAT_SENSOR_MIN_V          6.50f
#define VBAT_SENSOR_MAX_V          14.50f
#define VBAT_SENSOR_FAULT_CYCLES   10      // 连续 200ms 越界锁存故障码 6

// 母线瞬态过压回退 (P1-3): 减速回灌超过 13.6V 时改零激励滑行，<= 13.2V 恢复
#define VBAT_REGEN_OVERVOLT_V      13.60f
#define VBAT_REGEN_RECOVER_V       13.20f

// 兼顾无保护板单节压差余量的保守 3S 阈值（装车仍强烈建议配 3S 逐节 BMS）
#define VBAT_NOMINAL_V             11.10f
#define VBAT_WARN_V                10.80f  // 3.60V/片 间歇声光预警
#define VBAT_CUTOFF_V              10.50f  // 3.50V/片 强制欠压停机并永久锁存(不自动恢复!)
#define VBAT_RECOVER_V             10.95f  // 手动复位 R 允许放行的最低安全电压 (3.65V/片)
#define VBAT_CUTOFF_CYCLES         40      // 持续 0.8s 低于 10.50V 切断锁死

// ======================== 6. 图传开关（切换串口驱动板后 LEDC/GPIO 已全面释放，仍建议独立 CAM） ========================
#define ENABLE_CAMERA              0

// ======================== 7. 黑匣子运行日志配置 (PSRAM 零阻塞录制 + FFat 配额防爆盘 + HTTP 80) ========================
#define ENABLE_BLACKBOX_LOG             1
#define BLACKBOX_HTTP_PORT              80
#define BLACKBOX_PSRAM_BYTES            (2 * 1024 * 1024)  // 2MB PSRAM (~24,966 帧 / 8.3min 50Hz)
#define BLACKBOX_DRAM_FALLBACK_BYTES    (32 * 1024)        // 无 PSRAM 降级缓冲
#define BLACKBOX_TEXT_RING_BYTES        (16 * 1024)        // 离散事件与串口异常回包文本环
#define BLACKBOX_AUTO_FLUSH_FFAT        1                  // 停稳/故障后自动保存本次会话到 FFat
#define BLACKBOX_FLASH_QUOTA_BYTES      (4 * 1024 * 1024)  // 9MB FFat 中硬配额上限 4MB (<=50%)
#define BLACKBOX_MAX_FLASH_FILES        12                 // 最多保留 12 个历史会话文件
#define BLACKBOX_MAX_SESSION_BYTES      (1 * 1024 * 1024)  // 单文件上限 1MB (~4.1min 50Hz 最新窗口)
#define BLACKBOX_MIN_FREE_RESERVE_BYTES (512 * 1024)       // 额外保留 512KB 物理空闲安全垫
#define BLACKBOX_MIN_AUTO_FLUSH_RECORDS 25                 // 少于 25 帧 (<0.5s) 不产生垃圾碎片文件
#define BLACKBOX_IDLE_FLUSH_HOLD_MS     3000               // 四轮静止且指令归零满 3 秒触发自动落盘（无需急停或断 App）
#define BLACKBOX_FLUSH_COOLDOWN_MS      5000               // 两次自动落盘最小间隔 5 秒
