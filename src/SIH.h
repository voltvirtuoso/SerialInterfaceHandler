/**
 * @file SIH.h
 * @brief Serial Interface Handler (SIH) 2.x - unified ESP32 / ESP8266 header
 *
 * A serial command shell with WiFi management, persistent credential storage,
 * a help system and an interactive menu. One code base for both chips; only
 * the credential storage backend differs (NVS on ESP32, EEPROM on ESP8266).
 *
 * @copyright MIT License
 */
#ifndef SIH_H
#define SIH_H

#define SIH_VERSION        "2.1.0"
#define SIH_VERSION_MAJOR  2
#define SIH_VERSION_MINOR  1
#define SIH_VERSION_PATCH  0

#if !defined(ESP32) && !defined(ESP8266)
#error "Serial Interface Handler supports ESP32 and ESP8266 only."
#endif

#include "SIH_Config.h"

// ---- Feature flags -----------------------------------------------------------
// Set these in SIH_Config.h or via compiler flags for the whole build (never in a sketch).
// Everything that is switched off is compiled out: no code, no RAM, no includes.
//
//   SIH_ENABLE_WIFI               1  WiFi manager + credential storage (NVS/EEPROM).
//                                    Set 0 when your firmware/RTOS owns WiFi itself:
//                                    SIH then never touches the radio.
//   SIH_ENABLE_WIFI_AUTORECONNECT 1  Background reconnect to stored networks
//   SIH_ENABLE_MENU               1  Interactive menu (needs WiFi; forced 0 without it)
//   SIH_ENABLE_SYSTEM_COMMANDS    1  'status' and 'system info|reset'
//   SIH_ENABLE_HISTORY            1  Up/Down arrow command history
//   SIH_ENABLE_TAB_COMPLETE       1  Tab completion of command names
//   SIH_ENABLE_AUTH               1  PIN lock (login / logout, auto-lock)
//   SIH_ENABLE_RTOS               1  FreeRTOS task + mutex (ESP32 only; 0 on ESP8266)
#ifndef SIH_ENABLE_WIFI
  #define SIH_ENABLE_WIFI 1
#endif
#if SIH_ENABLE_WIFI
  #ifndef SIH_ENABLE_WIFI_AUTORECONNECT
    #define SIH_ENABLE_WIFI_AUTORECONNECT 1
  #endif
  #ifndef SIH_ENABLE_MENU
    #define SIH_ENABLE_MENU 1
  #endif
#else
  #undef  SIH_ENABLE_WIFI_AUTORECONNECT
  #define SIH_ENABLE_WIFI_AUTORECONNECT 0
  #undef  SIH_ENABLE_MENU
  #define SIH_ENABLE_MENU 0
#endif
#ifndef SIH_ENABLE_SYSTEM_COMMANDS
  #define SIH_ENABLE_SYSTEM_COMMANDS 1
#endif
#ifndef SIH_ENABLE_HISTORY
  #define SIH_ENABLE_HISTORY 1
#endif
#ifndef SIH_ENABLE_TAB_COMPLETE
  #define SIH_ENABLE_TAB_COMPLETE 1
#endif
#ifndef SIH_ENABLE_AUTH
  #define SIH_ENABLE_AUTH 1
#endif
#ifndef SIH_ENABLE_RTOS
  #if defined(ESP32)
    #define SIH_ENABLE_RTOS 1
  #else
    #define SIH_ENABLE_RTOS 0
  #endif
#endif
#if SIH_ENABLE_RTOS && !defined(ESP32)
  #error "SIH_ENABLE_RTOS requires ESP32 (the ESP8266 core has no FreeRTOS)."
#endif


