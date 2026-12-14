#pragma once
// ESP32-S3-N16R8 FPV 机甲遥控系统集中配置

// ---- Wi-Fi SoftAP ----
#define AP_SSID        "ESP32_S3_CAR"
#define AP_PASS        "12345678"
#define AP_CHANNEL     6
#define AP_MAX_CONN    4
#define AP_IP_ADDR     192, 168, 4, 1
#define AP_GW_ADDR     192, 168, 4, 1
#define AP_SUBNET_ADDR 255, 255, 255, 0

// ---- 网络端口与安全参数 ----
#define UDP_PORT             8888
#define STREAM_HTTP_PORT     81
#define CMD_TIMEOUT_MS       300   // 超过 300ms 未收到 UDP 控制包自动停车
#define CONTROL_DEADZONE     8     // ±8% 中心死区
#define MOTOR_PWM_FREQ_HZ    5000  // 5kHz PWM，兼顾 TB6612 与 L298N 并降低啸叫
#define MOTOR_PWM_RES_BITS   8
#define MIN_START_PWM        55    // 克服电机静摩擦的最小启动 PWM
#define MAX_PWM              220   // 狂暴模式占空比上限 (0-255，可按供电能力调至 255)
#define ECO_SPEED_SCALE      0.50f // 经济模式占空比比例 (50%)
#define MOTOR_ACCEL_STEP_PCT 25    // 每帧最大加速步进（%），减速/归零不限速
#define SERIAL_BAUD          115200

// ---- 电机驱动引脚（TB6612FNG / L298N 通用，保持原有接线不变）----
#define PIN_PWMA 4   // 左轮 PWM  (ENA)
#define PIN_AIN1 5   // 左轮方向1 (IN1)
#define PIN_AIN2 6   // 左轮方向2 (IN2)
#define PIN_PWMB 7   // 右轮 PWM  (ENB)
#define PIN_BIN1 15  // 右轮方向1 (IN3)
#define PIN_BIN2 16  // 右轮方向2 (IN4)
#define PIN_STBY 8   // 驱动使能 (TB6612 STBY；L298N 不接)

// 装车后若轮子转向相反，改这里
#define LEFT_MOTOR_INVERT  false
#define RIGHT_MOTOR_INVERT false

// ---- 外设引脚（车灯与电池电压采样）----
#define PIN_ONBOARD_RGB    48     // DevKitC-1 板载 WS2812 RGB（部分 v1.1 为 38）
#define PIN_HEADLIGHT      -1     // 预留外接车灯 MOSFET 引脚（-1 表示未接）
#define PIN_VBAT_ADC       -1     // 预留电池分压 ADC 引脚（-1 表示未接，上报 0.00）
#define VBAT_DIVIDER_RATIO 4.0f   // 分压比：(R_top + R_bottom) / R_bottom

// ---- 摄像头与 MJPEG 图传（HTTP 81）----
// 注意：常见 ESP32-S3-CAM 默认 DVP 引脚与当前电机引脚（4/5/6/7/8/15/16）存在重叠！
// 当前默认 ENABLE_CAMERA=0 跳过硬件探测，保护电机引脚不被抢占。
// 日后加装摄像头时，请将电机或摄像头迁至空闲 GPIO 后将 ENABLE_CAMERA 设为 1。
#define ENABLE_CAMERA 0
// 标准 ESP32-S3-CAM (OV2640) 参考引脚模板：
// #define CAM_PIN_PWDN  -1
// #define CAM_PIN_RESET -1
// #define CAM_PIN_XCLK  15
// #define CAM_PIN_SIOD  4
// #define CAM_PIN_SIOC  5
// #define CAM_PIN_D7    16
// #define CAM_PIN_D6    17
// #define CAM_PIN_D5    18
// #define CAM_PIN_D4    12
// #define CAM_PIN_D3    10
// #define CAM_PIN_D2    8
// #define CAM_PIN_D1    9
// #define CAM_PIN_D0    11
// #define CAM_PIN_VSYNC 6
// #define CAM_PIN_HREF  7
// #define CAM_PIN_PCLK  13
