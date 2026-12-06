# AmelTech Teachable Machine Connector

**AI Thinker ESP32-CAM ⟷ Google Teachable Machine (image models)**  ·  version 1.2.0

Open your ESP32-CAM's IP address in a browser and classify what the camera sees with your own Teachable Machine model. Start a scan from the **website button** or by typing **`image`** in the **Arduino Serial Monitor**. The result appears on **both**.

[![License: MIT](https://img.shields.io/badge/License-MIT-green.svg)](LICENSE)

---

## Table of contents

1. [How it works](#1-how-it-works)
2. [What you need](#2-what-you-need)
3. [Install the library](#3-install-the-library)
4. [Train your model](#4-train-your-model)
5. [Quick start (5 minutes)](#5-quick-start-5-minutes)
6. [Using it](#6-using-it)
7. [How accuracy is improved](#7-how-accuracy-is-improved)
8. [Settings: sketch, website and Serial Monitor](#8-settings-sketch-website-and-serial-monitor)
9. [Configuration reference](#9-configuration-reference)
10. [WiFi continuity, fast response and low heat](#10-wifi-continuity-fast-response-and-low-heat)
11. [Security and wireless upload (OTA)](#11-security-and-wireless-upload-ota)
12. [Project structure](#12-project-structure)
13. [Edit the website](#13-edit-the-website)
14. [HTTP endpoints](#14-http-endpoints)
15. [Troubleshooting](#15-troubleshooting)
16. [Publish on GitHub](#16-publish-on-github)
17. [About the author](#17-about-the-author)
18. [License](#18-license)

---

## 1. How it works

The ESP32 is too small to run a Teachable Machine (TensorFlow.js) model itself, so the work is split:

```
 Serial Monitor: "image"  ─┐   (or the website button / auto-scan)
                           ▼
┌──────────────┐  1. photo(s) (JPEG) ┌─────────────────────────┐
│ ESP32-CAM    │ ──────────────────► │ Browser (phone / PC)    │
│  • camera    │                     │  • Teachable Machine    │
│  • web server│ ◄────────────────── │    model runs here      │
│  • Serial    │  2. result text     │  • averages the photos  │
└──────────────┘                     │  • shows the result     │
       │ prints the result           └─────────────────────────┘
       ▼ in the Serial Monitor
```

* The ESP32-CAM serves the website from its own local IP, for example `http://192.168.1.50`.
* The browser fetches fresh photos from the camera, runs your model on them, shows the result and **sends it back**, so it is also printed in the Serial Monitor.
* The ESP32-CAM does **not** need internet. The **phone/PC does**, to download your model and the Teachable Machine scripts.

## 2. What you need

* AI Thinker ESP32-CAM (OV2640, with PSRAM)
* A good **5 V / 2 A** power supply (weak USB power is the #1 cause of resets)
* A USB-to-serial programmer, or an ESP32-CAM-MB base board
* Arduino IDE 2.x with the **esp32 board package by Espressif** (2.0.x or 3.x)
* A 2.4 GHz WiFi network (the ESP32 does not support 5 GHz)
* A Teachable Machine **image** model

**Arduino IDE board settings**

| Setting | Value |
|---|---|
| Board | **AI Thinker ESP32-CAM** |
| PSRAM | Enabled |
| Partition Scheme | Default (needed for OTA). Use *Huge APP* only if you see "sketch too big" and do not use OTA |
| Upload speed | 115200 |
| Serial Monitor | **115200 baud**, line ending *Newline* |

## 3. Install the library

1. Arduino IDE → **Sketch → Include Library → Add .ZIP Library…**
2. Pick `AmelTech_Teachable_Machine_Connector.zip`.
3. **File → Examples → AmelTech Teachable Machine Connector** and open an example.

No other libraries are needed. Everything used (camera, web server, WiFi, mDNS, OTA) ships with the ESP32 board package.

## 4. Train your model

1. Open <https://teachablemachine.withgoogle.com/> → **Image Project → Standard image model**.
2. Add your classes and samples. **Train with photos taken by the ESP32-CAM itself.** Use the website's **Save photo** button to collect them, in the same lighting, distance and angle you will use later.
3. Add a **Background / Nothing** class (an empty scene). This is the single biggest accuracy improvement for real-world use.
4. Click **Train Model**, then **Export Model → Tensorflow.js → Upload my model** and copy the **Shareable link**:
   `https://teachablemachine.withgoogle.com/models/AbCdEfGhI/`

## 5. Quick start (5 minutes)

Open the **BasicTeachableMachine** example and edit three lines:

```cpp
const char *WIFI_SSID    = "YOUR_WIFI_NAME";
const char *WIFI_PASS    = "YOUR_WIFI_PASSWORD";
const char *TM_MODEL_URL = "https://teachablemachine.withgoogle.com/models/XXXXXXXXX/";
```

```cpp
#include <AmelTechTMConnector.h>

AmelTechTMConnector tm;

void setup() {
  Serial.begin(115200);
  tm.setModelURL(TM_MODEL_URL);
  tm.begin(WIFI_SSID, WIFI_PASS);
}

void loop() {
  tm.loop();
}
```

Upload (hold **IO0 → GND** while uploading, then remove it and press **RST**), open the Serial Monitor at **115200 baud**:

```
============================================================
  AmelTech Teachable Machine Connector  (AI Thinker ESP32-CAM)
  Web app   : http://192.168.1.50
  Also at   : http://ameltech-cam.local
  Model URL : https://teachablemachine.withgoogle.com/models/XXXXXXXXX/
  WiFi      : "MyNetwork"  -52 dBm  channel 6  joined in 640 ms (fast connect)
  Accuracy  : BALANCED (1-3 photos) | uncertain below 60%
  Serial    : type 'image' to scan, 'help' for all commands
============================================================
```

Open that `http://…` address on a phone or PC **connected to the same WiFi**.

## 6. Using it

**From the website:** tap **Capture & Analyze**. You get the best match, a confidence bar per class, how many photos were used and how long it took. Other buttons: **Analyze again**, **Save photo**, and an upload box to test with any image. The page also keeps a **Recent scans** list.

**From the Serial Monitor:** type `image` and press Enter. The website must be open in a browser; it picks the request up within about 1 s. If no browser is open, open the website within 30 s and the scan runs automatically.

**Automatically:** set *Auto-scan* (website ⚙) or type `auto 10` to scan every 10 seconds while the website is open.

Both ways print the result in the Serial Monitor:

```
[AmelTech TM] Photo 640x480, 31245 bytes, 262 ms
[AmelTech TM] -------- RESULT --------
  Best match: Cat (97.3%)
  Photos    : 2 (agreeing 2/2) in 1180 ms
  All classes:
    - Cat: 97.3%
    - Dog: 2.1%
    - Background: 0.6%
[AmelTech TM] ------------------------
```

A low-confidence answer is clearly marked: `Best guess: Cat (48.2%)  <-- UNCERTAIN (below 60%)`.

**Serial commands**

| Command | What it does |
|---|---|
| `image` (or `capture`, `scan`) | Scan now |
| `ip` | Show the web app address |
| `url` / `url <link>` / `url reset` | Show / set / reset the Teachable Machine URL |
| `mode fast\|balanced\|accurate` | How many photos are averaged |
| `conf <0-100>` | Answers below this % are reported as UNCERTAIN |
| `auto <seconds>` / `auto off` | Scan automatically every N seconds (2 to 3600) |
| `history` | Last 10 results |
| `config` | Show all settings |
| `status` | WiFi, camera, memory, uptime |
| `wifi` | WiFi details: signal, drops and their reasons, known networks |
| `wifi scan` | List nearby networks |
| `wifi add <name>\|<password>` | Save a network (the strongest known one is used) |
| `wifi forget <name>` / `wifi forgetall` / `wifi reconnect` | Manage saved networks / reconnect now |
| `reset` | All settings back to the sketch defaults |
| `reboot` | Restart the ESP32-CAM |
| `help` | List commands |

**Auto-play audio:** enable it in the website ⚙. Browsers only allow speech after you have tapped the page once.

## 7. How accuracy is improved

Accuracy mostly comes from **your training images**, but the library removes everything that can make a good model look bad:

| Problem | What the library does |
|---|---|
| One noisy photo gives a wrong answer | **Adaptive multi-photo scan.** *Balanced* takes up to 3 photos and *Accurate* up to 5, averages the probabilities and **stops early** as soon as the averaged confidence reaches 90 % / 95 %. A clear object still costs just one photo. |
| Model unsure but still shows a name | **Uncertain flag** below a threshold (default 60 %) on the website, in the Serial Monitor and with `tm.lastUncertain()`. |
| Picture stretched before the model sees it | The model receives each photo at its **real pixel size**, never the CSS-resized preview. |
| Old frame from before the camera idled | Only **fresh** frames are used; stale ones are discarded. |
| Dark or green first photo after power-up | After wake-up the camera is **warmed up** so auto-exposure and white balance settle (`coldStartFrames`). |
| Object cut off at the edges | The model analyses the **centre square** of the picture. The website draws it as a dashed square on the photo, so keep your object inside it. |
| Slow first scan | The model is **preloaded and warmed up** when the page opens. |
| Library version mismatch | The page uses the official TensorFlow.js **1.3.1** and Teachable Machine **0.8** versions instead of `@latest`. |

Tips: train in the same light and distance you will use, add a Background class, avoid very dark scenes (or set `flashOnCapture = true`), and keep the camera steady.

## 8. Settings: sketch, website and Serial Monitor

Four settings can be changed at runtime: **Teachable Machine URL, accuracy mode, uncertain threshold, auto-scan**.

* The **sketch** provides the defaults (`tm.setModelURL(...)`, `tm.config.accuracyMode = ...`).
* The **website** (⚙ → Save Settings) and the **Serial Monitor** can override them. Overrides are saved in flash and survive reboots.
* If you **edit a default in the sketch and upload again, the sketch wins** and old overrides are cleared.
* **Reset to sketch defaults** (website) or `reset` (Serial) removes all overrides.

You can paste the model link with or without the trailing `/`, or even the full `…/model.json` link. It is cleaned up automatically.

## 9. Configuration reference

Set these **before** `tm.begin()`, for example `tm.config.frameSize = FRAMESIZE_SVGA;`

**Classification**

| Setting | Default | Meaning |
|---|---|---|
| `accuracyMode` | `AMELTM_BALANCED` | `AMELTM_FAST` (1 photo), `AMELTM_BALANCED` (1 to 3), `AMELTM_ACCURATE` (1 to 5) |
| `minConfidence` | `60` | Below this % the result is "uncertain" |
| `autoScanSec` | `0` | `0` = off, otherwise scan every 2 to 3600 s |

**Camera**

| Setting | Default | Meaning |
|---|---|---|
| `frameSize` | `FRAMESIZE_VGA` | `FRAMESIZE_QVGA` = coolest, `FRAMESIZE_SVGA` = sharpest |
| `jpegQuality` | `12` | 10 = best quality … 63 = smallest |
| `xclkMHz` | `20` | Camera clock. 20 = fast frames (the camera sleeps when idle). 10 = a little cooler |
| `cameraSleepSec` | `60` | Camera powers down after this idle time (`0` = never). The next scan wakes it in about 1 s |
| `coldStartFrames` | `5` | Frames discarded after power-up |
| `minCaptureGapMs` | `100` | Minimum time between two photos |
| `flashOnCapture` | `false` | White LED (GPIO 4) lights only during the photo |
| `hMirror` / `vFlip` | `false` | Mirror / flip the image |
| `brightness`, `contrast`, `saturation`, `aeLevel` | `0` | −2 … 2 |

**WiFi continuity**

| Setting | Default | Meaning |
|---|---|---|
| `wifiKeepAliveSec` | `20` | A tiny packet to the router keeps the link in its tables (0 = off) |
| `wifiRoaming` / `wifiRoamRSSI` | `true` / `-75` | Hop to a stronger access point of the same network when the signal is weaker than this (dBm) |
| `wifiAdaptiveTx` | `true` | More TX power only while the signal is weak |
| `wifiLowLatency` | `true` | Radio stays awake while the web app is open, modem-sleeps when idle |
| `wifiRestartAfterSec` | `600` | Last resort: reboot after this long offline (0 = never) |
| `apFallbackSec` | `0` | `0` = off. Otherwise open a **setup hotspot** after this many seconds offline |
| `apSSID` / `apPassword` | `""` / `""` | Hotspot name (empty = `AmelTech-CAM-XXXX`) and password (**8 to 63 characters, required**) |

**Network and power**

| Setting | Default | Meaning |
|---|---|---|
| `cpuMHz` | `160` | 80 = coolest, 240 = fastest |
| `txPower` | `WIFI_POWER_15dBm` | Use `WIFI_POWER_19_5dBm` for long range |
| `httpPort` | `80` | Web server port |
| `hostname` | `"ameltech-cam"` | For `http://ameltech-cam.local` and the OTA port name |
| `webUser` / `webPassword` | `"admin"` / `""` | Web login. Empty password = no login |
| `enableOTA` / `otaPassword` | `false` / `""` | Wireless sketch upload |
| `disableBrownout` | `false` | Only if the board resets from weak power |

**Functions:** `begin(ssid, pass)`, `begin()`, `loop()`, `addWiFi()`, `setModelURL()`, `setStaticIP()`, `onResult(cb)`, `requestImage()`, `setAccuracyMode()`, `setMinConfidence()`, `setAutoScan()`, `localURL()`, `modelURL()`, `lastLabel()`, `lastConfidence()`, `lastUncertain()`, `isConnected()`. See the **CustomSettings** and **WiFiRoamingHotspot** examples.

## 10. WiFi continuity, fast response and low heat

### 10.1 WiFi that stays connected

The WiFi code is a separate, **non-blocking state machine** (`AmelTMWiFi`). It reacts to WiFi events instead of polling, knows *why* a connection dropped, and never stops the Serial commands or the web server while reconnecting.

| Situation | What happens |
|---|---|
| **Boot** | WiFi starts connecting **at once** while the camera powers up, so both finish together. |
| **Fast connect** | The camera remembers the access point (name, BSSID, channel) in flash and joins it **directly without scanning**, usually in well under a second. If that access point is gone it falls back to a normal scan. |
| **Several networks** | Up to 4 networks in the sketch (`tm.addWiFi()`) plus up to 4 saved from the website. The camera scans and joins the **strongest known one**. |
| **Connection drops** | The same access point is re-joined **immediately**. If that fails, the retry waits 2, 4, 8, 16, then 30 s. On the 4th, 8th... failure the WiFi radio is reset. |
| **Wrong password** | Recognised from the error code. Retries are slowed to 15 s or more (routers can lock you out) and the Serial Monitor tells you to check the password. |
| **Silent link death** | A tiny keep-alive packet to the router every 20 s keeps the router's client tables fresh while the radio sleeps. |
| **Weak signal** | TX power is raised automatically only while the signal is weak. With a mesh or repeaters the camera **roams** to a stronger access point of the same network (only if it is clearly better, so it never ping-pongs). |
| **Offline for a long time** | Optional **setup hotspot** (below). Last resort: the board reboots after `wifiRestartAfterSec`. |
| **Everything is visible** | The website's WiFi panel and the `wifi` Serial command show signal, channel, join time, number of drops and the reason of the last drop, for example `beacon timeout (signal lost)`. |

**Fixed IP = fastest connect.** DHCP takes 1 to 3 s on many routers. `tm.setStaticIP(...)` removes that wait. Use an address outside your router's DHCP range.

### 10.2 Change WiFi without re-flashing

* **Website:** ⚙ → *WiFi connection* → **Scan**, pick or type a network, enter the password, **Save network**. Saved networks survive reboots and can be forgotten again.
* **Serial Monitor:** `wifi scan`, `wifi add MyNetwork|my-password`, `wifi forget MyNetwork`.
* **Setup hotspot** (opt-in): set `tm.config.apFallbackSec = 120;` and `tm.config.apPassword = "setup-1234";`. If no known network works for 2 minutes, the camera opens the WiFi **AmelTech-CAM-XXXX**. Join it with your phone, open `http://192.168.4.1`, open the WiFi panel and add your network. The hotspot closes by itself once the camera is back online and nobody is using it. While a phone is connected to the hotspot, the camera never interrupts it with reconnect attempts. Without a password of 8+ characters the hotspot is **not** started (no open camera hotspot).
* Your phone has no internet on the hotspot, so the website's AI scripts and icon font cannot load there. That is fine: the WiFi panel still works. After saving, reconnect your phone to your normal WiFi and open the camera's new address (shown in the Serial Monitor) or `http://ameltech-cam.local`.

Passwords are stored in the ESP32's flash and are never sent back to the browser.

### 10.3 Fast response

| What | How |
|---|---|
| **No hidden 200 ms stalls** | The web server sockets use **TCP_NODELAY**, so small replies leave at once instead of waiting for Nagle and delayed-ACK. Dead browsers free their socket within about 25 s (TCP keep-alive). |
| **Radio awake while you work** | A sleeping WiFi radio adds roughly 100 ms to every request. While the web app is **visible**, the radio stays awake; a few seconds after you close it (or the tab goes to the background) it goes back to modem sleep. |
| **Fast photos** | The camera clock is 20 MHz. In a burst of photos the next frame is already waiting (single-buffer driver), so photos 2 and 3 return almost immediately. Stale frames are dropped only after a pause. |
| **Pipelined scan** | While photo 1 is analysed, photo 2 is already travelling from the camera. Easy scans still stop after one photo. |
| **Quick commands** | The website checks the camera every 1 s (4 s in a background tab, which also stays out of the way of the radio). Results and Serial commands are handled within about 5 ms. |
| **Small page** | The website is **gzip-compressed (about 12 KB in total)**, cached with **ETag** (tiny 304 replies), and the model is preloaded and warmed up. |
| **Parallel boot** | WiFi connects while the camera initialises. |

### 10.4 Low heat and stable connections

* No video streaming: photos are taken only when needed. The camera pipeline idles between photos, and **the camera powers down after 60 s without a scan** (`cameraSleepSec`). The first scan after that takes about 1 to 2 s longer.
* CPU 160 MHz, reduced TX power (raised only for weak signals), `loop()` yields the CPU, flash LED off by default.
* The radio is awake only while the web app is in use. With the page open all day it stays awake, which is warmer. Close the page when you do not need it, or set `wifiLowLatency = false` to always allow modem sleep (about 100 ms slower responses).
* The web server handles **one request at a time**, so two browsers can never fight over the camera. It allows 4 sockets, drops stale connections, and a mutex guards the camera. Auto-scan counts from the end of the last scan, so scans never pile up.
* Use a proper **5 V / 2 A** supply and a short, thick USB cable. Add a small **heatsink** on the ESP32 module if your case is closed. Auto-scan every 5 s or more is recommended.

> No board can promise it will *never* get warm. The ESP32 is always a little warm with WiFi on. These settings keep it as cool as the hardware allows.

## 11. Security and wireless upload (OTA)

**Web login:** set `tm.config.webPassword = "your-password";` and the website, photos and API ask for a login (user `admin`, change with `webUser`). Use it if other people share your WiFi. HTTP Basic login is sent unencrypted on your local network, so do not reuse an important password.

**OTA:** set `tm.config.enableOTA = true;` and `tm.config.otaPassword = "...";`. After the first USB upload, choose **Tools → Port → "ameltech-cam at …"** and upload without cables. This needs a partition scheme with OTA space (the default has it). See the **SecureAutoScan** example.

## 12. Project structure

```
AmelTech_Teachable_Machine_Connector/
├─ library.properties        Arduino library metadata
├─ keywords.txt  LICENSE  README.md  CHANGELOG.md
├─ src/
│  ├─ AmelTechTMConnector.h   public API (include this)
│  ├─ AmelTechTMConnector.cpp WiFi, OTA, results, history
│  ├─ AmelTMWeb.cpp           HTTP server, login, endpoints
│  ├─ AmelTMSerial.cpp        Serial Monitor commands
│  ├─ AmelTMWiFi.h/.cpp       WiFi manager: fast connect, many networks, recovery, roaming, hotspot
│  ├─ AmelTMCamera.h/.cpp     power, warm-up, fresh frames, idle sleep
│  ├─ AmelTMSettings.h/.cpp   URL / mode / threshold / auto-scan in flash
│  ├─ AmelTMConfig.h          every setting and default
│  ├─ AmelTMUtil.h            small pure helpers
│  └─ AmelTechTMWebUI.h       the web app (generated)
├─ examples/                  BasicTeachableMachine, CustomSettings, SecureAutoScan, WiFiRoamingHotspot
└─ extras/
   ├─ web/                    index.html, style.css, script.js, build_webui.py
   └─ tests/                  run_tests.sh + host tests (no hardware needed)
```

## 13. Edit the website

The website source is in `extras/web/`. After editing, rebuild the version stored in the library:

```bash
cd extras/web
python3 build_webui.py
```

This gzips the three files into `src/AmelTechTMWebUI.h`. Upload the sketch again to apply. To check everything after a change, run `sh extras/tests/run_tests.sh` on a PC (needs `g++` and Node 18+). It compiles all modules against a stub ESP32 API and runs the helper, settings, **WiFi state-machine** (simulated radio, clock and access points) and **web scan** tests. No ESP32 is needed.

## 14. HTTP endpoints

| Endpoint | Method | Purpose |
|---|---|---|
| `/` | GET | The web app |
| `/capture` | GET | One fresh JPEG (use it anywhere: `<img src="http://IP/capture">`) |
| `/api/state` | GET | Status JSON: `run`, `url`, `mode`, `minc`, `auto`, `cam`, `rssi`, `heap`, `v` |
| `/api/config` | POST | `url=`, `mode=0..2`, `minc=0..100`, `auto=0\|2..3600`, or `reset=1` |
| `/api/result` | POST | Classification result sent by the web app |
| `/api/wifi` | GET | WiFi status, statistics, saved networks (names only), last scan |
| `/api/wifi` | POST | `scan=1`, `add=1&ssid=..&pass=..`, `forget=<name>`, `forgetall=1`, `connect=1` |

## 15. Troubleshooting

| Problem | Fix |
|---|---|
| `camera init failed` / random resets | Use a better 5 V / 2 A supply, check the camera ribbon, and make sure PSRAM is enabled. Try `tm.config.disableBrownout = true;` last. |
| Cannot connect to WiFi | Use a **2.4 GHz** network and check the name and password (case-sensitive). Type `wifi` in the Serial Monitor: it shows the reason (for example *wrong password?* or *network not found*). |
| Camera drops off the WiFi now and then | Check the signal with `wifi` (better than about -75 dBm). Add a second network or move closer. Keep `wifiKeepAliveSec` on. A fixed IP (`setStaticIP`) helps too. |
| New place, no WiFi, no cable | Enable the setup hotspot (`apFallbackSec`, `apPassword`), join it with a phone, open `http://192.168.4.1` and add the network. |
| Responses feel slow | Keep `wifiLowLatency = true` and the web app visible. A weak signal is the usual cause. Check `wifi`. |
| Page does not open | The phone/PC must be on the **same WiFi**. Disable "AP/client isolation" in the router. Type `http://` yourself, because some browsers add `https://`. |
| "Teachable Machine library did not load" | The phone/PC needs internet access. The ESP32 only serves the page. |
| "Could not load the model" | Check the URL. The model must be uploaded (*Upload my model*), shared, and be an **Image** project. |
| Typing `image` does nothing | Open the website first. Set the Serial Monitor line ending to *Newline*. Baud must be 115200. |
| Result often "uncertain" | Retrain with ESP32-CAM photos and a Background class, add light, or lower `conf`. |
| First scan after a pause is slow | The camera was asleep. Set `cameraSleepSec = 0` to keep it awake. |
| Audio does not play on a serial request | Tap the page once. Browsers block speech until you interact with it. |
| Image upside down | `tm.config.vFlip = true;` and/or `tm.config.hMirror = true;` |
| Login box keeps returning | Wrong password. It is the `webPassword` in your sketch (max 64 characters). |
| OTA port not listed | Enable `enableOTA`, keep the PC on the same network, and restart the Arduino IDE. |

## 16. Publish on GitHub

1. Create a new GitHub repository, for example `AmelTech-Teachable-Machine-Connector`.
2. Upload **the contents** of this folder (so `library.properties` is in the repository root).
3. Edit `url=` in `library.properties` to point to your repository.
4. Create a **Release** (tag `v1.1.0`) or use **Code → Download ZIP**. The ZIP installs with *Add .ZIP Library*.

## 17. About the author

**Amel Shaju**: electronics, ESP32 and AI projects.

* ▶️ YouTube, **AmelTech Lab's**: <https://youtube.com/@ameltechlabs>
* 💼 LinkedIn, **Amel Shaju**: <https://www.linkedin.com/in/amel-shaju-346231329>

If this library helped you, please ⭐ star the repository and subscribe on YouTube.

## 18. License

Released under the **MIT License**. See [LICENSE](LICENSE). © 2026 Amel Shaju (AmelTech Lab's).

Teachable Machine and TensorFlow.js are products of Google and are used through their public CDN. This project is not affiliated with Google.
