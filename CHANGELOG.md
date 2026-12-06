# Changelog

## 1.2.0 - WiFi continuity and fast response

**WiFi (new `AmelTMWiFi` module: an event-driven, non-blocking state machine)**
* **Fast connect:** the access point (BSSID + channel) is remembered in flash and joined directly, skipping the scan.
* **Several networks:** `addWiFi()` in the sketch (up to 4) plus up to 4 saved from the website or Serial Monitor; the strongest known one is joined. `begin()` without arguments is now allowed.
* **Smarter recovery:** instant re-join after a drop, then 2 / 4 / 8 / 16 / 30 s back-off, WiFi radio reset on every 4th failure, wrong-password detection (slow retries + hint), reboot only as a last resort (`wifiRestartAfterSec`).
* **Reasons are decoded** (beacon timeout, network not found, authentication failed ...) and shown in the Serial Monitor and the website.
* **Keep-alive** packet to the router, **roaming** to a stronger access point of the same network, **adaptive TX power**.
* **Setup hotspot** (opt-in, password required) and a **WiFi panel** on the website: scan, add, forget, reconnect, statistics.
* WiFi connects **in parallel** with the camera start-up.
* Fixed during development: the echo of our own `disconnect()` is now recognised by its reason code, so genuine fast failures are handled immediately instead of after a timeout.

**Response time**
* **TCP_NODELAY** and TCP keep-alive on every web connection (removes Nagle / delayed-ACK stalls, frees dead sockets).
* **Radio awake only while the web app is visible** (modem sleep adds about 100 ms per request); background tabs tell the camera (`?h=1`) so they do not keep it awake.
* Camera: 20 MHz clock (the camera sleeps when idle anyway), 100 ms minimum gap, and the frame that is already waiting is reused in photo bursts (stale frames are dropped only after a pause).
* Website: **pipelined** photo fetching (the next photo travels while the current one is analysed), 1 s status poll.

**Structure and tests**
* WiFi logic moved out of the connector into its own module; `AmelTMWeb.cpp` gained `/api/wifi`.
* `extras/tests/run_tests.sh` runs everything on a PC: compile checks, helper + settings tests, an 18-scenario **WiFi state-machine simulation** (fake clock, radio, scan results and events) and the web scan / WiFi-panel tests.
* New example: `WiFiRoamingHotspot`.

Compatible with v1.1 sketches (public API unchanged, `begin(ssid, pass)` still works). Not yet tested on real hardware: please report anything unexpected together with the Serial Monitor output.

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