// ---- Configuration consistency guard -------------------------------------------
// The sketch and the library sources must be built with identical flags. Each
// build references a symbol named after its flag set; if the library was compiled
// with a different set, linking fails with "undefined reference to
// SIH_build_flags_differ_between_sketch_and_library_...".
#define SIH_CAT2(a, b) a##b
#define SIH_CAT(a, b) SIH_CAT2(a, b)
#define SIH_CONFIG_SYMBOL SIH_CAT(SIH_build_flags_differ_between_sketch_and_library_, \
    SIH_CAT(SIH_CAT(SIH_CAT(SIH_ENABLE_WIFI, SIH_ENABLE_WIFI_AUTORECONNECT), SIH_CAT(SIH_ENABLE_MENU, SIH_ENABLE_SYSTEM_COMMANDS)), \
            SIH_CAT(SIH_CAT(SIH_ENABLE_HISTORY, SIH_ENABLE_TAB_COMPLETE), SIH_CAT(SIH_ENABLE_AUTH, SIH_ENABLE_RTOS))))

#include <Arduino.h>
#include <functional>
#include <map>
#include <vector>
#include <utility>

#if SIH_ENABLE_WIFI
  #if defined(ESP32)
    #include <WiFi.h>
    #include <Preferences.h>
  #else
    #include <ESP8266WiFi.h>
    #include <EEPROM.h>
  #endif
#endif
#if SIH_ENABLE_RTOS
  #include <atomic>
  #include <freertos/FreeRTOS.h>
  #include <freertos/task.h>
  #include <freertos/semphr.h>
#endif

// ---- Tunables (define before including SIH.h to override) -------------------
#ifndef SIH_NVS_NAMESPACE
  #define SIH_NVS_NAMESPACE "wifi_creds"      // ESP32: same namespace as v1.x
#endif
#ifndef SIH_EEPROM_SIZE
  #define SIH_EEPROM_SIZE 1024                // ESP8266: bytes passed to EEPROM.begin()
#endif
#ifndef SIH_EEPROM_OFFSET
  #define SIH_EEPROM_OFFSET 0                 // ESP8266: where SIH data starts
#endif
#ifndef SIH_DEFAULT_CONNECT_TIMEOUT_MS
  #define SIH_DEFAULT_CONNECT_TIMEOUT_MS 15000
#endif
#ifndef SIH_DEFAULT_RECONNECT_INTERVAL_MS
  #define SIH_DEFAULT_RECONNECT_INTERVAL_MS 10000
#endif
#ifndef SIH_DEFAULT_MENU_TIMEOUT_MS
  #define SIH_DEFAULT_MENU_TIMEOUT_MS 60000
#endif
#ifndef SIH_MAX_LINE_LENGTH
  #define SIH_MAX_LINE_LENGTH 128
#endif
#ifndef SIH_HISTORY_SIZE
  #define SIH_HISTORY_SIZE 8                  // remembered command lines
#endif
#ifndef SIH_AUTH_MAX_ATTEMPTS
  #define SIH_AUTH_MAX_ATTEMPTS 3             // wrong PINs before lockout
#endif
#ifndef SIH_AUTH_LOCKOUT_MS
  #define SIH_AUTH_LOCKOUT_MS 30000
#endif

// printf that keeps format strings in flash on ESP8266 (RAM is scarce there)
#if defined(ESP8266)
  #define SIH_PRINTF(out, fmt, ...) (out).printf_P(PSTR(fmt), ##__VA_ARGS__)
#else
  #define SIH_PRINTF(out, fmt, ...) (out).printf(fmt, ##__VA_ARGS__)
#endif

namespace sihlib {

enum : size_t {
    SSID_MAX_LENGTH     = 32,
    PASSWORD_MAX_LENGTH = 64,
    MAX_NETWORKS        = 5
};

#if SIH_ENABLE_WIFI

// ----------------------------------------------------------------------------
// Data types
// ----------------------------------------------------------------------------

struct WiFiScanResult {
    String  ssid;           ///< empty string means hidden network
    int32_t rssi;
    uint8_t encryptionType;
    bool    isHidden;
    int32_t channel;

