/**
 * SIH - SecureShell
 *
 * PIN-protected shell with idle auto-lock, plus WiFi event callbacks.
 *   login 4242   (or just  login  and type the PIN masked)      logout
 * Only 'help' and 'login' work while locked. After 3 wrong PINs, login is
 * disabled for 30 s. CHANGE THE PIN before deploying.
 */
#include <SIH.h>

SIH sih(&Serial);

void setup() {
#if SIH_ENABLE_AUTH
    sih.setAccessPin("4242");
    sih.setAutoLock(120000);                   // lock again after 2 minutes without commands
#endif

#if SIH_ENABLE_WIFI
    sih.onWiFiConnected([](const String& ssid) {
        sih.out().println("[event] WiFi up: " + ssid);   // start MQTT / NTP / OTA here
    });
    sih.onWiFiDisconnected([]() {
        sih.out().println("[event] WiFi down");          // stop network services here
    });
#endif

    sih.registerCommand("reboot", [](const std::vector<String>&) {
        sih.out().println("Rebooting...");
        delay(100);
        ESP.restart();
    }, "Restart the device", "reboot", "app");

    sih.begin(115200);
}

void loop() {
    sih.process();
}
