#!/bin/sh
# Host tests: no ESP32 needed. Needs g++ (C++17) and Node 18+.
#   sh extras/tests/run_tests.sh
set -e
cd "$(dirname "$0")/../.."
S=extras/tests/host/stubs
T=extras/tests/host

echo "== 1/5 compile every module against the stub ESP32 API (core 2.x and 3.x paths) =="
for MAJ in "" "-DESP_ARDUINO_VERSION_MAJOR=3"; do
  for f in src/*.cpp; do g++ -std=gnu++17 -fsyntax-only -Wall -Wextra -Wno-unused-parameter -I$S -Isrc $MAJ "$f"; done
done
for f in examples/*/*.ino; do g++ -std=gnu++17 -fsyntax-only -Wall -x c++ -I$S -Isrc "$f"; done
echo "ok"

echo "== 2/5 helpers + settings logic =="
g++ -std=gnu++17 -Wall -I$S -Isrc $T/settings_util_test.cpp $T/test_platform.cpp src/AmelTMSettings.cpp -o /tmp/ameltm_t_settings
/tmp/ameltm_t_settings

echo "== 3/5 WiFi state machine (simulated radio, clock and access points) =="
g++ -std=gnu++17 -Wall -Wno-unused-variable -I$S -Isrc $T/wifi_sim_test.cpp src/AmelTMWiFi.cpp -o /tmp/ameltm_t_wifi
/tmp/ameltm_t_wifi

echo "== 4/5 web scan algorithm + WiFi panel =="
node extras/tests/web_scan_test.js extras/web/script.js

echo "== 5/5 embedded web app is in sync with extras/web =="
python3 - <<'PY'
import gzip, re, sys
h = open('src/AmelTechTMWebUI.h').read()
for name, f in [('INDEX_HTML', 'index.html'), ('STYLE_CSS', 'style.css'), ('SCRIPT_JS', 'script.js')]:
    m = re.search(r'%s_GZ\[\] PROGMEM = \{(.*?)\};' % name, h, re.S)
    data = bytes(int(x, 16) for x in re.findall(r'0x([0-9a-f]{2})', m.group(1)))
    if gzip.decompress(data) != open('extras/web/' + f, 'rb').read():
        print(f, 'OUT OF SYNC - run: python3 extras/web/build_webui.py'); sys.exit(1)
print('in sync')
PY
echo "ALL CHECKS PASSED"