    bool   isOpen() const;
    String authName() const;
};

/**
 * Persisted record. The layout is IDENTICAL to SIH 1.x so credentials saved by
 * an older version on ESP32 are still readable. Do not reorder fields.
 */
struct NetworkCredential {
    char     ssid[SSID_MAX_LENGTH + 1];
    char     password[PASSWORD_MAX_LENGTH + 1];
    bool     isValid;
    uint32_t lastConnected;        ///< Unix time (UTC) of last success, 0 if unknown
    uint32_t connectionAttempts;   ///< attempts since the last success (RAM only)
    uint32_t successfulConnections;

    NetworkCredential();
    void   set(const String& ssidStr, const String& passwordStr);
    String getSSID() const;
    String getPassword() const;
};
static_assert(sizeof(NetworkCredential) == 112, "NetworkCredential layout is part of the on-flash format");

// ----------------------------------------------------------------------------
// Credential storage (NVS on ESP32, EEPROM on ESP8266)
// ----------------------------------------------------------------------------

class CredentialStore {
public:
    CredentialStore();
    bool begin();
    bool saveNetwork(const String& ssid, const String& password, bool commit = true);
    bool getNetwork(const String& ssid, NetworkCredential& credential) const;
    bool removeNetwork(const String& ssid);
    void clearAllNetworks();
    std::vector<NetworkCredential> getAllNetworks() const;
    size_t getNetworkCount() const;
    void incrementConnectionAttempts(const String& ssid);   // RAM only (no flash wear)
    void markConnectionSuccessful(const String& ssid);      // persists once

private:
    int  findNetworkIndex(const String& ssid) const;
    void evictLeastUseful();
    void load();
    void persist();

    bool              _ready;
    uint8_t           _count;
    NetworkCredential _networks[MAX_NETWORKS];
#if defined(ESP32)
    Preferences       _prefs;
#endif
};

#endif // SIH_ENABLE_WIFI

// ----------------------------------------------------------------------------
// Command handling
// ----------------------------------------------------------------------------

class CommandHandler {
public:
    typedef std::function<void(const std::vector<String>& args)> CommandCallback;

    struct CommandInfo {
        String description;
        String usage;
        String category;
    };

    explicit CommandHandler(Print* out);

    bool registerCommand(const String& command, CommandCallback callback,
                         const String& description, const String& usage,
                         const String& category = "general");
    bool unregisterCommand(const String& command);
    bool hasCommand(const String& command) const;
    bool executeCommand(const String& commandLine);
    String getCommandHelp(const String& command) const;
    std::vector<String> getCategories() const;
    std::vector<String> getAvailableCommands(const String& category = "") const;
    /// Command names starting with `prefix` (for tab completion).
    void complete(const String& prefix, std::vector<String>& matches) const;

    /// Splits a line into tokens. Supports "double" and 'single' quotes at the
    /// start of a token and backslash-escaped quotes inside quotes.
    static std::vector<String> tokenize(const String& line);

private:
    struct Entry {
        CommandCallback callback;
        CommandInfo     info;
    };
    static String normalize(const String& s);

    Print*                  _out;
    std::map<String, Entry> _commands;
};

class HelpSystem {
public:
    HelpSystem(CommandHandler* commandHandler, Print* out);
    void showHelp(const String& command = "");
    void showQuickHelp();
    void showCategoryHelp(const String& category);
    std::vector<String> getHelpCategories() const;

private:
    CommandHandler* _commandHandler;
    Print*          _out;
};

/// Non-blocking line editor shared by the shell and the interactive prompts.
class LineReader {
public:
    typedef std::function<void(const String& prefix, std::vector<String>& matches)> Completer;

    explicit LineReader(Stream* io);
    /// Feed pending bytes. Returns true when a complete line is available in `line`
    /// (it may be empty). Handles CR, LF and CRLF, backspace, Ctrl-U and ANSI
    /// escape sequences. With `shell` = true, Up/Down browse the history and Tab
    /// completes command names; with `mask` = true typed characters show as '*'.
    bool poll(String& line, bool echo = true, bool mask = false, bool shell = false);
    void reset();
    uint32_t lastActivity() const { return _lastRx; }
    void setCompleter(Completer completer) { _completer = completer; }
    void setPrompt(const String& prompt)   { _prompt = prompt; }

private:
    void replaceBuffer(const String& text, bool echo);
    void complete(bool echo);

