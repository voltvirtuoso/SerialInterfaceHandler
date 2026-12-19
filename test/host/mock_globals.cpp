#include "Arduino.h"
#include "WiFiMock.h"
#include "EEPROM.h"
std::atomic<uint32_t> g_now(100000);
bool g_restarted = false;
MockEsp ESP;
MockWiFi WiFi;
MockEeprom EEPROM;
