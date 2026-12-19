#!/bin/sh
# Host-side build + test of SIH for both chips and a matrix of feature-flag
# configurations (no hardware, no Arduino core needed - cores are mocked).
set -e
cd "$(dirname "$0")"
SRC="../../src/SIH.cpp ../../src/SIH_Shell.cpp ../../src/SIH_WiFi.cpp ../../src/SIH_Menu.cpp"
OFF_ALL="-DSIH_ENABLE_SYSTEM_COMMANDS=0 -DSIH_ENABLE_HISTORY=0 -DSIH_ENABLE_TAB_COMPLETE=0 -DSIH_ENABLE_AUTH=0 -DSIH_ENABLE_RTOS=0"

run_cfg() {
  NAME="$1"; shift
  echo "== $NAME"
  for T in test_sih test_shell; do
    g++ -std=c++11 -Wall -Wextra -Wno-unused-parameter -pthread "$@" -I. -I../../src \
        $T.cpp mock_globals.cpp $SRC -o /tmp/sih_$T
    /tmp/sih_$T
  done
}

run_cfg "ESP32 default"                    -DESP32
run_cfg "ESP8266 default"                  -DESP8266
run_cfg "ESP32 no WiFi (RTOS owns WiFi)"   -DESP32   -DSIH_ENABLE_WIFI=0
run_cfg "ESP8266 no WiFi"                  -DESP8266 -DSIH_ENABLE_WIFI=0
run_cfg "ESP32 no menu, no autoreconnect"  -DESP32   -DSIH_ENABLE_MENU=0 -DSIH_ENABLE_WIFI_AUTORECONNECT=0
run_cfg "ESP32 minimal (everything off)"   -DESP32   -DSIH_ENABLE_WIFI=0 $OFF_ALL
run_cfg "ESP8266 minimal (everything off)" -DESP8266 -DSIH_ENABLE_WIFI=0 $OFF_ALL

echo "== flag-mismatch guard (sketch vs library flags must fail to link)"
mkdir -p /tmp/sihobj && rm -f /tmp/sihobj/*.o
for F in SIH SIH_Shell SIH_WiFi SIH_Menu; do g++ -std=c++11 -pthread -DESP32 -I. -I../../src -c ../../src/$F.cpp -o /tmp/sihobj/$F.o; done
if g++ -std=c++11 -pthread -DESP32 -DSIH_ENABLE_WIFI=0 -I. -I../../src test_shell.cpp mock_globals.cpp /tmp/sihobj/*.o -o /tmp/sih_mismatch 2>/tmp/sih_mismatch.log; then
  echo "FAIL: mismatched flags linked"; exit 1
fi
grep -q "SIH_build_flags_differ_between_sketch_and_library" /tmp/sih_mismatch.log && echo "mismatch correctly rejected"

echo "== language standards (syntax only)"
for STD in c++17 gnu++2b; do
  for T in ESP32 ESP8266; do
    g++ -std=$STD -Wall -Wextra -Wno-unused-parameter -D$T -I. -I../../src -fsyntax-only $SRC
  done
done
echo "ALL OK"
