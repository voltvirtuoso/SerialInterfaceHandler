/**
 * @file SIH_Menu.cpp - interactive menu (compiled out when SIH_ENABLE_MENU=0)
 * @copyright MIT License
 */
#include "SIH.h"
#if SIH_ENABLE_MENU

#include <time.h>

namespace sihlib {

static String formatLastConnected(uint32_t epoch) {
    if (epoch < 1600000000UL) return String("unknown");
    time_t t = (time_t)epoch;
    struct tm tmv;
    gmtime_r(&t, &tmv);
    char b[32];
    strftime(b, sizeof(b), "%Y-%m-%d %H:%M UTC", &tmv);
    return String(b);
}

// ============================================================================
// MenuSystem
// ============================================================================

MenuSystem::MenuSystem(Stream* io, LineReader* reader, CommandHandler* commandHandler, WiFiManager* wifiManager)
    : _io(io), _reader(reader), _commandHandler(commandHandler), _wifiManager(wifiManager),
      _currentMenu(MAIN), _inMenuMode(false), _ansi(false), _lastActivity(0),
      _menuTimeout(SIH_DEFAULT_MENU_TIMEOUT_MS) {
    initializeMenus();
}

void MenuSystem::initializeMenus() {
    _menus[MAIN].push_back({"WiFi Configuration",      "Scan, connect, auto-connect",       [this]() { showMenu(WIFI); }});
    _menus[MAIN].push_back({"Credentials Management",  "List or remove stored networks",    [this]() { showMenu(CREDENTIALS); }});
    _menus[MAIN].push_back({"System",                  "Status and restart",                [this]() { showMenu(SYSTEM); }});
    _menus[MAIN].push_back({"Exit Menu",               "Return to command mode",            [this]() { exitMenu(); }});

    _menus[WIFI].push_back({"Scan and Connect",        "Pick a network from a scan",        [this]() { scanAndConnect(); pauseAndRedraw(); }});
    _menus[WIFI].push_back({"Connect by SSID",         "Type a network name (hidden SSIDs)", [this]() { connectToNetwork(); pauseAndRedraw(); }});
    _menus[WIFI].push_back({"Auto Connect",            "Try all stored networks",           [this]() {
        clearScreen();
        showHeader("Auto Connect");
        _wifiManager->autoConnect(_io);
        pauseAndRedraw();
    }});
    _menus[WIFI].push_back({"Disconnect",              "Drop the connection (no auto-reconnect)", [this]() {
        _wifiManager->disconnect();
        _io->println(F("Disconnected. Use Auto Connect or 'wifi auto' to reconnect."));
        pauseAndRedraw();
    }});
    _menus[WIFI].push_back({"Connection Status",       "Current WiFi state",                [this]() { checkConnection(); pauseAndRedraw(); }});
    _menus[WIFI].push_back({"Back to Main Menu",       "",                                  [this]() { showMenu(MAIN); }});

    _menus[CREDENTIALS].push_back({"List Stored Networks", "Show saved networks",           [this]() { listStoredCredentials(); pauseAndRedraw(); }});
    _menus[CREDENTIALS].push_back({"Remove Network",       "Forget one network",            [this]() { removeStoredCredential(); pauseAndRedraw(); }});
    _menus[CREDENTIALS].push_back({"Clear All Networks",   "Forget every network",          [this]() { clearAllCredentials(); pauseAndRedraw(); }});
    _menus[CREDENTIALS].push_back({"Back to Main Menu",    "",                              [this]() { showMenu(MAIN); }});

    _menus[SYSTEM].push_back({"System Status",         "Chip, memory, WiFi",                [this]() { showSystemStatus(); pauseAndRedraw(); }});
    _menus[SYSTEM].push_back({"Restart Device",        "Reboot the chip",                   [this]() {
        String c = getUserInput("Restart now? (y/N)");
        if (c.equalsIgnoreCase("y")) { _io->println(F("Restarting...")); _io->flush(); delay(200); ESP.restart(); }
        pauseAndRedraw();
    }});
    _menus[SYSTEM].push_back({"Back to Main Menu",     "",                                  [this]() { showMenu(MAIN); }});
}

String MenuSystem::getMenuTitle(MenuType type) const {
    switch (type) {
        case MAIN:        return "Main Menu";
        case WIFI:        return "WiFi Configuration";
        case CREDENTIALS: return "Credentials Management";
        case SYSTEM:      return "System";
    }
    return "Menu";
}

void MenuSystem::showMenu(MenuType type) {
    _currentMenu = type;
    _inMenuMode = true;
    _lastActivity = millis();

    clearScreen();
    showHeader(getMenuTitle(type));
    const std::vector<MenuItem>& items = _menus[type];
    for (size_t i = 0; i < items.size(); i++) {
        SIH_PRINTF(*_io, "%u. %s\n", (unsigned)(i + 1), items[i].label.c_str());
        if (items[i].description.length()) SIH_PRINTF(*_io, "     %s\n", items[i].description.c_str());
    }
    showFooter();
    SIH_PRINTF(*_io, "\nSelect option (1-%u): ", (unsigned)items.size());
}

void MenuSystem::process() {
    if (_inMenuMode && millis() - _lastActivity > _menuTimeout) {
        _inMenuMode = false;
        _io->println(F("\nMenu timeout. Returned to command mode."));
    }
}

void MenuSystem::handleMenuInput(const String& rawLine) {
    _lastActivity = millis();
    String line = rawLine;
    line.trim();
    if (line == "0" || line.equalsIgnoreCase("q") || line.equalsIgnoreCase("exit")) { exitMenu(); return; }
    if (line.equalsIgnoreCase("b")) { showMenu(MAIN); return; }

    bool numeric = line.length() > 0;
    for (size_t i = 0; i < line.length(); i++) if (!isdigit(line.charAt(i))) numeric = false;
    const std::vector<MenuItem>& items = _menus[_currentMenu];
    int sel = numeric ? line.toInt() : 0;
    if (sel < 1 || sel > (int)items.size()) {
        _io->println(F("Invalid selection"));
        delay(300);
        showMenu(_currentMenu);
        return;
    }
    std::function<void()> action = items[sel - 1].action;
    if (action) action();
}

void MenuSystem::exitMenu() {
    _inMenuMode = false;
    _io->println(F("\nExited menu mode. Type 'menu' to return or 'help' for commands."));
}

void MenuSystem::setTimeout(unsigned long timeoutMs) { _menuTimeout = timeoutMs; }
bool MenuSystem::isInMenu() const { return _inMenuMode; }

void MenuSystem::pauseAndRedraw() {
    if (!_inMenuMode) return;
    _io->print(F("\nPress Enter to continue..."));
    String dummy;
    uint32_t start = millis();
    while (millis() - start < 30000) {
        if (_reader->poll(dummy, false, false)) break;
        if (_idleHook) _idleHook();
        delay(5);
    }
    if (_inMenuMode) showMenu(_currentMenu);
}

String MenuSystem::getUserInput(const String& prompt, bool isSensitive) {
    _io->println("\n" + prompt);
    _io->print("> ");
    String line;
    _reader->reset();
    uint32_t start = millis();
    while (true) {
        if (_reader->poll(line, true, isSensitive)) { _lastActivity = millis(); return line; }
        uint32_t last = _reader->lastActivity();
        if (millis() - (last > start ? last : start) > 30000) {
            _io->println(F("\nInput timeout"));
            return "";
        }
        if (_idleHook) _idleHook();
        delay(5);
    }
}

int MenuSystem::getNumericInput(const String& prompt, int minVal, int maxVal) {
    for (int tries = 0; tries < 5; tries++) {
        String in = getUserInput(prompt);
        in.trim();
        if (in.length() == 0) return -1;                   // empty line or timeout = cancel
        bool ok = true;
        for (size_t i = 0; i < in.length(); i++) if (!isdigit(in.charAt(i))) ok = false;
        int v = ok ? in.toInt() : -1;
        if (ok && v >= minVal && v <= maxVal) return v;
        SIH_PRINTF(*_io, "Enter a number between %d and %d\n", minVal, maxVal);
    }
    return -1;
}

void MenuSystem::clearScreen() {
    if (_ansi) _io->print(F("\033[2J\033[H"));
    else for (uint8_t i = 0; i < 4; i++) _io->println();
}

void MenuSystem::showHeader(const String& title) {
    _io->println(F("================================"));
    _io->println("  " + title);
    _io->println(F("================================"));
}

void MenuSystem::showFooter() {
    _io->println(F("--------------------------------"));
    SIH_PRINTF(*_io, "  0 = exit menu   b = main menu   (timeout %lus)\n", (unsigned long)(_menuTimeout / 1000));
}

void MenuSystem::scanAndConnect() {
    clearScreen();
    showHeader("WiFi Scan");
    _io->println(F("Scanning..."));
    std::vector<WiFiScanResult> results;
    if (!_wifiManager->scanNetworks(results)) { _io->println(F("Scan failed. Please try again.")); return; }
    if (results.empty()) { _io->println(F("No networks found.")); return; }

    for (size_t i = 0; i < results.size(); i++) {
        const WiFiScanResult& r = results[i];
        SIH_PRINTF(*_io, "%2u. %-24s %4d dBm  ch%-2d %-9s%s\n", (unsigned)(i + 1),
                   r.isHidden ? "<hidden>" : r.ssid.c_str(), (int)r.rssi, (int)r.channel,
                   r.authName().c_str(), _wifiManager->hasCredential(r.ssid) ? " [saved]" : "");
    }
    int sel = getNumericInput("Select network (0 to cancel)", 0, (int)results.size());
    if (sel <= 0) return;
    const WiFiScanResult& chosen = results[sel - 1];
    if (chosen.isHidden) connectToNetwork();
    else connectToNetwork(chosen.ssid, chosen.isOpen());
}

void MenuSystem::connectToNetwork(const String& presetSSID, bool openHint) {
    String ssid = presetSSID;
    if (ssid.length() == 0) {
        ssid = getUserInput("Enter WiFi SSID (empty to cancel)");
        if (ssid.length() == 0) return;
    }

    String password;
    NetworkCredential saved;
    if (_wifiManager->storage().getNetwork(ssid, saved) && saved.password[0] == 0) {
        // saved open network: nothing to ask
    } else if (_wifiManager->storage().getNetwork(ssid, saved)) {
        SIH_PRINTF(*_io, "\nFound saved credentials for %s (%lu successful connections)\n",
                   ssid.c_str(), (unsigned long)saved.successfulConnections);
        String useSaved = getUserInput("Use saved password? (Y/n)");
        if (useSaved.length() == 0 || useSaved.equalsIgnoreCase("y")) password = saved.getPassword();
        else password = getUserInput("Enter WiFi password (leave blank for open network)", true);
    } else if (!openHint) {
        password = getUserInput("Enter WiFi password (leave blank for open network)", true);
    }
    _wifiManager->connect(ssid, password, true, _io);
}

void MenuSystem::checkConnection() {
    clearScreen();
    showHeader("WiFi Connection Status");
    WiFiManager::ConnectionStatus st = _wifiManager->getStatus();
    if (st.connected) {
        SIH_PRINTF(*_io, "Connected to %s\nIP address: %s\nSignal: %d dBm (channel %d)\n",
                   st.ssid.c_str(), st.ip.c_str(), (int)st.rssi, (int)st.channel);
    } else {
        _io->println(F("Not connected."));
        std::vector<NetworkCredential> nets = _wifiManager->listStoredCredentials();
        if (nets.empty()) _io->println(F("No saved networks."));
        else SIH_PRINTF(*_io, "%u saved network(s); background reconnect is active unless disabled.\n", (unsigned)nets.size());
    }
}

void MenuSystem::listStoredCredentials() {
    clearScreen();
    showHeader("Stored WiFi Networks");
    std::vector<NetworkCredential> nets = _wifiManager->listStoredCredentials();
    if (nets.empty()) { _io->println(F("No stored networks.")); return; }
    for (size_t i = 0; i < nets.size(); i++) {
        SIH_PRINTF(*_io, "%u. %s\n   successful: %lu   last connected: %s\n", (unsigned)(i + 1), nets[i].ssid,
                   (unsigned long)nets[i].successfulConnections, formatLastConnected(nets[i].lastConnected).c_str());
    }
}

void MenuSystem::removeStoredCredential() {
    clearScreen();
    showHeader("Remove Stored Network");
    std::vector<NetworkCredential> nets = _wifiManager->listStoredCredentials();
    if (nets.empty()) { _io->println(F("No stored networks to remove.")); return; }
    for (size_t i = 0; i < nets.size(); i++) SIH_PRINTF(*_io, "%u. %s\n", (unsigned)(i + 1), nets[i].ssid);
    int sel = getNumericInput("Select network to remove (0 to cancel)", 0, (int)nets.size());
    if (sel <= 0) return;
    String ssid = nets[sel - 1].getSSID();
    String confirm = getUserInput("Remove '" + ssid + "'? (y/N)");
    if (confirm.equalsIgnoreCase("y")) {
        _io->println(_wifiManager->removeCredential(ssid) ? F("Network removed.") : F("Failed to remove network."));
    } else {
        _io->println(F("Cancelled."));
    }
}

void MenuSystem::clearAllCredentials() {
    clearScreen();
    showHeader("Clear All Networks");
    _io->println(F("This removes ALL stored WiFi credentials."));
    String confirm = getUserInput("Are you sure? (y/N)");
    if (confirm.equalsIgnoreCase("y")) {
        _wifiManager->clearAllCredentials();
        _io->println(F("All credentials cleared."));
    } else {
        _io->println(F("Cancelled."));
    }
}

void MenuSystem::showSystemStatus() {
    clearScreen();
    showHeader("System Status");
    printSystemStatus(*_io, *_wifiManager);
}

} // namespace sihlib

#endif // SIH_ENABLE_MENU
