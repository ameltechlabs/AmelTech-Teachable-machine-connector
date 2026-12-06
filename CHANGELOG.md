# Changelog

## 1.1.0

**Accuracy**
* **Fixed: the model received a squashed picture.** The page fed the *visible* `<img>` to the model; CSS (`max-height`) distorted its width/height, so the centre-crop was computed on the wrong shape. Photos are now decoded into a detached `Image` and analysed at their real pixel size.
* **Adaptive multi-photo scan** (Fast / Balanced / Accurate): several photos are averaged, and the scan stops early once the averaged confidence is high enough, so easy scans stay fast while hard ones get more evidence.
* **"Uncertain" answers:** results below a confidence threshold (default 60 %) are flagged on the website, in the Serial Monitor and via `tm.lastUncertain()`.
* **Crop guide:** the website draws the centre square the model actually analyses.
* **Fresh photos only:** frames from before the camera idled are discarded; after a cold start the camera is warmed up (`coldStartFrames`) so auto-exposure has settled.
* Model is **warmed up** (first WebGL pass) right after loading, so the first real scan is not slow.
* Camera tuning: `brightness`, `contrast`, `saturation`, `aeLevel`.

**Efficiency / performance / heat**
* **Camera idle-sleep:** the sensor and its clock power down after `cameraSleepSec` (default 60 s) and wake automatically on the next scan.
* Static files use **ETag + 304** (the browser re-validates with a tiny reply instead of re-downloading).
* WiFi connects to the **strongest** access point (all-channel scan, sorted by signal).
* Auto-scan timer counts from the *end* of the last scan, so scans never pile up.

**Features**
* Settings (model URL, accuracy mode, uncertain threshold, auto-scan) editable on the **website** or in the **Serial Monitor**, saved in flash; sketch defaults win when you edit the sketch.
* **Auto-scan** every N seconds (`auto 10`).
* **Optional login** (HTTP Basic) and **optional OTA** wireless upload.
* **History:** last 10 results (Serial `history`) and a "Recent scans" list on the website.
* **Save photo** button, handy for collecting training images with the ESP32-CAM itself.
* New Serial commands: `mode`, `conf`, `auto`, `history`, `config`, `reset`.
* New API: `setAccuracyMode()`, `setMinConfidence()`, `setAutoScan()`, `lastUncertain()`.

**Structure**
* Split into modules: `AmelTMConfig.h`, `AmelTMCamera`, `AmelTMSettings`, `AmelTMUtil.h`, `AmelTMWeb.cpp`, `AmelTMSerial.cpp`, core connector.
* Camera access is guarded by a mutex; settings by a mutex; results are printed from `loop()` only.
* Website: textContent only (no HTML injection), timeouts on every request, `hidden` CSS fixed.

Compatible with v1.0 sketches (the public API is unchanged). Saved web overrides are cleared once on the first v1.1 boot.

**Tested:** helper functions and the settings logic (validation, atomic apply, persistence, sketch-default override) were unit-tested on a PC with simulated flash; the web scan algorithm was tested against a mock camera/model (`extras/tests/web_scan_test.js`); all sources compile cleanly against the ESP32 Arduino core 2.x and 3.x API. Please test on your own board and report problems.

## 1.0.0
* First release: ESP32-CAM web server, Teachable Machine classification in the browser, results in the Serial Monitor.
