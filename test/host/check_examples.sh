#!/bin/sh
# Compile-checks every example under several feature-flag configurations (host, mocked cores).
set -e
cd "$(dirname "$0")"
cat > /tmp/sih_example_stub.h <<'STUB'
#pragma once
#include "SIH.h"
#include <cstdio>
struct HostSerial : public Stream {
    size_t write(uint8_t c) override { putchar(c); return 1; }
    int available() override { return 0; } int read() override { return -1; } int peek() override { return -1; }
    void begin(uint32_t) {}
};
extern HostSerial Serial;
#define LED_BUILTIN 2
#define HIGH 1
#define LOW 0
#define OUTPUT 1
#define A0 0
inline void pinMode(int,int) {} inline void digitalWrite(int,int) {} inline int analogRead(int) { return 0; }
void setup(); void loop();
STUB
for DIR in ../../examples/*/; do
  EX=$(basename "$DIR")
  printf '#include "SIH.h"\nHostSerial Serial;\n#include "%s%s.ino"\nint main(){setup();loop();return 0;}\n' "$DIR" "$EX" > /tmp/sih_ex.cpp
  for CFG in "-DESP32" "-DESP8266" "-DESP32 -DSIH_ENABLE_WIFI=0" "-DESP8266 -DSIH_ENABLE_WIFI=0 -DSIH_ENABLE_AUTH=0" "-DESP32 -DSIH_ENABLE_MENU=0 -DSIH_ENABLE_RTOS=0"; do
    g++ -std=c++11 -Wall -Wextra -Wno-unused-parameter $CFG -I. -I../../src -I/tmp -fsyntax-only -include sih_example_stub.h /tmp/sih_ex.cpp
    echo "ok   $EX [$CFG]"
  done
done
