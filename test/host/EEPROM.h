#ifndef MOCK_EEPROM_H
#define MOCK_EEPROM_H
#include "Arduino.h"
struct MockEeprom {
    std::vector<uint8_t> mem;
    int commits = 0;
    void begin(size_t n) { if (mem.size() < n) mem.resize(n, 0xFF); }
    template <typename T> T& get(int a, T& t) { memcpy(&t, &mem[a], sizeof(T)); return t; }
    template <typename T> const T& put(int a, const T& t) { memcpy(&mem[a], &t, sizeof(T)); return t; }
    uint8_t read(int a) { return mem[a]; }
    void write(int a, uint8_t v) { mem[a] = v; }
    bool commit() { commits++; return true; }
};
extern MockEeprom EEPROM;
#endif