    Stream*  _io;
    String   _buf;
    String   _prompt;
    char     _prev;
    uint8_t  _esc;
    uint32_t _lastRx;
    Completer _completer;
#if SIH_ENABLE_HISTORY
    std::vector<String> _history;
    int      _histPos;          ///< -1 = editing a fresh line
    String   _stash;            ///< line being typed when history browsing started
    bool     _shellMode;
#endif
};

#if SIH_ENABLE_WIFI

// ----------------------------------------------------------------------------
// WiFi
// ----------------------------------------------------------------------------

class WiFiManager {
public:
    struct ConnectionStatus {
        bool    connected;
        String  ssid;
        String  ip;
        int32_t rssi;
        int32_t channel;
    };

    WiFiManager();

    bool begin();
    void setHostname(const String& hostname);
    void setConnectTimeout(uint32_t ms)      { _connectTimeout = ms; }
    void setReconnectInterval(uint32_t ms)   { _reconnectInterval = ms; }
    void setAutoReconnect(bool enable)       { _autoReconnect = enable; }
    void setLogger(Print* log)               { _log = log; }
    void setVerbose(bool verbose)            { _verbose = verbose; }
    /// false = SIH never configures or reconnects WiFi by itself (explicit
    /// `wifi connect` / `wifi auto` still work). Use when another component owns WiFi.
    void setManaged(bool managed)            { _managed = managed; }
    bool isManaged() const                   { return _managed; }
    void onConnected(std::function<void(const String& ssid)> cb) { _onConnected = cb; }
    void onDisconnected(std::function<void()> cb)                { _onDisconnected = cb; }

    bool scanNetworks(std::vector<WiFiScanResult>& results);

    /// Blocking connect (up to the connect timeout).
    bool connect(const String& ssid, const String& password, bool saveCredentials = true,
                 Print* progress = nullptr);
    void disconnect();
    /// Blocking: try every stored network, best first.
    bool autoConnect(Print* progress = nullptr);
    /// Non-blocking background reconnect + connection tracking. Call from loop().
    void update(bool allowBackground = true);

    bool verifyConnection();
    bool clearAllCredentials();
    std::vector<NetworkCredential> listStoredCredentials() const;
    bool hasCredential(const String& ssid) const;
    bool removeCredential(const String& ssid);
    ConnectionStatus getStatus() const;
    bool isStorageInitialized();
    CredentialStore& storage() { return _storage; }

    static bool validateCredentials(const String& ssid, const String& password, String& error);
    static String statusText(int wlStatus);

private:
    enum BgState { BG_IDLE, BG_TRYING };

    std::vector<NetworkCredential> sortedCredentials() const;
    void startBackgroundAttempt();
    void log(const char* msg, const String& a = "", const String& b = "");
    void noteState(bool connected);

    CredentialStore _storage;
    Print*   _log;
    bool     _verbose;
    String   _hostname;
    uint32_t _connectTimeout;
    uint32_t _reconnectInterval;
    bool     _autoReconnect;
    bool     _managed;
    std::function<void(const String&)> _onConnected;
    std::function<void()>              _onDisconnected;
    bool     _userDisconnected;
    bool     _wasConnected;
    BgState  _bg;
    uint32_t _lastAttempt;
    uint32_t _attemptStart;
    std::vector<NetworkCredential> _queue;
    size_t   _queueIndex;
};

#endif // SIH_ENABLE_WIFI

#if SIH_ENABLE_MENU

// ----------------------------------------------------------------------------
// Interactive menu
// ----------------------------------------------------------------------------

class MenuSystem {
public:
    enum MenuType { MAIN, WIFI, CREDENTIALS, SYSTEM };

    struct MenuItem {
        String                label;
        String                description;
        std::function<void()> action;
    };

    MenuSystem(Stream* io, LineReader* reader, CommandHandler* commandHandler,
               WiFiManager* wifiManager);

