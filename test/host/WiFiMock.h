#ifndef MOCK_WIFI_H
#define MOCK_WIFI_H
#include "Arduino.h"
#include <map>

typedef enum { WL_IDLE_STATUS = 0, WL_NO_SSID_AVAIL = 1, WL_SCAN_COMPLETED = 2, WL_CONNECTED = 3,
               WL_CONNECT_FAILED = 4, WL_CONNECTION_LOST = 5,
#if defined(ESP8266)
               WL_WRONG_PASSWORD = 6, WL_DISCONNECTED = 7
#else
               WL_DISCONNECTED = 6
#endif
} wl_status_t;
typedef enum { WIFI_OFF = 0, WIFI_STA = 1, WIFI_AP = 2 } WiFiMode_t;

#if defined(ESP32)
typedef enum { WIFI_AUTH_OPEN = 0, WIFI_AUTH_WEP, WIFI_AUTH_WPA_PSK, WIFI_AUTH_WPA2_PSK,
               WIFI_AUTH_WPA_WPA2_PSK, WIFI_AUTH_WPA2_ENTERPRISE } wifi_auth_mode_t;
#else
enum { ENC_TYPE_WEP = 5, ENC_TYPE_TKIP = 2, ENC_TYPE_CCMP = 4, ENC_TYPE_NONE = 7, ENC_TYPE_AUTO = 8 };
#endif

struct IPAddress { String s; String toString() const { return s; } };

struct MockAP { String pw; int rssi; uint8_t enc; int ch; };

class MockWiFi {
public:
    // test control
    std::map<std::string, MockAP> air;
    bool dropNow = false;
    int  beginCalls = 0;
    int  modeCalls = 0;

    void persistent(bool) {}
    void setHostname(const char* h) { host = h; }
    void hostname(const String& h) { host = h.c_str(); }
    void setAutoConnect(bool) {}
    void setAutoReconnect(bool) {}
    void mode(WiFiMode_t m) { mode_ = m; modeCalls++; }
    WiFiMode_t getMode() { return mode_; }
    void begin(const char* ssid, const char* pw = nullptr) {
        beginCalls++; target_ = ssid; pw_ = pw ? pw : ""; t0_ = millis(); connecting_ = true; connected_ = false;
    }
    void disconnect() { connecting_ = false; connected_ = false; }
    wl_status_t status() {
        if (dropNow) { dropNow = false; connected_ = false; connecting_ = false; }
        if (connected_) return WL_CONNECTED;
        if (!connecting_) return WL_DISCONNECTED;
        auto it = air.find(target_);
        if (it == air.end()) return (millis() - t0_ > 2000) ? WL_NO_SSID_AVAIL : WL_DISCONNECTED;
        if (millis() - t0_ < 800) return WL_DISCONNECTED;
        if (it->second.pw.std() != pw_) {
#if defined(ESP8266)
            return WL_WRONG_PASSWORD;
#else
            return WL_CONNECT_FAILED;
#endif
        }
        connected_ = true; connecting_ = false; return WL_CONNECTED;
    }
    String SSID() { return String(target_.c_str()); }
    String SSID(int i) { return String(scan_[i].first.c_str()); }
    int RSSI() { return air.count(target_) ? air[target_].rssi : 0; }
    int RSSI(int i) { return scan_[i].second.rssi; }
    uint8_t encryptionType(int i) { return scan_[i].second.enc; }
    int channel() { return 6; }
    int channel(int i) { return scan_[i].second.ch; }
    int scanNetworks(bool = false, bool = false) {
        scan_.clear();
        for (auto& kv : air) scan_.push_back(kv);
        delay(1200);
        return (int)scan_.size();
    }
    void scanDelete() { scan_.clear(); }
    IPAddress localIP() { return IPAddress{String("192.168.1.50")}; }
    String macAddress() { return String("AA:BB:CC:DD:EE:FF"); }
    std::string host;
private:
    WiFiMode_t mode_ = WIFI_OFF;
    std::string target_, pw_;
    uint32_t t0_ = 0;
    bool connecting_ = false, connected_ = false;
    std::vector<std::pair<std::string, MockAP>> scan_;
};
extern MockWiFi WiFi;
#endif
