# AmelTech Teachable Machine Connector

**AI Thinker ESP32-CAM ⟷ Google Teachable Machine (image models)**

Plug in your ESP32-CAM, open its IP address in a browser, and classify what the camera sees with your own Teachable Machine model. Start a scan from the **website button** or by typing **`image`** in the **Arduino Serial Monitor**. The result appears on **both**.

[![License: MIT](https://img.shields.io/badge/License-MIT-green.svg)](LICENSE)

---

## Table of contents

1. [How it works](#1-how-it-works)
2. [What you need](#2-what-you-need)
3. [Install the library](#3-install-the-library)
4. [Train your model](#4-train-your-model)
5. [Quick start (5 minutes)](#5-quick-start-5-minutes)
6. [Using it](#6-using-it)
7. [Change the Teachable Machine URL](#7-change-the-teachable-machine-url)
8. [Settings reference](#8-settings-reference)
9. [Speed, low heat and stable connection](#9-speed-low-heat-and-stable-connection)
10. [Edit the website](#10-edit-the-website)
11. [HTTP endpoints](#11-http-endpoints)
12. [Troubleshooting](#12-troubleshooting)
13. [Publish on GitHub](#13-publish-on-github)
14. [About the author](#14-about-the-author)
15. [License](#15-license)

---

## 1. How it works

The ESP32 is too small to run a Teachable Machine (TensorFlow.js) model itself, so the work is split:

```
 Serial Monitor: "image"  ─┐
                           ▼
┌──────────────┐  1. photo (JPEG)   ┌─────────────────────────┐
│ ESP32-CAM    │ ─────────────────► │ Browser (phone / PC)    │
│  • camera    │                    │  • Teachable Machine    │
│  • web server│ ◄───────────────── │    model runs here      │
│  • Serial    │  2. result text    │  • shows the result     │
└──────────────┘                    └─────────────────────────┘
       │ prints the result in the Serial Monitor
```

* The ESP32-CAM serves the website (`index.html`, `style.css`, `script.js`) from its own local IP, for example `http://192.168.1.50`.
* The browser fetches a fresh photo from the camera, runs your model on it, shows the result, and **sends the result back** so it is also printed in the Serial Monitor.
* The ESP32-CAM does **not** need internet. The **phone/PC does**, to download your model and the Teachable Machine scripts.

## 2. What you need

* AI Thinker ESP32-CAM (OV2640, with PSRAM)
* A good **5 V / 2 A** power supply (weak USB power is the #1 cause of resets)
* A USB-to-serial programmer, or an ESP32-CAM-MB base board
* Arduino IDE 2.x with the **esp32 board package by Espressif** (version 2.0.x or 3.x)
* A 2.4 GHz WiFi network. The ESP32 does not support 5 GHz.
* A Teachable Machine **image** model

**Arduino IDE board settings**

| Setting | Value |
|---|---|
| Board | **AI Thinker ESP32-CAM** |
| PSRAM | Enabled |
| Partition Scheme | Default (use *Huge APP* if you ever see a "sketch too big" error) |
| Upload speed | 115200 |
| Serial Monitor | **115200 baud** |

## 3. Install the library

**From the ZIP (recommended)**

1. Arduino IDE → **Sketch → Include Library → Add .ZIP Library…**
2. Pick `AmelTech_Teachable_Machine_Connector.zip`.
3. **File → Examples → AmelTech Teachable Machine Connector → BasicTeachableMachine**.

No other libraries are needed. Everything used (camera, web server, WiFi, mDNS) ships with the ESP32 board package.

## 4. Train your model

1. Open <https://teachablemachine.withgoogle.com/> → **Image Project → Standard image model**.
2. Add your classes and take or upload sample images. **For best accuracy, train with photos taken by the ESP32-CAM itself** (same lighting, distance and angle you will use later).
3. Click **Train Model**.
4. Click **Export Model → Tensorflow.js → Upload my model** and copy the **Shareable link**. It looks like:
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

Upload (hold **IO0 → GND** while uploading, then remove it and press **RST**), open the Serial Monitor at **115200 baud**, and you will see:

```
============================================================
  AmelTech Teachable Machine Connector  (AI Thinker ESP32-CAM)
  Web app   : http://172.163.1.43
  Also at   : http://ameltech-cam.local
  Model URL : https://teachablemachine.withgoogle.com/models/XXXXXXXXX/
  Serial    : type 'image' to capture + analyze, 'help' for more
============================================================
```

Open that `http://…` address on a phone or PC **connected to the same WiFi**.

## 6. Using it

**From the website:** tap **Capture & Analyze**. The camera takes a photo, your model classifies it, and the result is shown with confidence bars. You can also upload an image to test.

**From the Serial Monitor:** type `image` and press Enter (set the line ending to *Newline* or *Both NL & CR*). The website must be open in a browser. It picks up the request within about 1.5 seconds, takes the photo, and runs the model. If no browser is open when you type `image`, open the website within 30 seconds and it runs automatically.

Both ways print the result in the Serial Monitor:

```
[AmelTech TM] Photo captured 640x480, 31245 bytes, 238 ms
[AmelTech TM] -------- RESULT --------
  Best match: Cat (97.3%)
  All classes:
    - Cat: 97.3%
    - Dog: 2.1%
    - Background: 0.6%
[AmelTech TM] ------------------------
```

**Serial commands**

| Command | What it does |
|---|---|
| `image` (or `capture`, `scan`) | Take a photo and classify it |
| `ip` | Show the web app address |
| `url` | Show the current Teachable Machine URL |
| `url <link>` | Set a new Teachable Machine URL (saved in flash) |
| `url reset` | Go back to the URL written in the sketch |
| `status` | WiFi signal, memory, CPU speed, uptime |
| `reboot` | Restart the ESP32-CAM |
| `help` | List commands |

**Auto-play audio:** the website can speak the result. Enable it in the ⚙ settings. Browsers only allow speech after you have tapped the page once.

## 7. Change the Teachable Machine URL

There are three ways, and **the one you used last wins**:

1. **In the sketch:** `tm.setModelURL("https://teachablemachine.withgoogle.com/models/XXXX/");` When you edit this line and upload again, the new sketch URL replaces any older saved one.
2. **On the website:** ⚙ → *Teachable Machine URL* → **Save Settings**. It is stored in the ESP32-CAM's flash and survives reboots. Leave the box empty and save to go back to the sketch URL.
3. **In the Serial Monitor:** `url https://teachablemachine.withgoogle.com/models/XXXX/`

You can paste the link with or without the trailing `/`, or even the full `…/model.json` link. It is cleaned up automatically.

## 8. Settings reference

Set these **before** `tm.begin()`, for example `tm.config.frameSize = FRAMESIZE_SVGA;`

| Setting | Default | Meaning |
|---|---|---|
| `frameSize` | `FRAMESIZE_VGA` | Photo size. `FRAMESIZE_QVGA` = coolest, `FRAMESIZE_SVGA` = sharpest |
| `jpegQuality` | `12` | 10 = best quality … 63 = smallest file |
| `xclkMHz` | `10` | Camera clock. 20 = faster frames but warmer |
| `flashOnCapture` | `false` | White LED (GPIO 4) lights only during the photo |
| `hMirror` / `vFlip` | `false` | Mirror or flip the image |
| `cpuMHz` | `160` | 80 = coolest, 240 = fastest |
| `txPower` | `WIFI_POWER_15dBm` | WiFi power. Use `WIFI_POWER_19_5dBm` for long range |
| `httpPort` | `80` | Web server port |
| `hostname` | `"ameltech-cam"` | Name for `http://ameltech-cam.local` |
| `minCaptureGapMs` | `250` | Minimum time between two photos |
| `disableBrownout` | `false` | Turn on only if the board resets from weak power |

**Other functions:** `tm.setStaticIP(ip, gateway, subnet)`, `tm.onResult(callback)`, `tm.requestImage()`, `tm.localURL()`, `tm.modelURL()`, `tm.lastLabel()`, `tm.lastConfidence()`, `tm.isConnected()`. See the **CustomSettings** example.

## 9. Speed, low heat and stable connection

What the library does to keep the ESP32-CAM cool, fast and connected:

| Goal | How |
|---|---|
| **Low heat** | No video streaming. A photo is taken only when needed and the camera idles in between. CPU at 160 MHz, camera clock at 10 MHz, WiFi modem sleep and reduced TX power. `loop()` yields the CPU. The flash LED is off by default. |
| **Fast response** | The website is stored **gzip-compressed** (about 7.6 KB in total) and cached by the browser. The model is **pre-loaded** in the background when the page opens. A photo is a single small JPEG request. |
| **No lag** | The page asks the camera only a tiny status message every 1.5 s (4 s if the tab is hidden), backing off automatically if the connection drops. |
| **No overlapping connections** | The ESP-IDF web server handles one request at a time, so two browsers can never fight over the camera. It allows only 4 sockets and automatically drops stale connections. Timeouts of 5 s stop a stuck client from blocking others. |
| **Fresh, accurate photos** | Old frames are always discarded and an extra frame is skipped after idle, so auto-exposure and white balance have settled. You never classify a stale picture. |
| **Long-run stability** | WiFi auto-reconnect with a watchdog, camera auto re-initialisation, and a restart only after 5 minutes without WiFi. |
| **Matching AI libraries** | The website pins the official TensorFlow.js **1.3.1** + Teachable Machine **0.8** versions instead of `@latest`, which can break the model loader. |

**Tips**

* Use a proper **5 V / 2 A** supply and a short, thick USB cable.
* Add a small **heatsink** on the ESP32 module if your case is closed.
* Give the camera light. A dark scene lowers accuracy, and `flashOnCapture = true` can help.
* Accuracy mostly depends on **your training images**. Train with ESP32-CAM photos.

> No board can promise it will *never* get warm. The ESP32 is always a little warm when WiFi is on. These settings keep it as cool as the hardware allows.

## 10. Edit the website

The website source is in `extras/web/` (`index.html`, `style.css`, `script.js`). After editing, rebuild the version stored in the library:

```bash
cd extras/web
python3 build_webui.py
```

This gzips the three files into `src/AmelTechTMWebUI.h`. Upload the sketch again to apply.

## 11. HTTP endpoints

| Endpoint | Method | Purpose |
|---|---|---|
| `/` | GET | The web app |
| `/capture` | GET | Fresh JPEG photo |
| `/api/state` | GET | Status JSON (`run`, `url`, `rssi`, `heap`, `v`) |
| `/api/config` | POST | `url=<teachable machine link>` (empty = reset to sketch URL) |
| `/api/result` | POST | Classification result sent by the web app |

## 12. Troubleshooting

| Problem | Fix |
|---|---|
| `camera init failed` / random resets | Use a better 5 V / 2 A supply, check the camera ribbon, and make sure PSRAM is enabled. Try `tm.config.disableBrownout = true;` last. |
| Cannot connect to WiFi | Use a **2.4 GHz** network, check the name and password (case-sensitive). |
| Page does not open | The phone/PC must be on the **same WiFi**. Disable "AP/client isolation" in the router. Use the `http://` address shown in the Serial Monitor. Some browsers add `https://` automatically; type `http://` yourself. |
| "Teachable Machine library did not load" | The phone/PC needs internet access. The ESP32 only serves the page. |
| "Could not load model" | Check the URL. The model must be uploaded (*Upload my model*), shared, and be an **Image** project. |
| Typing `image` does nothing | Open the website first. Set the Serial Monitor line ending to *Newline*. Check that baud is 115200. |
| Audio does not play on a serial request | Tap the page once. Browsers block speech until you interact with the page. |
| Image upside down | `tm.config.vFlip = true;` and/or `tm.config.hMirror = true;` |
| Green or dark first photo | Raise the light level, or set `tm.config.xclkMHz = 20;` |
| Result looks wrong | Retrain with photos taken by the ESP32-CAM, in the same lighting and angle. |

## 13. Publish on GitHub

1. Create a new GitHub repository, for example `AmelTech-Teachable-Machine-Connector`.
2. Upload **the contents** of this folder (so `library.properties` is in the repository root).
3. Edit `url=` in `library.properties` to point to your repository.
4. Create a **Release** (tag `v1.0.0`) or use **Code → Download ZIP**. The ZIP installs with *Add .ZIP Library*.

## 14. About the author

**Amel Shaju**: electronics, ESP32 and AI projects.

* ▶️ YouTube, **AmelTech Lab's**: <https://youtube.com/@ameltechlabs>
* 💼 LinkedIn, **Amel Shaju**: <https://www.linkedin.com/in/amel-shaju-346231329>

If this library helped you, please ⭐ star the repository and subscribe on YouTube.

## 15. License

Released under the **MIT License**. See [LICENSE](LICENSE). © 2026 Amel Shaju (AmelTech Lab's).

Teachable Machine and TensorFlow.js are products of Google and are used through their public CDN. This project is not affiliated with Google.
