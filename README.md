# Serial Interface Handler (SIH) 2.1

A serial command shell for **ESP32** and **ESP8266**: command registry with help, an interactive menu, multi-network WiFi management with non-blocking auto-reconnect, and persistent credential storage. One code base for both chips.

```cpp
#include <SIH.h>
SIH sih(&Serial);

void setup() { sih.begin(115200); }
void loop()  { sih.process(); }
```

Open the serial monitor at 115200 baud, then:

```
> wifi connect "My Network" mypassword
Connecting to My Network...
Connected to My Network
IP address: 192.168.1.50
```

The network is saved and re-joined automatically after every reboot.

## Features

- **One API for both chips.** `#include <SIH.h>`, `SIH sih(&Serial);` - the storage backend (NVS on ESP32, EEPROM on ESP8266) is chosen at compile time.
- **Any serial port.** Takes any `Stream*`: `Serial`, USB-CDC on ESP32-S2/S3/C3, `SoftwareSerial`, ...
- **Non-blocking WiFi.** `begin()` returns immediately; stored networks are tried best-first in the background, and dropped connections are repaired without stalling `loop()`.
- **Up to 5 saved networks**, ranked by success count, least-useful evicted first.
- **Command shell.** Case-insensitive commands, quoted arguments (`wifi connect "My Net" pw`), categorised `help`, backspace/Ctrl-U editing, CR / LF / CRLF terminals.
- **Interactive menu** with masked password entry, scan-and-pick, hidden SSIDs, credential management, system status.
- **Gentle on flash.** Connection attempts are counted in RAM; flash is written only when something worth keeping changes.
- **Modular.** Eight compile-time feature flags; whatever you switch off is compiled out (no code, no RAM, no includes). Run it as a pure serial shell with `SIH_ENABLE_WIFI=0` when your RTOS/firmware owns WiFi.
- **RTOS-ready.** Optional FreeRTOS task (`startTask()`) and thread-safe command registration on ESP32.
- **Terminal comfort.** Up/Down history, Tab completion of command names.
- **Access control.** Optional PIN lock with masked login, brute-force lockout and idle auto-lock.
- **Host-tested.** `test/host/run.sh` builds and runs the code on a PC against mocked cores for ESP32 and ESP8266 across seven flag configurations, plus AddressSanitizer, UBSan and ThreadSanitizer runs.

## Installation

**Arduino IDE:** Library Manager -> search "Serial Interface Handler" (or *Sketch -> Include Library -> Add .ZIP Library*).
**PlatformIO:** `lib_deps = https://github.com/voltvirtuoso/SerialInterfaceHandler.git`

Targets arduino-esp32 2.x/3.x and the ESP8266 Arduino core 3.x (C++11 or newer).

## Feature flags

Everything that is switched off is compiled out. Set flags **for the whole build**:

| Flag | Default | Removes when `0` |
|---|---|---|
| `SIH_ENABLE_WIFI` | 1 | WiFi manager, credential storage (NVS/EEPROM), `wifi` / `creds` / `reconnect` commands, WiFi API of `SIH`, and the menu. **SIH never touches the radio.** |
| `SIH_ENABLE_WIFI_AUTORECONNECT` | 1 | Background reconnect state machine (manual connect and events remain) |
| `SIH_ENABLE_MENU` | 1 | Interactive menu (forced to 0 when WiFi is off) |
| `SIH_ENABLE_SYSTEM_COMMANDS` | 1 | `status`, `system info`, `system reset` |
| `SIH_ENABLE_HISTORY` | 1 | Up/Down command history (`SIH_HISTORY_SIZE`, default 8) |
| `SIH_ENABLE_TAB_COMPLETE` | 1 | Tab completion |
| `SIH_ENABLE_AUTH` | 1 | PIN lock, `login` / `logout` |
| `SIH_ENABLE_RTOS` | 1 on ESP32 | `startTask()` / `stopTask()` and the mutex (ESP8266 has no FreeRTOS) |

Where to set them:

```ini
; PlatformIO
build_flags = -DSIH_ENABLE_WIFI=0 -DSIH_ENABLE_MENU=0
```
```sh
# arduino-cli
arduino-cli compile --build-property "compiler.cpp.extra_flags=-DSIH_ENABLE_WIFI=0" ...
```
Arduino IDE: uncomment the lines in `src/SIH_Config.h` inside the library folder.

**Do not `#define` flags inside a sketch.** The library sources are compiled separately, so sketch and library would disagree about the class layout. SIH detects this at link time and fails with `undefined reference to SIH_build_flags_differ_between_sketch_and_library_...` instead of corrupting memory. `SIH::features()` returns the compiled-in feature list (shown by `status`).

Code written against a disabled feature simply does not compile; wrap it in `#if SIH_ENABLE_WIFI` etc. (all bundled examples do).

### When your RTOS / firmware owns WiFi

