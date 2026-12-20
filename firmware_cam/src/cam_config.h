#pragma once
// 方案 B：16 针 ESP32-S3-CAM (N16R8, 16MB Flash + 8MB OPI PSRAM) + OV5640 独立图传固件配置
#define CAM_FW_VERSION              "cam-v2.1"

// ======================== 1. Wi-Fi STA 与静态 IP ========================
// 连接到主控 ESP32-S3 SoftAP；静态 IP 固定在 .20 以避开 DHCP 顺序分配给手机/电脑的 .2/.3/.4
#define CAR_AP_SSID                 "ESP32_S3_CAR"
#define CAR_AP_PASS                 "12345678"
#define CAM_STATIC_IP               192, 168, 4, 20
#define CAM_GATEWAY_IP              192, 168, 4, 1
#define CAM_SUBNET_MASK             255, 255, 255, 0
// 同车近距通信降功率控温并大幅减轻 2.4GHz 射频耦合进 OV5640 模拟前端
#define CAM_TX_POWER                WIFI_POWER_8_5dBm
#define WIFI_RECONNECT_INTERVAL_MS  3000

// ======================== 2. HTTP 服务端口 ========================
#define STREAM_HTTP_PORT            81
#define STATUS_HTTP_PORT            80

// ======================== 3. 16 针 ESP32-S3-CAM N16R8 内部 DVP 引脚 (CAMERA_MODEL_ESP32S3_EYE) ========================
#define CAM_PIN_PWDN                -1
#define CAM_PIN_RESET               -1
#define CAM_PIN_XCLK                15
#define CAM_PIN_SIOD                4
#define CAM_PIN_SIOC                5

#define CAM_PIN_D7                  16  // Y9
#define CAM_PIN_D6                  17  // Y8
#define CAM_PIN_D5                  18  // Y7
#define CAM_PIN_D4                  12  // Y6
#define CAM_PIN_D3                  10  // Y5
#define CAM_PIN_D2                  8   // Y4
#define CAM_PIN_D1                  9   // Y3
#define CAM_PIN_D0                  11  // Y2

#define CAM_PIN_VSYNC               6
#define CAM_PIN_HREF                7
#define CAM_PIN_PCLK                13

// ======================== 4. OV5640 调优与双跳 Wi-Fi 防拥塞参数 ========================
#define CAM_XCLK_FREQ_HZ            10000000         // 10MHz：OV5640 在 ESP32-S3 上消除绿条与 PLL 失锁的最稳频点
#define CAM_FRAME_SIZE              FRAMESIZE_VGA    // 640x480
#define CAM_JPEG_QUALITY            14               // 10..63，越小越清晰、码率越高
#define CAM_FB_COUNT                2                // OPI PSRAM 双缓冲
#define CAM_VFLIP_DEFAULT           1                // 竖向翻转（匹配 OV5640 实装正向画面；可在 Web 页实时修改）
#define CAM_HMIRROR_DEFAULT         0                // 水平镜像（可在 Web 页实时修改）
#define CAM_MIN_FRAME_INTERVAL_MS   45               // 约 22fps 上限，防止双跳 TCP 拥塞挤压 UDP 8888 控车帧
