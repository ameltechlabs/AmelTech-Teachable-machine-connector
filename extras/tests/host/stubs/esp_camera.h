#pragma once
#include "Arduino.h"
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_FAIL -1
typedef enum { FRAMESIZE_QVGA, FRAMESIZE_CIF, FRAMESIZE_VGA, FRAMESIZE_SVGA, FRAMESIZE_XGA, FRAMESIZE_UXGA } framesize_t;
typedef enum { PIXFORMAT_JPEG } pixformat_t;
typedef enum { CAMERA_GRAB_WHEN_EMPTY, CAMERA_GRAB_LATEST } camera_grab_mode_t;
typedef enum { CAMERA_FB_IN_PSRAM, CAMERA_FB_IN_DRAM } camera_fb_location_t;
typedef enum { LEDC_CHANNEL_0 } ledc_channel_t;
typedef enum { LEDC_TIMER_0 } ledc_timer_t;
typedef struct {
  int pin_pwdn, pin_reset, pin_xclk;
  union { int pin_sccb_sda; int pin_sscb_sda; };
  union { int pin_sccb_scl; int pin_sscb_scl; };
  int pin_d7, pin_d6, pin_d5, pin_d4, pin_d3, pin_d2, pin_d1, pin_d0, pin_vsync, pin_href, pin_pclk;
  int xclk_freq_hz; ledc_timer_t ledc_timer; ledc_channel_t ledc_channel;
  pixformat_t pixel_format; framesize_t frame_size; int jpeg_quality; size_t fb_count;
  camera_fb_location_t fb_location; camera_grab_mode_t grab_mode;
} camera_config_t;
typedef struct { uint8_t *buf; size_t len; size_t width; size_t height; } camera_fb_t;
typedef struct sensor {
  int (*set_whitebal)(struct sensor *, int); int (*set_awb_gain)(struct sensor *, int); int (*set_exposure_ctrl)(struct sensor *, int);
  int (*set_aec2)(struct sensor *, int); int (*set_gain_ctrl)(struct sensor *, int); int (*set_lenc)(struct sensor *, int);
  int (*set_bpc)(struct sensor *, int); int (*set_wpc)(struct sensor *, int); int (*set_hmirror)(struct sensor *, int); int (*set_vflip)(struct sensor *, int);
  int (*set_brightness)(struct sensor *, int); int (*set_contrast)(struct sensor *, int); int (*set_saturation)(struct sensor *, int); int (*set_ae_level)(struct sensor *, int);
} sensor_t;
esp_err_t esp_camera_init(const camera_config_t *); esp_err_t esp_camera_deinit(); camera_fb_t *esp_camera_fb_get();
void esp_camera_fb_return(camera_fb_t *); sensor_t *esp_camera_sensor_get();