Two levels, depending on how strictly SIH must stay away:

```cpp
// 1. Compile-time (recommended): SIH has no WiFi code at all   ->  -DSIH_ENABLE_WIFI=0
// 2. Run-time: keep the commands, but SIH never configures or reconnects WiFi by itself
sih.setWiFiManaged(false);     // before begin(); explicit 'wifi connect' / 'wifi auto' still work
```

## Built-in commands

| Command | Description |
|---|---|
| `help [command\|category]` | All commands by category, or details for one |
| `?` | Quick help |
| `menu` | Interactive menu (`0` exits, `b` returns to the main menu) |
| `status` | Chip, memory, WiFi and saved networks |
| `wifi scan` | List networks (strongest first, `[saved]` marker) |
| `wifi connect <ssid> [password]` | Connect and save on success. Quote names with spaces |
| `wifi status` / `wifi auto` / `wifi disconnect` | `disconnect` pauses background reconnect until `wifi auto` |
| `creds list` / `creds remove <ssid>` / `creds clear` | Stored networks (passwords are never printed) |
| `reconnect` | Try the stored networks now |
| `system info` / `system reset` | Chip info / reboot |
| `login [pin]` / `logout` | Unlock / lock the shell (only with a PIN set) |

## Adding your own commands

```cpp
sih.registerCommand("led", [](const std::vector<String>& args) {
    if (args.empty()) { sih.out().println("Usage: led on|off"); return; }
    digitalWrite(LED_BUILTIN, args[0] == "on" ? HIGH : LOW);
}, "Control the LED", "led on|off", "hardware");
```

`registerCommand(name, callback, description, usage, category)` - category groups the command in `help`. Registering a name that already exists (including built-ins such as `status`) replaces it. `unregisterCommand(name)` removes one. See `examples/CustomCommands`.

## RTOS task mode (ESP32)

```cpp
sih.begin(115200);
sih.startTask(6144, 1, tskNO_AFFINITY);   // stack bytes, priority, core
// loop() is free for your own work
```

`process()` then runs in its own FreeRTOS task. Command callbacks execute in that task, `registerCommand()` / `unregisterCommand()` are mutex-protected, and `stopTask()` ends it again. Data shared between your callbacks and other tasks is your responsibility (queue, mutex, atomic). See `examples/RTOSTask`.

## Terminal features

- **History:** Up/Down recall the last `SIH_HISTORY_SIZE` (8) commands; consecutive duplicates are stored once; passwords typed in masked prompts are never stored.
- **Tab completion:** completes command names (`sta<Tab>` -> `status `); a second Tab lists the candidates.
- Works with any VT100-style terminal (PuTTY, Tera Term, `screen`, `minicom`, the Arduino serial monitor has no key events, so use a real terminal for these two).

## Access control (PIN lock)

```cpp
sih.setAccessPin("4242");     // locked from now on; empty string disables
sih.setAutoLock(120000);      // re-lock after 2 min without commands
```

While locked only `help` and `login` work. `login <pin>` or just `login` (PIN typed masked). After 3 wrong PINs login is refused for 30 s (`SIH_AUTH_MAX_ATTEMPTS`, `SIH_AUTH_LOCKOUT_MS`). The PIN is compared in constant time and kept in RAM only. This is a convenience lock for a serial console, not a substitute for physical security; the WiFi passwords on flash are still plain text (see below). See `examples/SecureShell`.

## WiFi events

```cpp
sih.onWiFiConnected([](const String& ssid) { /* start MQTT, NTP, OTA ... */ });
sih.onWiFiDisconnected([]() { /* stop network services */ });
```

Fires exactly once per transition, whether SIH, an explicit command or another component caused it. Callbacks run inside `process()`.

## Configuration

Setters (all optional):

| Call | Default | Meaning |
|---|---|---|
| `setPrompt("> ")` | none | Printed after each command |
| `setEcho(bool)` | `true` | Echo typed characters (turn off if your terminal echoes locally) |
| `setTimeout(ms)` | `60000` | Menu inactivity timeout |
| `setHostname(name)` | `esp32-sih` / `esp8266-sih` | Call **before** `begin()` |
| `setAutoReconnect(bool)` | `true` | Background reconnect to stored networks |
| `setReconnectInterval(ms)` | `10000` | Wait between background rounds |
| `setConnectTimeout(ms)` | `15000` | Per-network connect timeout |
| `setVerbose(bool)` | `true` | Print background WiFi events (`WiFi: connected to ...`) |
| `setAnsi(bool)` | `false` | Use ANSI clear-screen in menus |
| `setIdleHook(fn)` | none | Called while a menu prompt waits (see below) |
| `setWiFiManaged(bool)` | `true` | `false`: SIH never configures/reconnects WiFi on its own (before `begin()`) |
| `setAccessPin(pin)` / `setAutoLock(ms)` / `lock()` | off | PIN lock (see above) |

