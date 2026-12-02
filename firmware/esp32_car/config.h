#pragma once
// 集中配置：由板载固件反汇编还原的基线参数

// ---- Wi-Fi SoftAP ----
#define AP_SSID      "ESP32-CAR"
#define AP_PASS      "esp32car123"
#define AP_CHANNEL   6
#define AP_MAX_CONN  4

// ---- 电机驱动引脚（TB6612FNG / L298N 通用）----
#define PIN_PWMA 4    // 左轮 PWM  (ENA)
#define PIN_AIN1 5    // 左轮方向1 (IN1)
#define PIN_AIN2 6    // 左轮方向2 (IN2)
#define PIN_PWMB 7    // 右轮 PWM  (ENB)
#define PIN_BIN1 15   // 右轮方向1 (IN3)
#define PIN_BIN2 16   // 右轮方向2 (IN4)
#define PIN_STBY 8    // 驱动使能 (TB6612 STBY；L298N 不接)

// ---- 行为参数 ----
#define MAX_PWM          180   // 占空比上限 (0-255)
#define CMD_TIMEOUT_MS   450   // 超时未收到指令自动停车
#define SERIAL_BAUD      115200

// 装车后若轮子转向相反，改这里
#define LEFT_MOTOR_INVERT  false
#define RIGHT_MOTOR_INVERT false
