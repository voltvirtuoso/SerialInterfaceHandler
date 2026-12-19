#pragma once
#include "Arduino.h"
#include <mutex>
// Thread-safe scripted serial port: feed() queues RX bytes, take() drains captured TX.
struct MockSerial : public Stream {
    std::string in, out;
    uint32_t baud = 0;
    std::mutex m;
    void begin(uint32_t b) { baud = b; }
    size_t write(uint8_t c) override { std::lock_guard<std::mutex> l(m); out += (char)c; return 1; }
    int available() override { std::lock_guard<std::mutex> l(m); return (int)in.size(); }
    int read() override { std::lock_guard<std::mutex> l(m); if (in.empty()) return -1; int c = (uint8_t)in[0]; in.erase(0, 1); return c; }
    int peek() override { std::lock_guard<std::mutex> l(m); return in.empty() ? -1 : (uint8_t)in[0]; }
    void feed(const std::string& s) { std::lock_guard<std::mutex> l(m); in += s; }
    std::string take() { std::lock_guard<std::mutex> l(m); std::string r = out; out.clear(); return r; }
    std::string peekOut() { std::lock_guard<std::mutex> l(m); return out; }
};
