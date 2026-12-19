#ifndef MOCK_PREFS_H
#define MOCK_PREFS_H
#include "Arduino.h"
#include <map>
class Preferences {
public:
    static std::map<std::string, std::vector<uint8_t>>& store() { static std::map<std::string, std::vector<uint8_t>> s; return s; }
    bool begin(const char* ns, bool) { ns_ = ns; return true; }
    uint8_t getUChar(const char* k, uint8_t d) { auto it = store().find(key(k)); return it == store().end() ? d : it->second[0]; }
    size_t putUChar(const char* k, uint8_t v) { store()[key(k)] = std::vector<uint8_t>(1, v); return 1; }
    size_t getBytes(const char* k, void* buf, size_t n) {
        auto it = store().find(key(k)); if (it == store().end()) return 0;
        size_t c = it->second.size() < n ? it->second.size() : n; memcpy(buf, it->second.data(), c); return c;
    }
    size_t putBytes(const char* k, const void* buf, size_t n) {
        const uint8_t* p = (const uint8_t*)buf; store()[key(k)] = std::vector<uint8_t>(p, p + n); return n;
    }
    bool isKey(const char* k) { return store().count(key(k)) > 0; }
    bool remove(const char* k) { return store().erase(key(k)) > 0; }
private:
    std::string key(const char* k) { return ns_ + "/" + k; }
    std::string ns_;
};
#endif