    void showMenu(MenuType type);
    void process();                                  ///< menu inactivity timeout
    void handleMenuInput(const String& line);
    void exitMenu();
    void setTimeout(unsigned long timeoutMs);
    bool isInMenu() const;
    void setAnsi(bool enable) { _ansi = enable; }
    /// Called repeatedly while a menu prompt waits for input (menus are modal).
    void setIdleHook(std::function<void()> hook) { _idleHook = hook; }
    String getMenuTitle(MenuType type) const;

private:
    void initializeMenus();
    void scanAndConnect();
    void connectToNetwork(const String& presetSSID = "", bool openHint = false);
    void checkConnection();
    void listStoredCredentials();
    void removeStoredCredential();
    void clearAllCredentials();
    void showSystemStatus();
    void pauseAndRedraw();

    String getUserInput(const String& prompt, bool isSensitive = false);
    int    getNumericInput(const String& prompt, int minVal, int maxVal);   // -1 = cancelled/timeout
    void   clearScreen();
    void   showHeader(const String& title);
    void   showFooter();

    Stream*         _io;
    LineReader*     _reader;
    CommandHandler* _commandHandler;
    WiFiManager*    _wifiManager;
    MenuType        _currentMenu;
    bool            _inMenuMode;
    bool            _ansi;
    unsigned long   _lastActivity;
    unsigned long   _menuTimeout;
    std::function<void()> _idleHook;
    std::vector<MenuItem> _menus[4];
};

#endif // SIH_ENABLE_MENU

#if SIH_ENABLE_WIFI
void printSystemStatus(Print& out, WiFiManager& wifi);
#else
void printSystemStatus(Print& out);
#endif

} // namespace sihlib

// ----------------------------------------------------------------------------
// Public entry point
// ----------------------------------------------------------------------------

/**
 * Serial Interface Handler.
 *
 *   SIH sih(&Serial);              // HardwareSerial, USB-CDC (S2/S3/C3), SoftwareSerial...
 *   sih.begin(115200);
 *   void loop() { sih.process(); }
 */
class SIH {
public:
    typedef sihlib::CommandHandler::CommandCallback CommandCallback;

    /// Any Stream works. If the port has begin(baud) it is called by SIH::begin().
    SIH(Stream* port);
    template <typename T>
    SIH(T* port)
        : SIH(static_cast<Stream*>(port)) {
        _beginFn = &SIH::beginThunk<T>;
    }
    SIH(const SIH&) = delete;
    SIH& operator=(const SIH&) = delete;
    ~SIH();

    /// Starts the port (baud 0 = leave the port alone), registers the built-in
    /// commands and (if WiFi is enabled) begins connecting to stored networks
    /// IN THE BACKGROUND.
    bool begin(uint32_t baudRate = 115200);
    void process();

    bool registerCommand(const String& command, CommandCallback handler,
                         const String& description, const String& usage,
                         const String& category = "general");
    bool unregisterCommand(const String& command);

    // Behaviour
    void setPrompt(const String& prompt);                ///< e.g. "> " (default: none)
    void setEcho(bool enable)                 { _echo = enable; }
    /// Compiled-in features, e.g. "wifi menu history tab auth rtos".
    static String features();

    Stream& out() { return *_io; }

#if SIH_ENABLE_MENU
    void setTimeout(unsigned long timeoutMs);            ///< menu inactivity timeout
    void setAnsi(bool enable);                           ///< use ANSI clear-screen in menus
    /// Runs while the interactive menu waits for typing (the menu blocks loop(),
    /// so use this to keep time-critical work alive, e.g. feeding a watchdog).
    void setIdleHook(std::function<void()> hook);
#endif

#if SIH_ENABLE_WIFI
    void setHostname(const String& hostname)  { _wifi.setHostname(hostname); }  ///< call before begin()
    void setAutoReconnect(bool enable)        { _wifi.setAutoReconnect(enable); }
    void setReconnectInterval(uint32_t ms)    { _wifi.setReconnectInterval(ms); }
    void setConnectTimeout(uint32_t ms)       { _wifi.setConnectTimeout(ms); }
    void setVerbose(bool verbose)             { _wifi.setVerbose(verbose); }
    /// false = SIH never configures/reconnects WiFi on its own (call before begin()).
    void setWiFiManaged(bool managed)         { _wifi.setManaged(managed); }
    void onWiFiConnected(std::function<void(const String& ssid)> cb) { _wifi.onConnected(cb); }
    void onWiFiDisconnected(std::function<void()> cb)                { _wifi.onDisconnected(cb); }

