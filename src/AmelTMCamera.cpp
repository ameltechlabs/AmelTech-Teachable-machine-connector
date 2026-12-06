#include "AmelTMCamera.h"

#define FLASH_LED_PIN 4
#define LOCK_WAIT_MS 10000

bool AmelTMCamera::begin() {
  if (!_lock) _lock = xSemaphoreCreateMutex();
  pinMode(FLASH_LED_PIN, OUTPUT);
  digitalWrite(FLASH_LED_PIN, LOW);
  return wake();
}

bool AmelTMCamera::wake() {
  if (!_lock) _lock = xSemaphoreCreateMutex();
  if (xSemaphoreTake(_lock, pdMS_TO_TICKS(LOCK_WAIT_MS)) != pdTRUE) return false;
  if (!_ready) initHW(_cfg->coldStartFrames);
  bool ok = _ready;
  _lastUse = millis();
  xSemaphoreGive(_lock);
  return ok;
}

// Powers the sensor and its 10 MHz clock down when nobody is scanning: this is the biggest
// "idle heat" saver. The next photo wakes it again (about 1 s).
void AmelTMCamera::sleepIfIdle() {
  if (!_ready || _cfg->cameraSleepSec == 0) return;
  if (millis() - _lastUse < (uint32_t)_cfg->cameraSleepSec * 1000UL) return;
  if (xSemaphoreTake(_lock, 0) != pdTRUE) return;   // busy -> try again next loop
  if (_ready) {
    esp_camera_deinit();
    _ready = false;
    Serial.println(AMELTM_TAG "Camera asleep (idle). It wakes automatically on the next scan.");
  }
  xSemaphoreGive(_lock);
}

bool AmelTMCamera::initHW(int warmupFrames) {
  if (_ready) {
    esp_camera_deinit();
    _ready = false;
  }

  camera_config_t c = {};
  c.ledc_channel = LEDC_CHANNEL_0;
  c.ledc_timer = LEDC_TIMER_0;
  // AI Thinker ESP32-CAM pin map
  c.pin_d0 = 5;  c.pin_d1 = 18; c.pin_d2 = 19; c.pin_d3 = 21;
  c.pin_d4 = 36; c.pin_d5 = 39; c.pin_d6 = 34; c.pin_d7 = 35;
  c.pin_xclk = 0; c.pin_pclk = 22; c.pin_vsync = 25; c.pin_href = 23;
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  c.pin_sccb_sda = 26; c.pin_sccb_scl = 27;
#else
  c.pin_sscb_sda = 26; c.pin_sscb_scl = 27;
#endif
  c.pin_pwdn = 32;
  c.pin_reset = -1;
  c.xclk_freq_hz = _cfg->xclkMHz * 1000000;
  c.pixel_format = PIXFORMAT_JPEG;
  c.jpeg_quality = _cfg->jpegQuality;
  c.fb_count = 1;                          // one buffer: the pipeline idles between photos (cooler)
  c.grab_mode = CAMERA_GRAB_WHEN_EMPTY;

  bool ps = psramFound();
  c.fb_location = ps ? CAMERA_FB_IN_PSRAM : CAMERA_FB_IN_DRAM;
  c.frame_size = _cfg->frameSize;
  if (!ps && c.frame_size > FRAMESIZE_SVGA) c.frame_size = FRAMESIZE_SVGA;

  esp_err_t err = esp_camera_init(&c);
  if (err != ESP_OK) {
    Serial.printf(AMELTM_TAG "esp_camera_init failed (0x%x). Check the 5V supply, ribbon cable and PSRAM setting.\n",
                  (unsigned)err);
    return false;
  }
  _ready = true;

  sensor_t *s = esp_camera_sensor_get();
  if (s) {
    s->set_whitebal(s, 1);
    s->set_awb_gain(s, 1);
    s->set_exposure_ctrl(s, 1);
    s->set_aec2(s, 1);                      // better exposure in dim light
    s->set_gain_ctrl(s, 1);
    s->set_lenc(s, 1);                      // lens shading correction
    s->set_bpc(s, 1);
    s->set_wpc(s, 1);
    s->set_brightness(s, _cfg->brightness);
    s->set_contrast(s, _cfg->contrast);
    s->set_saturation(s, _cfg->saturation);
    s->set_ae_level(s, _cfg->aeLevel);
    s->set_hmirror(s, _cfg->hMirror ? 1 : 0);
    s->set_vflip(s, _cfg->vFlip ? 1 : 0);
  }

  // After power-up the first frames have unsettled exposure and colour: throw them away.
  for (int i = 0; i < warmupFrames; i++) {
    camera_fb_t *fb = esp_camera_fb_get();
    if (fb) esp_camera_fb_return(fb);
  }
  _lastUse = millis();
  return true;
}

camera_fb_t *AmelTMCamera::grab() {
  if (!_lock) _lock = xSemaphoreCreateMutex();
  if (xSemaphoreTake(_lock, pdMS_TO_TICKS(LOCK_WAIT_MS)) != pdTRUE) return nullptr;

  bool justPoweredUp = false;
  if (!_ready) {
    if (!initHW(_cfg->coldStartFrames)) {
      xSemaphoreGive(_lock);
      return nullptr;
    }
    justPoweredUp = true;
  }

  int discard = 0;
  if (!justPoweredUp) {
    uint32_t idle = millis() - _lastUse;
    if (idle < _cfg->minCaptureGapMs) {
      delay(_cfg->minCaptureGapMs - idle);
      idle = millis() - _lastUse;
    }
    // With ONE buffer the driver captures a frame right after every release and then waits. So in a
    // burst of photos the next frame is already there and is fresh (taken after the previous photo):
    // return it at once = very fast. Only after a pause is that waiting frame old, so drop it first
    // (and one more after a long pause so auto-exposure has settled).
    discard = idle > 3000 ? 2 : (idle > 800 ? 1 : 0);
  }

  if (_cfg->flashOnCapture) digitalWrite(FLASH_LED_PIN, HIGH);
  for (int i = 0; i < discard; i++) {
    camera_fb_t *old = esp_camera_fb_get();
    if (old) esp_camera_fb_return(old);
  }
  camera_fb_t *fb = esp_camera_fb_get();
  if (_cfg->flashOnCapture) digitalWrite(FLASH_LED_PIN, LOW);

  if (fb) {
    _fails = 0;
    return fb;                              // lock stays held until release()
  }

  if (++_fails >= 3) {
    Serial.println(AMELTM_TAG "Camera stopped answering - re-initialising it...");
    _fails = 0;
    if (!initHW(_cfg->coldStartFrames)) {
      Serial.println(AMELTM_TAG "Camera could not recover - restarting the board.");
      delay(300);
      ESP.restart();
    }
  }
  xSemaphoreGive(_lock);
  return nullptr;
}

void AmelTMCamera::release(camera_fb_t *fb) {
  if (fb) esp_camera_fb_return(fb);         // give the buffer back at once -> the camera idles
  _lastUse = millis();
  xSemaphoreGive(_lock);
}
