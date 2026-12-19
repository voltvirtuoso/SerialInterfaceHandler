/**
 * @file SIH_WiFi.cpp - WiFi manager and credential storage (compiled out when SIH_ENABLE_WIFI=0)
 * @copyright MIT License
 */
#include "SIH.h"
#if SIH_ENABLE_WIFI

#include <algorithm>
#include <time.h>

namespace sihlib {

static const uint32_t EPOCH_VALID_AFTER = 1600000000UL;   // Sep 2020: anything earlier = clock not set

static uint32_t epochNow() {
    time_t t = time(nullptr);
    return (t > (time_t)EPOCH_VALID_AFTER) ? (uint32_t)t : 0;
}

static void copyString(char* dst, size_t capacity, const String& s) {
    memset(dst, 0, capacity);
    size_t n = s.length();
    if (n >= capacity) n = capacity - 1;
    memcpy(dst, s.c_str(), n);
}

// ============================================================================
// WiFiScanResult / NetworkCredential
// ============================================================================

bool WiFiScanResult::isOpen() const {
#if defined(ESP32)
    return encryptionType == WIFI_AUTH_OPEN;
#else
    return encryptionType == ENC_TYPE_NONE;
#endif
}

String WiFiScanResult::authName() const {
#if defined(ESP32)
    switch (encryptionType) {
        case WIFI_AUTH_OPEN:          return F("Open");
        case WIFI_AUTH_WEP:           return F("WEP");
        case WIFI_AUTH_WPA_PSK:       return F("WPA");
        case WIFI_AUTH_WPA2_PSK:      return F("WPA2");
        case WIFI_AUTH_WPA_WPA2_PSK:  return F("WPA/WPA2");
        case WIFI_AUTH_WPA2_ENTERPRISE: return F("WPA2-EAP");
        default:                      return F("Secured");
    }
#else
    switch (encryptionType) {
        case ENC_TYPE_NONE: return F("Open");
        case ENC_TYPE_WEP:  return F("WEP");
        case ENC_TYPE_TKIP: return F("WPA");
        case ENC_TYPE_CCMP: return F("WPA2");
        case ENC_TYPE_AUTO: return F("WPA/WPA2");
        default:            return F("Secured");
    }
#endif
}

NetworkCredential::NetworkCredential() {
    memset(ssid, 0, sizeof(ssid));
    memset(password, 0, sizeof(password));
    isValid = false;
    lastConnected = 0;
    connectionAttempts = 0;
    successfulConnections = 0;
}

void NetworkCredential::set(const String& ssidStr, const String& passwordStr) {
    copyString(ssid, sizeof(ssid), ssidStr);
    copyString(password, sizeof(password), passwordStr);
    isValid = true;
}

String NetworkCredential::getSSID() const     { return String(ssid); }
String NetworkCredential::getPassword() const { return String(password); }

// ============================================================================
// CredentialStore
// ============================================================================

CredentialStore::CredentialStore() : _ready(false), _count(0) {}

int CredentialStore::findNetworkIndex(const String& ssid) const {
    for (uint8_t i = 0; i < _count; i++) {
        if (_networks[i].isValid && strcmp(_networks[i].ssid, ssid.c_str()) == 0) return i;
    }
    return -1;
}

void CredentialStore::evictLeastUseful() {
    if (_count == 0) return;
    uint8_t victim = 0;
    for (uint8_t i = 1; i < _count; i++) {
        const NetworkCredential& a = _networks[i];
        const NetworkCredential& b = _networks[victim];
        if (a.successfulConnections < b.successfulConnections ||
            (a.successfulConnections == b.successfulConnections && a.lastConnected < b.lastConnected)) {
            victim = i;
        }
    }
    for (uint8_t i = victim; i + 1 < _count; i++) _networks[i] = _networks[i + 1];
    _count--;
    _networks[_count] = NetworkCredential();
}

bool CredentialStore::saveNetwork(const String& ssid, const String& password, bool commit) {
    if (!_ready || ssid.length() == 0) return false;
    int idx = findNetworkIndex(ssid);
    if (idx < 0) {
        if (_count >= MAX_NETWORKS) evictLeastUseful();
        idx = _count++;
        _networks[idx] = NetworkCredential();
    }
    _networks[idx].set(ssid, password);     // statistics of an existing entry are preserved
    if (commit) persist();
    return true;
}

bool CredentialStore::getNetwork(const String& ssid, NetworkCredential& credential) const {
    if (!_ready) return false;
    int idx = findNetworkIndex(ssid);
    if (idx < 0) return false;
    credential = _networks[idx];
    return true;
}

bool CredentialStore::removeNetwork(const String& ssid) {
    if (!_ready) return false;
    int idx = findNetworkIndex(ssid);
    if (idx < 0) return false;
    for (uint8_t i = (uint8_t)idx; i + 1 < _count; i++) _networks[i] = _networks[i + 1];
    _count--;
    _networks[_count] = NetworkCredential();
    persist();
    return true;
}

void CredentialStore::clearAllNetworks() {
    if (!_ready) return;
    _count = 0;
    for (size_t i = 0; i < MAX_NETWORKS; i++) _networks[i] = NetworkCredential();
    persist();
}

std::vector<NetworkCredential> CredentialStore::getAllNetworks() const {
    std::vector<NetworkCredential> result;
    for (uint8_t i = 0; i < _count; i++) {
        if (_networks[i].isValid) result.push_back(_networks[i]);
    }
    return result;
}

size_t CredentialStore::getNetworkCount() const { return _count; }

void CredentialStore::incrementConnectionAttempts(const String& ssid) {
    int idx = findNetworkIndex(ssid);
    if (idx >= 0) _networks[idx].connectionAttempts++;      // RAM only: avoids flash wear
}

void CredentialStore::markConnectionSuccessful(const String& ssid) {
    int idx = findNetworkIndex(ssid);
    if (idx < 0) return;
    _networks[idx].successfulConnections++;
    _networks[idx].connectionAttempts = 0;
    _networks[idx].lastConnected = epochNow();
    persist();
}

// ---- ESP32: NVS (Preferences) ----------------------------------------------
#if defined(ESP32)

static void nvsKey(char* key, size_t n, uint8_t i) { snprintf(key, n, "network_%u", (unsigned)i); }

bool CredentialStore::begin() {
    if (_ready) return true;
    if (!_prefs.begin(SIH_NVS_NAMESPACE, false)) return false;
    load();
    _ready = true;
    return true;
}

void CredentialStore::load() {
    _count = 0;
    uint8_t stored = _prefs.getUChar("network_count", 0);
    if (stored > MAX_NETWORKS) stored = 0;
    for (uint8_t i = 0; i < stored; i++) {
        char key[16];
        nvsKey(key, sizeof(key), i);
        NetworkCredential tmp;
        if (_prefs.getBytes(key, &tmp, sizeof(tmp)) != sizeof(tmp)) continue;
        tmp.ssid[SSID_MAX_LENGTH] = 0;
        tmp.password[PASSWORD_MAX_LENGTH] = 0;
        if (!tmp.isValid || tmp.ssid[0] == 0) continue;
        _networks[_count++] = tmp;
    }
}

void CredentialStore::persist() {
    char key[16];
    for (uint8_t i = 0; i < _count; i++) {
        nvsKey(key, sizeof(key), i);
        _prefs.putBytes(key, &_networks[i], sizeof(NetworkCredential));
    }
    for (uint8_t i = _count; i < MAX_NETWORKS; i++) {      // drop stale slots
        nvsKey(key, sizeof(key), i);
        if (_prefs.isKey(key)) _prefs.remove(key);
    }
    _prefs.putUChar("network_count", _count);
}

// ---- ESP8266: EEPROM --------------------------------------------------------
#else

namespace {
const uint32_t MAGIC_V1      = 0x5746434EUL;   // 'WFCN'  - SIH 1.x layout
const uint32_t MAGIC_V2      = 0x32484953UL;   // 'SIH2'
const uint16_t HEADER_SIZE   = 8;              // magic(4) count(1) version(1) pad(2)
const uint16_t V1_RECORDS_AT = 6;              // SIH 1.x started records at byte 6
}

bool CredentialStore::begin() {
    if (_ready) return true;
    EEPROM.begin(SIH_EEPROM_SIZE);
    load();
    _ready = true;
    return true;
}

void CredentialStore::load() {
    _count = 0;
    uint32_t magic = 0;
    EEPROM.get(SIH_EEPROM_OFFSET, magic);

    if (magic == MAGIC_V2) {
        uint8_t stored = EEPROM.read(SIH_EEPROM_OFFSET + 4);
        if (stored > MAX_NETWORKS) stored = 0;
        for (uint8_t i = 0; i < stored; i++) {
            NetworkCredential tmp;
            EEPROM.get(SIH_EEPROM_OFFSET + HEADER_SIZE + i * sizeof(NetworkCredential), tmp);
            tmp.ssid[SSID_MAX_LENGTH] = 0;
            tmp.password[PASSWORD_MAX_LENGTH] = 0;
            if (tmp.isValid && tmp.ssid[0]) _networks[_count++] = tmp;
        }
    } else if (magic == MAGIC_V1) {
        // Migrate a SIH 1.x layout. Its header write overlapped the first
        // record, so slot 0 is usually unreadable - anything valid is kept.
        uint8_t stored = EEPROM.read(SIH_EEPROM_OFFSET + 4);
        if (stored > MAX_NETWORKS) stored = 0;
        for (uint8_t i = 0; i < stored; i++) {
            NetworkCredential tmp;
            EEPROM.get(SIH_EEPROM_OFFSET + V1_RECORDS_AT + i * sizeof(NetworkCredential), tmp);
            tmp.ssid[SSID_MAX_LENGTH] = 0;
            tmp.password[PASSWORD_MAX_LENGTH] = 0;
            if (tmp.isValid && tmp.ssid[0]) _networks[_count++] = tmp;
        }
        persist();
    } else {
        persist();          // fresh chip: write an empty v2 header
    }
}

void CredentialStore::persist() {
    uint32_t magic = MAGIC_V2;
    EEPROM.put(SIH_EEPROM_OFFSET, magic);
    EEPROM.write(SIH_EEPROM_OFFSET + 4, _count);
    EEPROM.write(SIH_EEPROM_OFFSET + 5, 2);       // format version
    EEPROM.write(SIH_EEPROM_OFFSET + 6, 0);
    EEPROM.write(SIH_EEPROM_OFFSET + 7, 0);
    for (uint8_t i = 0; i < MAX_NETWORKS; i++) {
        NetworkCredential blank;
        const NetworkCredential& rec = (i < _count) ? _networks[i] : blank;
        EEPROM.put(SIH_EEPROM_OFFSET + HEADER_SIZE + i * sizeof(NetworkCredential), rec);
    }
    EEPROM.commit();
}
#endif

// ============================================================================
// WiFiManager
// ============================================================================

WiFiManager::WiFiManager()
    : _log(nullptr), _verbose(true),
#if defined(ESP32)
      _hostname("esp32-sih"),
#else
      _hostname("esp8266-sih"),
#endif
      _connectTimeout(SIH_DEFAULT_CONNECT_TIMEOUT_MS),
      _reconnectInterval(SIH_DEFAULT_RECONNECT_INTERVAL_MS),
      _autoReconnect(true), _managed(true), _userDisconnected(false), _wasConnected(false),
      _bg(BG_IDLE), _lastAttempt(0), _attemptStart(0), _queueIndex(0) {}

void WiFiManager::setHostname(const String& hostname) { if (hostname.length()) _hostname = hostname; }

bool WiFiManager::begin() {
    if (!_storage.begin()) return false;
    if (_managed) {
        WiFi.persistent(false);                 // we keep credentials ourselves: no flash writes by the WiFi stack
#if defined(ESP32)
        WiFi.setHostname(_hostname.c_str());    // must precede mode() on arduino-esp32 3.x
#else
        WiFi.hostname(_hostname);
        WiFi.setAutoConnect(false);
#endif
        WiFi.mode(WIFI_STA);
        WiFi.setAutoReconnect(false);           // reconnection is driven by update()
    }
    _wasConnected = (WiFi.status() == WL_CONNECTED);
    _lastAttempt = millis() - _reconnectInterval;   // first background attempt on the first update()
    return true;
}

bool WiFiManager::isStorageInitialized() { return _storage.begin(); }

void WiFiManager::log(const char* msg, const String& a, const String& b) {
    if (!_log || !_verbose) return;
    _log->print(msg);
    if (a.length()) _log->print(a);
    if (b.length()) _log->print(b);
    _log->println();
}

void WiFiManager::noteState(bool connected) {
    if (connected == _wasConnected) return;
    _wasConnected = connected;
    if (connected) { if (_onConnected) _onConnected(WiFi.SSID()); }
    else           { if (_onDisconnected) _onDisconnected(); }
}

String WiFiManager::statusText(int wlStatus) {
    switch (wlStatus) {
        case WL_CONNECTED:        return F("connected");
        case WL_NO_SSID_AVAIL:    return F("network not found");
        case WL_CONNECT_FAILED:   return F("connection failed (wrong password?)");
        case WL_CONNECTION_LOST:  return F("connection lost");
        case WL_DISCONNECTED:     return F("disconnected");
        case WL_IDLE_STATUS:      return F("idle");
#if defined(ESP8266)
        case WL_WRONG_PASSWORD:   return F("wrong password");
#endif
        default: return String("status ") + String(wlStatus);
    }
}

bool WiFiManager::validateCredentials(const String& ssid, const String& password, String& error) {
    if (ssid.length() == 0)              { error = F("SSID is empty"); return false; }
    if (ssid.length() > SSID_MAX_LENGTH) { error = F("SSID is longer than 32 bytes"); return false; }
    size_t n = password.length();
    if (n == 0) return true;                                   // open network
    if (n > PASSWORD_MAX_LENGTH)         { error = F("Password is longer than 64 characters"); return false; }
    if (n < 8)                           { error = F("Password must be at least 8 characters (WPA)"); return false; }
    if (n == 64) {
        for (size_t i = 0; i < n; i++) if (!isxdigit(password.charAt(i))) { error = F("A 64-character key must be hex digits"); return false; }
    } else if (n > 63) { error = F("Password must be 8-63 characters"); return false; }
    return true;
}

bool WiFiManager::scanNetworks(std::vector<WiFiScanResult>& results) {
    results.clear();
    if (WiFi.getMode() == WIFI_OFF) WiFi.mode(WIFI_STA);
    int n = WiFi.scanNetworks(false, true);           // blocking, include hidden
    if (n < 0) return false;                          // scan failed
    for (int i = 0; i < n; i++) {
        WiFiScanResult r;
        r.ssid = WiFi.SSID(i);
        r.rssi = WiFi.RSSI(i);
        r.encryptionType = (uint8_t)WiFi.encryptionType(i);
        r.channel = WiFi.channel(i);
        r.isHidden = (r.ssid.length() == 0);
        bool dup = false;
        if (!r.isHidden) {
            for (size_t k = 0; k < results.size(); k++) {          // keep strongest AP per SSID
                if (results[k].ssid == r.ssid) {
                    if (r.rssi > results[k].rssi) results[k] = r;
                    dup = true;
                    break;
                }
            }
        }
        if (!dup) results.push_back(r);
    }
    WiFi.scanDelete();
    std::sort(results.begin(), results.end(),
              [](const WiFiScanResult& a, const WiFiScanResult& b) { return a.rssi > b.rssi; });
    return true;
}

bool WiFiManager::connect(const String& ssid, const String& password, bool saveCredentials, Print* progress) {
    String err;
    if (!validateCredentials(ssid, password, err)) {
        if (progress) progress->println("Error: " + err);
        return false;
    }
    _userDisconnected = false;
    _bg = BG_IDLE;
    if (WiFi.getMode() == WIFI_OFF) WiFi.mode(WIFI_STA);

    if (progress) progress->println("Connecting to " + ssid + "...");
    _storage.incrementConnectionAttempts(ssid);
    WiFi.disconnect();
    noteState(false);
    delay(50);
    WiFi.begin(ssid.c_str(), password.length() ? password.c_str() : nullptr);

    uint32_t start = millis();
    uint32_t lastDot = start;
    int st = WiFi.status();
    while (millis() - start < _connectTimeout) {
        st = WiFi.status();
        if (st == WL_CONNECTED) break;
        if (st == WL_CONNECT_FAILED
#if defined(ESP8266)
            || st == WL_WRONG_PASSWORD
#endif
           ) break;
        if (progress && millis() - lastDot >= 500) { progress->print('.'); lastDot = millis(); }
        delay(50);
    }
    if (progress) progress->println();

    if (st == WL_CONNECTED) {
        if (saveCredentials) _storage.saveNetwork(ssid, password, false);
        _storage.markConnectionSuccessful(ssid);     // no-op for unsaved networks, one flash write otherwise
        if (progress) {
            progress->println("Connected to " + ssid);
            progress->println("IP address: " + WiFi.localIP().toString());
        }
        noteState(true);
        return true;
    }
    WiFi.disconnect();
    noteState(false);
    if (progress) progress->println("Failed to connect to " + ssid + ": " + statusText(st));
    return false;
}

void WiFiManager::disconnect() {
    _userDisconnected = true;          // stop background reconnects until the user asks again
    _bg = BG_IDLE;
    WiFi.disconnect();
    noteState(false);
}

std::vector<NetworkCredential> WiFiManager::sortedCredentials() const {
    std::vector<NetworkCredential> nets = _storage.getAllNetworks();
    std::sort(nets.begin(), nets.end(), [](const NetworkCredential& a, const NetworkCredential& b) {
        if (a.successfulConnections != b.successfulConnections) return a.successfulConnections > b.successfulConnections;
        return a.lastConnected > b.lastConnected;
    });
    return nets;
}

bool WiFiManager::autoConnect(Print* progress) {
    std::vector<NetworkCredential> nets = sortedCredentials();
    if (nets.empty()) {
        if (progress) progress->println(F("No saved WiFi credentials found"));
        return false;
    }
    for (size_t i = 0; i < nets.size(); i++) {
        if (connect(nets[i].getSSID(), nets[i].getPassword(), false, progress)) return true;
    }
    if (progress) progress->println(F("All stored networks failed"));
    return false;
}

#if SIH_ENABLE_WIFI_AUTORECONNECT
void WiFiManager::startBackgroundAttempt() {
    const NetworkCredential& n = _queue[_queueIndex];
    log("WiFi: trying ", n.getSSID());
    _storage.incrementConnectionAttempts(n.getSSID());
    WiFi.disconnect();
    WiFi.begin(n.ssid, n.password[0] ? n.password : nullptr);
    _bg = BG_TRYING;
    _attemptStart = millis();
}

#endif

void WiFiManager::update(bool allowBackground) {
    const uint32_t now = millis();
    const int st = WiFi.status();
    const bool connected = (st == WL_CONNECTED);

    if (connected != _wasConnected) {            // transition observed
        _lastAttempt = now;
        if (connected) {
            if (_bg == BG_TRYING) { _bg = BG_IDLE; _storage.markConnectionSuccessful(WiFi.SSID()); }
            if (allowBackground) log("WiFi: connected to ", WiFi.SSID(), " (" + WiFi.localIP().toString() + ")");
        } else {
            if (allowBackground) log("WiFi: connection lost");
        }
        noteState(connected);
    }
#if SIH_ENABLE_WIFI_AUTORECONNECT
    if (connected || !allowBackground || !_managed || !_autoReconnect || _userDisconnected) return;

    if (_bg == BG_IDLE) {
        if (now - _lastAttempt < _reconnectInterval) return;
        _queue = sortedCredentials();
        if (_queue.empty()) { _lastAttempt = now; return; }
        _queueIndex = 0;
        startBackgroundAttempt();
    } else {
        bool failed = (st == WL_CONNECT_FAILED)
#if defined(ESP8266)
                      || (st == WL_WRONG_PASSWORD)
#endif
                      ;
        if (failed || now - _attemptStart >= _connectTimeout) {
            if (++_queueIndex < _queue.size()) {
                startBackgroundAttempt();
            } else {
                _bg = BG_IDLE;
                _lastAttempt = now;
                log("WiFi: no stored network reachable, retrying later");
            }
        }
    }
#else
    (void)allowBackground;
#endif
}

bool WiFiManager::verifyConnection() { return WiFi.status() == WL_CONNECTED; }

bool WiFiManager::clearAllCredentials() {
    _storage.clearAllNetworks();
    return true;
}

std::vector<NetworkCredential> WiFiManager::listStoredCredentials() const { return _storage.getAllNetworks(); }

bool WiFiManager::hasCredential(const String& ssid) const {
    NetworkCredential tmp;
    return _storage.getNetwork(ssid, tmp);
}

bool WiFiManager::removeCredential(const String& ssid) { return _storage.removeNetwork(ssid); }

WiFiManager::ConnectionStatus WiFiManager::getStatus() const {
    ConnectionStatus s;
    s.connected = (WiFi.status() == WL_CONNECTED);
    s.ssid    = s.connected ? WiFi.SSID() : String("");
    s.ip      = s.connected ? WiFi.localIP().toString() : String("0.0.0.0");
    s.rssi    = s.connected ? WiFi.RSSI() : 0;
    s.channel = s.connected ? WiFi.channel() : 0;
    return s;
}

} // namespace sihlib

#endif // SIH_ENABLE_WIFI