    bool   isConnected() const;
    String getConnectedSSID() const;
    String getLocalIP() const;
    bool   waitForWiFi(uint32_t timeoutMs);              ///< pumps process() until connected
#endif

#if SIH_ENABLE_AUTH
    /// Require `login <pin>` before any command except help / login. Empty pin
    /// disables the lock. After SIH_AUTH_MAX_ATTEMPTS wrong PINs logins are
    /// refused for SIH_AUTH_LOCKOUT_MS.
    void setAccessPin(const String& pin);
    void lock();
    bool isLocked() const { return _locked; }
    void setAutoLock(uint32_t idleMs);                   ///< re-lock after this much inactivity (0 = never)
#endif

#if SIH_ENABLE_RTOS
    /// Run process() in its own FreeRTOS task so loop() stays free. Command
    /// callbacks then execute in that task. registerCommand() is thread-safe.
    bool startTask(uint32_t stackBytes = 6144, UBaseType_t priority = 1,
                   BaseType_t core = tskNO_AFFINITY);
    void stopTask();
    bool isTaskRunning() const { return _taskAlive.load(); }
#endif

private:
    template <typename T>
    static auto tryBegin(T* p, uint32_t baud, int) -> decltype(p->begin(baud), void()) { p->begin(baud); }
    template <typename T>
    static void tryBegin(T*, uint32_t, long) {}
    template <typename T>
    static void beginThunk(Stream* s, uint32_t baud) { tryBegin(static_cast<T*>(s), baud, 0); }

    typedef void (*BeginFn)(Stream*, uint32_t);

    void registerBuiltins();
    void handleLine(String line);
    void processLocked();
    void printPrompt();

    struct Guard {
#if SIH_ENABLE_RTOS
        SemaphoreHandle_t h;
        explicit Guard(SemaphoreHandle_t m) : h(m) { if (h) xSemaphoreTakeRecursive(h, portMAX_DELAY); }
        ~Guard() { if (h) xSemaphoreGiveRecursive(h); }
#else
        explicit Guard(void*) {}
#endif
    };

    Stream*                _io;
    BeginFn                _beginFn;
    sihlib::LineReader     _reader;
    sihlib::CommandHandler _commands;
    sihlib::HelpSystem     _help;
#if SIH_ENABLE_WIFI
    sihlib::WiFiManager    _wifi;
#endif
#if SIH_ENABLE_MENU
    sihlib::MenuSystem     _menu;
#endif
    String                 _prompt;
    bool                   _echo;
    bool                   _initialized;

#if SIH_ENABLE_AUTH
    bool     _locked;
    String   _pin;
    bool     _awaitingPin;
    uint8_t  _failedAttempts;
    uint32_t _lockoutUntil;
    bool     _lockoutActive;
    uint32_t _autoLockMs;
    uint32_t _lastCommand;
    bool     tryLogin(const String& pin);
#endif
#if SIH_ENABLE_RTOS
    SemaphoreHandle_t _lock;
    std::atomic<bool> _taskRun;     ///< request: keep looping
    std::atomic<bool> _taskAlive;   ///< task body has not finished yet
    static void       taskEntry(void* self);
#endif
};

extern "C" const char SIH_CONFIG_SYMBOL;
namespace sihlib { __attribute__((used)) static const char* const configGuard = &SIH_CONFIG_SYMBOL; }

#endif // SIH_H
