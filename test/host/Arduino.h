// Minimal host-side stand-in for the Arduino/ESP core APIs used by SIH.
// Only what SIH needs; behaviour is deterministic (fake clock).
#ifndef MOCK_ARDUINO_H
#define MOCK_ARDUINO_H
#include <cstdint>
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <cstdlib>
#include <ctime>
#include <cctype>
#include <string>
#include <vector>
#include <atomic>

#define F(x) (x)
#define PSTR(x) (x)

extern std::atomic<uint32_t> g_now;
inline uint32_t millis() { return g_now.load(); }
inline void delay(uint32_t ms) { g_now += ms; }
inline void yield() {}

class String {
public:
    String() {}
    String(const char* s) : s_(s ? s : "") {}
    String(char c) : s_(1, c) {}
    String(int v) : s_(std::to_string(v)) {}
    String(unsigned v) : s_(std::to_string(v)) {}
    String(long v) : s_(std::to_string(v)) {}
    String(unsigned long v) : s_(std::to_string(v)) {}
    String(const std::string& s) : s_(s) {}
    String& operator=(const char* s) { s_ = s ? s : ""; return *this; }
    unsigned length() const { return (unsigned)s_.size(); }
    const char* c_str() const { return s_.c_str(); }
    char charAt(unsigned i) const { return i < s_.size() ? s_[i] : 0; }
    String substring(unsigned from, int to = -1) const {
        if (from > s_.size()) return String();
        return String(to < 0 ? s_.substr(from) : s_.substr(from, to - from));
    }
    int indexOf(char c, unsigned from = 0) const { size_t p = s_.find(c, from); return p == std::string::npos ? -1 : (int)p; }
    int indexOf(const char* t, unsigned from = 0) const { size_t p = s_.find(t, from); return p == std::string::npos ? -1 : (int)p; }
    void remove(unsigned idx) { if (idx < s_.size()) s_.erase(idx); }
    void toLowerCase() { for (auto& c : s_) c = (char)tolower(c); }
    void trim() {
        size_t a = s_.find_first_not_of(" \t\r\n"); if (a == std::string::npos) { s_.clear(); return; }
        size_t b = s_.find_last_not_of(" \t\r\n"); s_ = s_.substr(a, b - a + 1);
    }
    bool equalsIgnoreCase(const String& o) const {
        if (o.s_.size() != s_.size()) return false;
        for (size_t i = 0; i < s_.size(); i++) if (tolower(s_[i]) != tolower(o.s_[i])) return false;
        return true;
    }
    long toInt() const { return atol(s_.c_str()); }
    void reserve(unsigned n) { s_.reserve(n); }
    String& operator+=(const String& o) { s_ += o.s_; return *this; }
    String& operator+=(char c) { s_ += c; return *this; }
    String& operator+=(const char* c) { s_ += c; return *this; }
    bool operator==(const String& o) const { return s_ == o.s_; }
    bool operator==(const char* o) const { return s_ == o; }
    bool operator!=(const String& o) const { return s_ != o.s_; }
    bool operator<(const String& o) const { return s_ < o.s_; }
    bool operator>(const String& o) const { return s_ > o.s_; }
    char operator[](unsigned i) const { return charAt(i); }
    const std::string& std() const { return s_; }
private:
    std::string s_;
};
inline String operator+(const String& a, const String& b) { String r(a); r += b; return r; }
inline String operator+(const char* a, const String& b) { String r(a); r += b; return r; }
inline String operator+(const String& a, const char* b) { String r(a); r += b; return r; }

class Print {
public:
    virtual ~Print() {}
    virtual size_t write(uint8_t c) = 0;
    size_t print(const char* s) { size_t n = 0; while (s && *s) n += write((uint8_t)*s++); return n; }
    size_t print(const String& s) { return print(s.c_str()); }
    size_t print(char c) { return write((uint8_t)c); }
    size_t print(int v) { return print(String(v)); }
    size_t print(unsigned v) { return print(String(v)); }
    size_t print(long v) { return print(String(v)); }
    size_t println() { return print("\r\n"); }
    size_t println(const char* s) { return print(s) + println(); }
    size_t println(const String& s) { return print(s) + println(); }
    size_t println(char c) { return print(c) + println(); }
    size_t println(int v) { return print(v) + println(); }
    size_t println(unsigned v) { return print(v) + println(); }
    size_t println(long v) { return print(v) + println(); }
    size_t printf(const char* fmt, ...) __attribute__((format(printf, 2, 3))) {
        char buf[512]; va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap); return print(buf);
    }
    size_t printf_P(const char* fmt, ...) __attribute__((format(printf, 2, 3))) {
        char buf[512]; va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap); return print(buf);
    }
    virtual void flush() {}
};

class Stream : public Print {
public:
    virtual int available() = 0;
    virtual int read() = 0;
    virtual int peek() = 0;
};

// ---- chip object ------------------------------------------------------------
struct MockEsp {
    const char* getChipModel() { return "ESP32-MOCK"; }
    int getChipRevision() { return 1; }
    int getChipCores() { return 2; }
    unsigned getCpuFreqMHz() { return 240; }
    unsigned getFlashChipSize() { return 4u * 1024 * 1024; }
    unsigned getFlashChipRealSize() { return 4u * 1024 * 1024; }
    unsigned getPsramSize() { return 0; }
    unsigned getFreeHeap() { return 200000; }
    unsigned getMinFreeHeap() { return 150000; }
    unsigned getChipId() { return 0xABCDEF; }
    String getResetReason() { return "Power on"; }
    void restart() { extern bool g_restarted; g_restarted = true; }
};
extern MockEsp ESP;
#endif
