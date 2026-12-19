/**
 * @file SIH_Config.h
 * @brief Library-wide feature switches for Serial Interface Handler.
 *
 * Edit this file, or pass the same macros as compiler flags for the WHOLE build
 * (PlatformIO: build_flags = -DSIH_ENABLE_WIFI=0 ; arduino-cli: --build-property
 * "compiler.cpp.extra_flags=-DSIH_ENABLE_WIFI=0"). Do NOT #define them inside a
 * sketch: the library is compiled separately, so the sketch and the library would
 * disagree about the class layout (the linker reports this, see SIH.h).
 *
 * Every switch that is turned off is compiled out completely (code, RAM, includes).
 * Values already defined by the build flags win over anything written here.
 */
#ifndef SIH_CONFIG_H
#define SIH_CONFIG_H

// WiFi manager + credential storage. Set to 0 when your firmware / RTOS owns WiFi:
// SIH then never touches the radio. (Also removes the menu, which needs WiFi.)
//#define SIH_ENABLE_WIFI                 0

// Background reconnect to stored networks.
//#define SIH_ENABLE_WIFI_AUTORECONNECT   0

// Interactive menu.
//#define SIH_ENABLE_MENU                 0

// 'status' and 'system info|reset' commands.
//#define SIH_ENABLE_SYSTEM_COMMANDS      0

// Up/Down command history and Tab completion.
//#define SIH_ENABLE_HISTORY              0
//#define SIH_ENABLE_TAB_COMPLETE         0

// PIN lock (login / logout / auto-lock).
//#define SIH_ENABLE_AUTH                 0

// FreeRTOS task + mutex (ESP32 only).
//#define SIH_ENABLE_RTOS                 0

#endif // SIH_CONFIG_H