Further compile-time options (set like the feature flags, see above):

`SIH_NVS_NAMESPACE` ("wifi_creds"), `SIH_EEPROM_SIZE` (1024), `SIH_EEPROM_OFFSET` (0, ESP8266: move SIH's data if you use EEPROM yourself), `SIH_MAX_LINE_LENGTH` (128), `SIH_HISTORY_SIZE` (8), `SIH_AUTH_MAX_ATTEMPTS` (3), `SIH_AUTH_LOCKOUT_MS` (30000), `SIH_DEFAULT_*_MS`.

## Behaviour worth knowing

- **`begin()` does not wait for WiFi.** Use `sih.waitForWiFi(ms)` if your setup needs a connection first.
- **The menu is modal.** While a menu prompt waits for typing, `process()` does not return (30 s idle limit per prompt). Use `setIdleHook()` to keep time-critical work alive during that time. Command mode never blocks, except `wifi connect` / `wifi auto` / `reconnect`, which wait up to the connect timeout per network.
- **Passwords:** stored in plain text in NVS/EEPROM. On ESP32 use flash encryption / NVS encryption if the device can be physically accessed. Passwords typed as `wifi connect <ssid> <password>` are echoed by the terminal; the menu masks them. Valid WPA passphrases are 8-63 characters (or 64 hex digits); an empty password means an open network.
- **Serial monitor line ending:** "Newline" or "Both NL & CR".

## Platform notes

| | ESP32 | ESP8266 |
|---|---|---|
| Credential storage | NVS (`Preferences`), namespace `wifi_creds` | EEPROM, `SIH_EEPROM_SIZE` bytes from `SIH_EEPROM_OFFSET` |
| Serial | any `Stream*` incl. USB-CDC | any `Stream*` |
| Format strings | RAM | flash (`printf_P`) |

## API (summary)

```cpp
class SIH {
  SIH(Stream* port);
  bool   begin(uint32_t baud = 115200);        // baud 0 = don't touch the port
  void   process();                            // call from loop()
  bool   registerCommand(name, cb, description, usage, category = "general");
  bool   unregisterCommand(name);
  bool   isConnected(); String getConnectedSSID(); String getLocalIP();
  bool   waitForWiFi(uint32_t timeoutMs);
  Stream& out();                               // the port, for use in command callbacks
  static String features();                    // compiled-in feature list
  bool   startTask(stackBytes = 6144, priority = 1, core = tskNO_AFFINITY);   // RTOS flag
  void   stopTask();
  // + the setters from the Configuration table
};
```

Internals (`WiFiManager`, `CredentialStore`, `CommandHandler`, `MenuSystem`, ...) live in namespace `sihlib` so they cannot clash with other libraries; see `src/SIH.h`.

## Migrating from 2.0

No source changes needed. New: flags, RTOS task, history/completion, PIN lock, WiFi callbacks, `setWiFiManaged()`. The header gained `SIH_Config.h`; `SIH_Core.cpp` was split into `SIH_Shell.cpp` / `SIH_WiFi.cpp` / `SIH_Menu.cpp` (relevant only if you vendored the files).

## Migrating from 1.x

Most sketches need no change (`#include <SIH.h>`, `SIH sih(&Serial);`, `sih.begin()`, `sih.process()`, `sih.registerCommand(...)`). Things that differ:

- `SIH` is now a real class, not a macro; `SIH_STORAGE` is gone. `ESP32_SIH.h` / `ESP8266_SIH.h` still exist as shims (`ESP32_SIH` / `ESP8266_SIH` are typedefs of `SIH`).
- Internal classes moved into `namespace sihlib` (the old global `WiFiManager` collided with the popular WiFiManager library).
- `begin()` no longer blocks while auto-connecting; use `waitForWiFi()`.
- The constructor takes any `Stream*` (was `HardwareSerial*`), so USB-CDC boards compile.
- Command names are case-insensitive and arguments can be quoted. `registerCommand` returns `bool`.
- `creds clear` / "Clear All Networks" no longer drops the current connection.
- ESP32 stored data is read as before. ESP8266 EEPROM uses a new format and migrates 1.x data automatically (see CHANGELOG for the 1.x bug this fixes).

## Tests

```sh
sh test/host/run.sh             # needs only g++: ESP32 + ESP8266 x 7 flag configurations, mocked cores,
                                # real threads for the RTOS task, link-time flag-mismatch guard, C++11..C++2b
sh test/host/check_examples.sh  # every example under five flag configurations
```

CI (`.github/workflows/ci.yml`) runs both and additionally compiles the examples with the real cores for ESP32, ESP32-S3, ESP32-C3 and ESP8266, including a no-WiFi build. Sanitizer runs (`-fsanitize=address,undefined` and `-fsanitize=thread`) are part of the release checklist, see `CONTRIBUTING.md`.

## License

MIT - see `LICENSE`.
