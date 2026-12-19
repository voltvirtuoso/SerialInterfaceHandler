/**
 * SIH - BasicUsage
 *
 * Works unchanged on ESP32 (incl. S2/S3/C3 with USB-CDC) and ESP8266.
 *
 * 1. Upload, open the Serial Monitor at 115200 baud (line ending: "Both NL & CR" or "Newline").
 * 2. Type  help   for commands,  menu  for the interactive menu.
 * 3. Connect to WiFi once:  wifi connect "My Network" mypassword
 *    The network is stored and re-joined automatically after every reboot.
 */
#include <SIH.h>

SIH sih(&Serial);

void setup() {
    sih.setPrompt("> ");          // optional
    if (!sih.begin(115200)) {     // starts Serial, loads saved networks, reconnects in the background
        while (true) delay(1000);
    }

#if SIH_ENABLE_WIFI
    // Optional: block here until WiFi is up (or give up after 20 s).
    // Skip this if your sketch should start working right away.
    if (sih.waitForWiFi(20000)) {
        sih.out().println("Online at " + sih.getLocalIP());
    }
#endif
}

void loop() {
    sih.process();                // non-blocking: shell, menu timeout and WiFi reconnects
    // ... your own non-blocking code here ...
}
