/**
 * @file SIH.cpp
 * @brief SIH 2.x entry-point class, built-in commands and status output.
 * @copyright MIT License
 */
#include "SIH.h"
#include <algorithm>

#if SIH_ENABLE_RTOS
  #define SIH_LOCK() Guard sihGuard_(_lock)
#else
  #define SIH_LOCK() Guard sihGuard_(nullptr)
#endif

extern "C" const char SIH_CONFIG_SYMBOL = 0;   // see "Configuration consistency guard" in SIH.h

namespace sihlib {

static String formatUptime(uint32_t ms) {
    uint32_t s = ms / 1000;
    uint32_t d = s / 86400;
    s %= 86400;
    char b[32];
    snprintf(b, sizeof(b), "%ud %02u:%02u:%02u", (unsigned)d, (unsigned)(s / 3600),
             (unsigned)((s / 60) % 60), (unsigned)(s % 60));
    return String(b);
}

static void printChipStatus(Print& out) {
    SIH_PRINTF(out, "SIH version:  %s  [%s]\n", SIH_VERSION, SIH::features().c_str());
    SIH_PRINTF(out, "Uptime:       %s\n", formatUptime(millis()).c_str());
#if defined(ESP32)
    SIH_PRINTF(out, "Chip:         %s rev %d, %d core(s), %u MHz\n", ESP.getChipModel(),
               (int)ESP.getChipRevision(), (int)ESP.getChipCores(), (unsigned)ESP.getCpuFreqMHz());
    SIH_PRINTF(out, "Flash:        %u MB   PSRAM: %u KB\n", (unsigned)(ESP.getFlashChipSize() / (1024 * 1024)),
               (unsigned)(ESP.getPsramSize() / 1024));
    SIH_PRINTF(out, "Free heap:    %u bytes (min %u)\n", (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMinFreeHeap());
#else
    SIH_PRINTF(out, "Chip:         ESP8266 id %06X, %u MHz\n", (unsigned)ESP.getChipId(), (unsigned)ESP.getCpuFreqMHz());
    SIH_PRINTF(out, "Flash:        %u KB\n", (unsigned)(ESP.getFlashChipRealSize() / 1024));
    SIH_PRINTF(out, "Free heap:    %u bytes\n", (unsigned)ESP.getFreeHeap());
    SIH_PRINTF(out, "Reset reason: %s\n", ESP.getResetReason().c_str());
#endif
}

#if SIH_ENABLE_WIFI
void printSystemStatus(Print& out, WiFiManager& wifi) {
    printChipStatus(out);
#if defined(ESP32)
    SIH_PRINTF(out, "Storage:      NVS namespace '%s'\n", SIH_NVS_NAMESPACE);
#else
    SIH_PRINTF(out, "Storage:      EEPROM (%u bytes)\n", (unsigned)SIH_EEPROM_SIZE);
#endif
    SIH_PRINTF(out, "MAC address:  %s\n", WiFi.macAddress().c_str());

    WiFiManager::ConnectionStatus st = wifi.getStatus();
    SIH_PRINTF(out, "WiFi:         %s%s\n", st.connected ? "connected" : "disconnected",
               wifi.isManaged() ? "" : " (not managed by SIH)");
    if (st.connected) {
        SIH_PRINTF(out, "  SSID:       %s\n", st.ssid.c_str());
        SIH_PRINTF(out, "  IP:         %s\n", st.ip.c_str());
        SIH_PRINTF(out, "  RSSI:       %d dBm   channel %d\n", (int)st.rssi, (int)st.channel);
    }
    std::vector<NetworkCredential> nets = wifi.listStoredCredentials();
    SIH_PRINTF(out, "Saved nets:   %u\n", (unsigned)nets.size());
    for (size_t i = 0; i < nets.size(); i++) {
        SIH_PRINTF(out, "  - %s (%lu successful)\n", nets[i].ssid, (unsigned long)nets[i].successfulConnections);
    }
}
#else
void printSystemStatus(Print& out) { printChipStatus(out); }
#endif

} // namespace sihlib

// ============================================================================
// SIH
// ============================================================================

SIH::SIH(Stream* port)
    : _io(port), _beginFn(nullptr), _reader(port), _commands(port), _help(&_commands, port),
#if SIH_ENABLE_MENU
      _menu(port, &_reader, &_commands, &_wifi),
#endif
      _prompt(""), _echo(true), _initialized(false)
#if SIH_ENABLE_AUTH
      , _locked(false), _pin(""), _awaitingPin(false), _failedAttempts(0), _lockoutUntil(0),
        _lockoutActive(false), _autoLockMs(0), _lastCommand(0)
#endif
#if SIH_ENABLE_RTOS
      , _lock(nullptr), _taskRun(false), _taskAlive(false)
#endif
{
#if SIH_ENABLE_RTOS
    _lock = xSemaphoreCreateRecursiveMutex();
#endif
    _reader.setCompleter([this](const String& prefix, std::vector<String>& matches) {
        _commands.complete(prefix, matches);
    });
}

SIH::~SIH() {
#if SIH_ENABLE_RTOS
    stopTask();
    if (_lock) vSemaphoreDelete(_lock);
#endif
}

String SIH::features() {
    String f;
#if SIH_ENABLE_WIFI
    f += "wifi ";
  #if SIH_ENABLE_WIFI_AUTORECONNECT
    f += "autoreconnect ";
  #endif
#endif
#if SIH_ENABLE_MENU
    f += "menu ";
#endif
#if SIH_ENABLE_SYSTEM_COMMANDS
    f += "system ";
#endif
#if SIH_ENABLE_HISTORY
    f += "history ";
#endif
#if SIH_ENABLE_TAB_COMPLETE
    f += "tab ";
#endif
#if SIH_ENABLE_AUTH
    f += "auth ";
#endif
#if SIH_ENABLE_RTOS
    f += "rtos ";
#endif
    f.trim();
    if (f.length() == 0) f = "minimal";
    return f;
}

bool SIH::registerCommand(const String& command, CommandCallback handler, const String& description,
                          const String& usage, const String& category) {
    SIH_LOCK();
    return _commands.registerCommand(command, handler, description, usage, category);
}

bool SIH::unregisterCommand(const String& command) {
    SIH_LOCK();
    return _commands.unregisterCommand(command);
}

void SIH::setPrompt(const String& prompt) { _prompt = prompt; _reader.setPrompt(prompt); }

#if SIH_ENABLE_MENU
void SIH::setTimeout(unsigned long timeoutMs)       { _menu.setTimeout(timeoutMs); }
void SIH::setAnsi(bool enable)                      { _menu.setAnsi(enable); }
void SIH::setIdleHook(std::function<void()> hook)   { _menu.setIdleHook(hook); }
#endif

#if SIH_ENABLE_WIFI
bool SIH::isConnected() const        { return _wifi.getStatus().connected; }
String SIH::getConnectedSSID() const { return _wifi.getStatus().ssid; }
String SIH::getLocalIP() const       { return _wifi.getStatus().ip; }

bool SIH::waitForWiFi(uint32_t timeoutMs) {
    uint32_t start = millis();
    do {
        process();                         // lets the WiFi manager observe the transition (log + statistics)
        if (isConnected()) return true;
        delay(20);
    } while (millis() - start < timeoutMs);
    return false;
}
#endif

void SIH::printPrompt() { if (_prompt.length()) _io->print(_prompt); }

bool SIH::begin(uint32_t baudRate) {
    SIH_LOCK();
    if (_beginFn && baudRate) _beginFn(_io, baudRate);
    delay(50);

#if SIH_ENABLE_WIFI
    if (!_wifi.begin()) {
        _io->println(F("SIH: credential storage failed to initialise"));
        return false;
    }
    _wifi.setLogger(_io);
#endif
    registerBuiltins();
    _reader.setPrompt(_prompt);
    _initialized = true;
#if SIH_ENABLE_AUTH
    _lastCommand = millis();
#endif

    _io->println();
    SIH_PRINTF(*_io, "Serial Interface Handler v%s ready. Type 'help'%s.\n", SIH_VERSION,
               SIH_ENABLE_MENU ? " or 'menu'" : "");
#if SIH_ENABLE_WIFI
    if (!_wifi.isManaged()) {
        _io->println(F("WiFi is not managed by SIH (use 'wifi ...' commands explicitly)."));
    } else {
        size_t saved = _wifi.listStoredCredentials().size();
        if (saved) SIH_PRINTF(*_io, "Connecting to %u stored network(s) in the background...\n", (unsigned)saved);
        else _io->println(F("No saved WiFi networks. Use 'wifi scan' / 'wifi connect'."));
    }
#endif
#if SIH_ENABLE_AUTH
    if (_locked) _io->println(F("Locked. Use: login <pin>"));
#endif
    printPrompt();
    return true;
}

// ----------------------------------------------------------------------------
// Access control
// ----------------------------------------------------------------------------
#if SIH_ENABLE_AUTH
void SIH::setAccessPin(const String& pin) {
    _pin = pin;
    _locked = pin.length() > 0;
    _awaitingPin = false;
    _failedAttempts = 0;
    _lockoutActive = false;
}

void SIH::lock() {
    if (_pin.length() == 0) return;
    _locked = true;
    _awaitingPin = false;
}

void SIH::setAutoLock(uint32_t idleMs) { _autoLockMs = idleMs; }

bool SIH::tryLogin(const String& pin) {
    if (_pin.length() == 0) { _io->println(F("No PIN is set.")); return true; }
    const uint32_t now = millis();
    if (_lockoutActive) {
        if ((int32_t)(now - _lockoutUntil) < 0) {
            SIH_PRINTF(*_io, "Too many attempts. Try again in %u s.\n", (unsigned)((_lockoutUntil - now) / 1000 + 1));
            return false;
        }
        _lockoutActive = false;
        _failedAttempts = 0;
    }
    uint8_t diff = (pin.length() != _pin.length()) ? 1 : 0;       // constant-time compare
    for (size_t i = 0; i < _pin.length(); i++) diff |= (uint8_t)(pin.charAt(i) ^ _pin.charAt(i));
    if (diff == 0) {
        _locked = false;
        _failedAttempts = 0;
        _lastCommand = now;
        _io->println(F("Unlocked."));
        return true;
    }
    if (++_failedAttempts >= SIH_AUTH_MAX_ATTEMPTS) {
        _lockoutActive = true;
        _lockoutUntil = now + SIH_AUTH_LOCKOUT_MS;
        SIH_PRINTF(*_io, "Wrong PIN. Login disabled for %u s.\n", (unsigned)(SIH_AUTH_LOCKOUT_MS / 1000));
    } else {
        _io->println(F("Wrong PIN."));
    }
    return false;
}
#endif

// ----------------------------------------------------------------------------
// Input processing
// ----------------------------------------------------------------------------

void SIH::handleLine(String line) {
    line.trim();
#if SIH_ENABLE_AUTH
    if (_awaitingPin) {
        _awaitingPin = false;
        tryLogin(line);
        printPrompt();
        return;
    }
    if (line.length() > 0 && _locked) {
        std::vector<String> tok = sihlib::CommandHandler::tokenize(line);
        String first = tok.empty() ? String("") : tok[0];
        first.toLowerCase();
        if (first != "login" && first != "help" && first != "?") {
            _io->println(F("Locked. Use: login <pin>"));
            printPrompt();
            return;
        }
    }
    if (line.length() > 0) _lastCommand = millis();
#endif
    if (line.length() > 0) {
#if SIH_ENABLE_MENU
        if (_menu.isInMenu()) _menu.handleMenuInput(line);
        else
#endif
            _commands.executeCommand(line);
    }
    bool inMenu = false;
#if SIH_ENABLE_MENU
    inMenu = _menu.isInMenu();
#endif
#if SIH_ENABLE_AUTH
    if (_awaitingPin) return;                       // the 'login' command printed its own "PIN: " prompt
#endif
    if (!inMenu) printPrompt();
}

void SIH::process() {
    if (!_initialized) return;
    SIH_LOCK();

    bool inMenu = false;
#if SIH_ENABLE_MENU
    inMenu = _menu.isInMenu();
#endif
#if SIH_ENABLE_WIFI
    _wifi.update(!inMenu);
#endif
#if SIH_ENABLE_AUTH
    if (!_locked && _pin.length() > 0 && _autoLockMs > 0 && !inMenu &&
        millis() - _lastCommand > _autoLockMs) {
        _locked = true;
        _io->println(F("\nSession locked (idle). Use: login <pin>"));
        printPrompt();
    }
#endif

    String line;
    while (true) {
        bool mask = false;
#if SIH_ENABLE_AUTH
        mask = _awaitingPin;
#endif
#if SIH_ENABLE_MENU
        inMenu = _menu.isInMenu();
#endif
        if (!_reader.poll(line, _echo, mask, !inMenu)) break;
        handleLine(line);
        line = "";
    }
#if SIH_ENABLE_MENU
    _menu.process();
#endif
}

// ----------------------------------------------------------------------------
// RTOS task
// ----------------------------------------------------------------------------
#if SIH_ENABLE_RTOS
void SIH::taskEntry(void* p) {
    SIH* self = static_cast<SIH*>(p);
    while (self->_taskRun.load()) {
        self->process();
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    self->_taskAlive.store(false);        // last access to *self
    vTaskDelete(nullptr);
}

bool SIH::startTask(uint32_t stackBytes, UBaseType_t priority, BaseType_t core) {
    if (_taskAlive.load()) return true;
    if (!_initialized) return false;                // begin() first
    _taskRun.store(true);
    _taskAlive.store(true);                         // set before the task exists so it can never be missed
    TaskHandle_t handle = nullptr;
    if (xTaskCreatePinnedToCore(&SIH::taskEntry, "sih", stackBytes, this, priority, &handle, core) != pdPASS) {
        _taskRun.store(false);
        _taskAlive.store(false);
        return false;
    }
    return true;
}

void SIH::stopTask() {
    if (!_taskAlive.load()) return;
    _taskRun.store(false);
    for (int i = 0; i < 300 && _taskAlive.load(); i++) vTaskDelay(pdMS_TO_TICKS(10));
}
#endif

// ----------------------------------------------------------------------------
// Built-in commands (a command registered by the sketch before begin() wins)
// ----------------------------------------------------------------------------

void SIH::registerBuiltins() {
    typedef std::vector<String> Args;

    struct Adder {
        SIH* self;
        void operator()(const char* name, CommandCallback cb, const char* desc, const char* usage, const char* cat) const {
            if (!self->_commands.hasCommand(name)) self->_commands.registerCommand(name, cb, desc, usage, cat);
        }
    } add = { this };

    add("help", [this](const Args& a) { if (a.empty()) _help.showHelp(); else _help.showHelp(a[0]); },
        "Show help", "help [command|category]", "system");

    add("?", [this](const Args&) { _help.showQuickHelp(); }, "Quick help summary", "?", "system");

#if SIH_ENABLE_AUTH
    add("login", [this](const Args& a) {
        if (_pin.length() == 0) { _io->println(F("No PIN is set.")); return; }
        if (!_locked) { _io->println(F("Already unlocked.")); return; }
        if (a.empty()) { _awaitingPin = true; _io->print(F("PIN: ")); }
        else tryLogin(a[0]);
    }, "Unlock the shell", "login [pin]", "system");

    add("logout", [this](const Args&) {
        if (_pin.length() == 0) { _io->println(F("No PIN is set.")); return; }
        lock();
        _io->println(F("Locked."));
    }, "Lock the shell", "logout", "system");
#endif

#if SIH_ENABLE_MENU
    add("menu", [this](const Args&) { _menu.showMenu(sihlib::MenuSystem::MAIN); },
        "Open the interactive menu", "menu", "system");
#endif

#if SIH_ENABLE_SYSTEM_COMMANDS
    add("status", [this](const Args&) {
#if SIH_ENABLE_WIFI
        sihlib::printSystemStatus(*_io, _wifi);
#else
        sihlib::printSystemStatus(*_io);
#endif
    }, "Show system status", "status", "system");

    add("system", [this](const Args& a) {
        if (a.empty()) { _io->println(F("Usage: system info | reset")); return; }
        String sub = a[0];
        sub.toLowerCase();
        if (sub == "info") {
#if SIH_ENABLE_WIFI
            sihlib::printSystemStatus(*_io, _wifi);
#else
            sihlib::printSystemStatus(*_io);
#endif
        } else if (sub == "reset") {
            _io->println(F("Restarting..."));
            _io->flush();
            delay(200);
            ESP.restart();
        } else {
            _io->println(F("Unknown system command. Try: info, reset"));
        }
    }, "System commands", "system <info|reset>", "system");
#endif

#if SIH_ENABLE_WIFI
    using sihlib::WiFiScanResult;
    using sihlib::NetworkCredential;

    add("reconnect", [this](const Args&) {
        _io->println(F("Trying stored networks..."));
        _wifi.autoConnect(_io);
    }, "Reconnect using stored networks", "reconnect", "wifi");

    add("wifi", [this](const Args& a) {
        if (a.empty()) {
            _io->println(F("Usage: wifi scan | connect <ssid> [password] | status | auto | disconnect"));
            return;
        }
        String sub = a[0];
        sub.toLowerCase();
        if (sub == "scan") {
            std::vector<WiFiScanResult> results;
            _io->println(F("Scanning..."));
            if (!_wifi.scanNetworks(results)) { _io->println(F("Scan failed")); return; }
            if (results.empty()) { _io->println(F("No networks found")); return; }
            for (size_t i = 0; i < results.size(); i++) {
                const WiFiScanResult& r = results[i];
                SIH_PRINTF(*_io, "%2u. %-24s %4d dBm  ch%-2d %-9s%s\n", (unsigned)(i + 1),
                           r.isHidden ? "<hidden>" : r.ssid.c_str(), (int)r.rssi, (int)r.channel,
                           r.authName().c_str(), _wifi.hasCredential(r.ssid) ? " [saved]" : "");
            }
        } else if (sub == "connect") {
            if (a.size() < 2) { _io->println(F("Usage: wifi connect <ssid> [password]   (quote names with spaces)")); return; }
            _wifi.connect(a[1], a.size() > 2 ? a[2] : String(""), true, _io);
        } else if (sub == "status") {
            sihlib::WiFiManager::ConnectionStatus st = _wifi.getStatus();
            if (st.connected) SIH_PRINTF(*_io, "Connected to %s  IP %s  RSSI %d dBm  ch %d\n", st.ssid.c_str(),
                                         st.ip.c_str(), (int)st.rssi, (int)st.channel);
            else _io->println(F("Not connected"));
        } else if (sub == "auto") {
            _wifi.autoConnect(_io);
        } else if (sub == "disconnect") {
            _wifi.disconnect();
            _io->println(F("Disconnected (background reconnect paused; use 'wifi auto' to resume)"));
        } else {
            _io->println(F("Unknown wifi command. Try: scan, connect, status, auto, disconnect"));
        }
    }, "WiFi management", "wifi <scan|connect|status|auto|disconnect>", "wifi");

    add("creds", [this](const Args& a) {
        if (a.empty()) { _io->println(F("Usage: creds list | remove <ssid> | clear")); return; }
        String sub = a[0];
        sub.toLowerCase();
        if (sub == "list") {
            std::vector<NetworkCredential> nets = _wifi.listStoredCredentials();
            if (nets.empty()) { _io->println(F("No stored credentials")); return; }
            for (size_t i = 0; i < nets.size(); i++) {
                SIH_PRINTF(*_io, "%u. %s  (successful: %lu)\n", (unsigned)(i + 1), nets[i].ssid,
                           (unsigned long)nets[i].successfulConnections);
            }
        } else if (sub == "remove") {
            if (a.size() < 2) { _io->println(F("Usage: creds remove <ssid>")); return; }
            _io->println(_wifi.removeCredential(a[1]) ? F("Network removed") : F("Network not found"));
        } else if (sub == "clear") {
            _wifi.clearAllCredentials();
            _io->println(F("All credentials cleared"));
        } else {
            _io->println(F("Unknown creds command. Try: list, remove, clear"));
        }
    }, "Manage stored credentials", "creds <list|remove|clear>", "wifi");
#endif
}
