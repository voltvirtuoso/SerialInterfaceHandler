# Changelog

## 2.1.0

### Added
- **Feature flags** (`SIH_ENABLE_WIFI`, `_WIFI_AUTORECONNECT`, `_MENU`, `_SYSTEM_COMMANDS`, `_HISTORY`, `_TAB_COMPLETE`, `_AUTH`, `_RTOS`), configurable in `SIH_Config.h` or via compiler flags. Disabled features are compiled out completely; with `SIH_ENABLE_WIFI=0` SIH never touches the radio (for firmware/RTOS builds that own WiFi). `SIH::features()` reports what is compiled in.
- Link-time **configuration consistency guard**: building the sketch and library with different flags fails at link time with a descriptive symbol instead of silently corrupting memory.
- `setWiFiManaged(false)`: runtime "hands off the radio" mode.
- **FreeRTOS task mode** (`startTask` / `stopTask`, ESP32) with a recursive mutex around `process()`, `registerCommand()` and `unregisterCommand()`.
- **Command history** (Up/Down) and **Tab completion** in the line editor.
- **PIN lock**: `setAccessPin`, `setAutoLock`, `lock`, `login [pin]` (masked), `logout`, brute-force lockout, constant-time compare.
- **WiFi event callbacks**: `onWiFiConnected(ssid)` / `onWiFiDisconnected()`, one call per transition.
- Examples `RTOSTask` and `SecureShell`; `test/host/check_examples.sh`.

### Changed
- Sources split into `SIH.cpp`, `SIH_Shell.cpp`, `SIH_WiFi.cpp`, `SIH_Menu.cpp` so whole modules drop out of the build.
- `SIH_VERSION` is now `2.1.0`; the `?` quick help lists only commands that exist in the build.
- Test suite runs a seven-configuration matrix and the C++11..C++2b standards sweep; verified clean under AddressSanitizer, UBSan and ThreadSanitizer.

## 2.0.0

Rewrite of the library around a single shared code base (the ESP32 and ESP8266 sources were ~90 KB of near-duplicates).

### Fixed
- **ESP8266 EEPROM corruption:** the header struct is 8 bytes but records started at byte 6, so every header write overwrote the first two bytes of the first saved SSID. New layout is aligned; 1.x data is migrated on first boot (a slot damaged by this bug cannot be recovered and is dropped).
- **Success counter incremented twice** per save (`saveNetwork` + `markConnectionSuccessful`).
- **Flash wear:** every connection attempt wrote to flash, including endless retries while the AP was down. Attempts are now RAM-only.
- **Empty input could not be entered** in prompts (default answers like "[y]" never worked).
- **SSIDs/passwords with spaces** could not be used from the command line; arguments can now be quoted.
- **Blocking auto-reconnect:** `process()` could stall for up to 15 s per stored network every 30 s. Reconnects now run as a non-blocking state machine.
- **Explicit disconnect was undone** by background reconnects; `wifi disconnect` now pauses them.
- `lastConnected` stored `millis()` (meaningless after reboot); it now stores Unix time when the clock is set.
- `Serial` was hard-coded in several places instead of the configured port.
- ESP32 help text said "ESP8266"; clear-credentials text said "EEPROM" on ESP32.
- `std::map` held a pair with an incomplete type (`CommandInfo` declared after use).
- `WiFi.scanNetworks()` results were never released; duplicate SSIDs were listed; hidden networks were never flagged.
- No forced 19.5 dBm TX power any more (can brown out small boards); `WiFi.persistent(false)` avoids WiFi-stack flash writes.
- Header-level `static const` globals and unscoped class names (clashed with other libraries) removed.

### Added
- Any `Stream*` as port (USB-CDC on ESP32-S2/S3/C3, SoftwareSerial, ...).
- Non-blocking line editor (CR/LF/CRLF, backspace, Ctrl-U, arrow-key escape sequences ignored), quoted arguments, case-insensitive commands, `unregisterCommand`.
- Password validation, wrong-password detection with a readable reason, scan sorted by RSSI with `[saved]` markers and auth type.
- Menu: whole-line selection, "Press Enter to continue" instead of fixed delays, Connect by SSID (hidden networks), Disconnect, System submenu (status, restart), `0`/`b` navigation, optional ANSI clear.
- `waitForWiFi()`, `getLocalIP()`, `setHostname()`, `setReconnectInterval()`, `setConnectTimeout()`, `setAutoReconnect()`, `setPrompt()`, `setEcho()`, `setVerbose()`, `setIdleHook()`.
- Host tests (`test/host`) for both targets and a CI workflow.

### Changed
- `begin()` no longer blocks for WiFi (see `waitForWiFi()`).
- Internals live in `namespace sihlib`; `SIH` is a class, not a macro. `ESP32_SIH.h` / `ESP8266_SIH.h` remain as shims.
- Examples replaced by `BasicUsage` and `CustomCommands` (work on both chips).

## 1.0.0
Initial release.
