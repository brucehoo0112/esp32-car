#include "camera_stream.h"
#include "config.h"

static bool cameraReady = false;

#if ENABLE_CAMERA == 1
#include <esp_camera.h>
#include <esp_http_server.h>

static httpd_handle_t streamHttpd = nullptr;

#define PART_BOUNDARY "123456789000000000000987654321"
static const char* STREAM_CONTENT_TYPE = "multipart/x-mixed-replace;boundary=" PART_BOUNDARY;
static const char* STREAM_BOUNDARY = "\r\n--" PART_BOUNDARY "\r\n";
static const char* STREAM_PART = "Content-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n";

static esp_err_t streamHandler(httpd_req_t* req) {
  if (!cameraReady) {
    httpd_resp_set_status(req, "503 Service Unavailable");
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_set_hdr(req, "Connection", "close");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    return httpd_resp_send(req, "NO_CAMERA", HTTPD_RESP_USE_STRLEN);
  }

  esp_err_t res = httpd_resp_set_type(req, STREAM_CONTENT_TYPE);
  if (res != ESP_OK) return res;
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");

  char partBuf[64];
  while (true) {
    camera_fb_t* fb = esp_camera_fb_get();
    if (!fb) {
      Serial.println("[图传] 获取摄像头帧失败");
      res = ESP_FAIL;
      break;
    }

    size_t hlen = snprintf(partBuf, sizeof(partBuf), STREAM_PART, (unsigned int)fb->len);
    res = httpd_resp_send_chunk(req, STREAM_BOUNDARY, strlen(STREAM_BOUNDARY));
    if (res == ESP_OK) {
      res = httpd_resp_send_chunk(req, partBuf, hlen);
    }
    if (res == ESP_OK) {
      res = httpd_resp_send_chunk(req, (const char*)fb->buf, fb->len);
    }
    esp_camera_fb_return(fb);

    if (res != ESP_OK) {
      break;
    }
  }
  return res;
}

static bool initCameraHardware() {
  camera_config_t cfg;
  memset(&cfg, 0, sizeof(cfg));
  cfg.ledc_channel = LEDC_CHANNEL_4;
  cfg.ledc_timer = LEDC_TIMER_2;
  cfg.pin_d0 = CAM_PIN_D0;
  cfg.pin_d1 = CAM_PIN_D1;
  cfg.pin_d2 = CAM_PIN_D2;
  cfg.pin_d3 = CAM_PIN_D3;
  cfg.pin_d4 = CAM_PIN_D4;
  cfg.pin_d5 = CAM_PIN_D5;
  cfg.pin_d6 = CAM_PIN_D6;
  cfg.pin_d7 = CAM_PIN_D7;
  cfg.pin_xclk = CAM_PIN_XCLK;
  cfg.pin_pclk = CAM_PIN_PCLK;
  cfg.pin_vsync = CAM_PIN_VSYNC;
  cfg.pin_href = CAM_PIN_HREF;
  cfg.pin_sccb_sda = CAM_PIN_SIOD;
  cfg.pin_sccb_scl = CAM_PIN_SIOC;
  cfg.pin_pwdn = CAM_PIN_PWDN;
  cfg.pin_reset = CAM_PIN_RESET;
  cfg.xclk_freq_hz = 20000000;
  cfg.pixel_format = PIXFORMAT_JPEG;
  cfg.grab_mode = CAMERA_GRAB_LATEST;

  if (psramFound()) {
    cfg.frame_size = FRAMESIZE_VGA;
    cfg.jpeg_quality = 12;
    cfg.fb_count = 2;
    cfg.fb_location = CAMERA_FB_IN_PSRAM;
  } else {
    cfg.frame_size = FRAMESIZE_QVGA;
    cfg.jpeg_quality = 14;
    cfg.fb_count = 1;
    cfg.fb_location = CAMERA_FB_IN_DRAM;
  }

  esp_err_t err = esp_camera_init(&cfg);
  if (err != ESP_OK) {
    Serial.printf("[图传] 未检测到摄像头硬件 (err=0x%x)，已安全跳过推流\n", err);
    return false;
  }
  Serial.printf("[图传] 摄像头就绪（PSRAM=%s）\n", psramFound() ? "是" : "否");
  return true;
}

void cameraStreamInit() {
  cameraReady = initCameraHardware();

  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.server_port = STREAM_HTTP_PORT;
  config.ctrl_port = 32769;
  config.core_id = 0;  // 固定在 Core 0，避免抢占 Core 1 UDP 控车主循环
  config.stack_size = 6144;

  if (httpd_start(&streamHttpd, &config) == ESP_OK) {
    httpd_uri_t streamUri = {
      .uri = "/stream",
      .method = HTTP_GET,
      .handler = streamHandler,
      .user_ctx = nullptr
    };
    httpd_uri_t rootUri = {
      .uri = "/",
      .method = HTTP_GET,
      .handler = streamHandler,
      .user_ctx = nullptr
    };
    httpd_register_uri_handler(streamHttpd, &streamUri);
    httpd_register_uri_handler(streamHttpd, &rootUri);
    Serial.printf("[图传] HTTP MJPEG 服务已监听端口 %d (/stream)\n", STREAM_HTTP_PORT);
  } else {
    Serial.println("[图传] HTTP 服务启动失败（不影响控车）");
  }
}
#else
void cameraStreamInit() {
  cameraReady = false;
  Serial.println("[图传] ENABLE_CAMERA=0，已跳过摄像头与 HTTP 图传服务启动");
}
#endif

bool cameraStreamIsReady() { return cameraReady; }
