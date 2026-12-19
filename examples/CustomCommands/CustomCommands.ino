/**
 * SIH - CustomCommands
 *
 * Adds application commands next to the built-in ones:
 *   led on|off|toggle      gpio <pin> <0|1>      adc [pin]      uptime
 *
 * Arguments that contain spaces must be quoted:  say "hello world"
 * Commands show up in 'help' under their category.
 */
#include <SIH.h>

#ifndef LED_BUILTIN
  #define LED_BUILTIN 2
#endif
#if defined(ESP8266)
  #define LED_ON  LOW            // the built-in LED is active-low on most ESP8266 boards
  #define LED_OFF HIGH
  #define DEFAULT_ADC_PIN A0
#else
  #define LED_ON  HIGH
  #define LED_OFF LOW
  #define DEFAULT_ADC_PIN 34
#endif

SIH sih(&Serial);
bool ledState = false;

void setLed(bool on) {
    ledState = on;
    digitalWrite(LED_BUILTIN, on ? LED_ON : LED_OFF);
}

void registerCommands() {
    // registerCommand(name, callback, description, usage, category)

    sih.registerCommand("led", [](const std::vector<String>& args) {
        String a = args.empty() ? String("") : args[0];
        if (a == "on")          setLed(true);
        else if (a == "off")    setLed(false);
        else if (a == "toggle") setLed(!ledState);
        else { sih.out().println("Usage: led on|off|toggle"); return; }
        sih.out().printf("LED is %s\n", ledState ? "on" : "off");
    }, "Control the built-in LED", "led on|off|toggle", "hardware");

    sih.registerCommand("gpio", [](const std::vector<String>& args) {
        if (args.size() < 2) { sih.out().println("Usage: gpio <pin> <0|1>"); return; }
        int pin = args[0].toInt();
        int level = args[1].toInt() ? HIGH : LOW;
        pinMode(pin, OUTPUT);
        digitalWrite(pin, level);
        sih.out().printf("GPIO %d -> %d\n", pin, level);
    }, "Drive a GPIO pin", "gpio <pin> <0|1>", "hardware");

    sih.registerCommand("adc", [](const std::vector<String>& args) {
        int pin = args.empty() ? DEFAULT_ADC_PIN : (int)args[0].toInt();
        sih.out().printf("ADC pin %d = %d\n", pin, analogRead(pin));
    }, "Read an analog input", "adc [pin]", "hardware");

    sih.registerCommand("uptime", [](const std::vector<String>&) {
        sih.out().printf("Up %lu s", (unsigned long)(millis() / 1000));
#if SIH_ENABLE_WIFI
        sih.out().printf(", WiFi %s", sih.isConnected() ? sih.getLocalIP().c_str() : "offline");
#endif
        sih.out().println();
    }, "Seconds since boot", "uptime", "general");

    sih.registerCommand("say", [](const std::vector<String>& args) {
        for (size_t i = 0; i < args.size(); i++) { sih.out().print(args[i]); sih.out().print(' '); }
        sih.out().println();
    }, "Echo arguments (try quotes)", "say <text...>", "general");
}

void setup() {
    pinMode(LED_BUILTIN, OUTPUT);
    setLed(false);

#if SIH_ENABLE_WIFI
    sih.setHostname("my-esp");        // optional; call before begin()
    sih.setReconnectInterval(15000);  // optional; retry stored networks every 15 s when offline
#endif
    registerCommands();               // commands registered before begin() override built-ins of the same name
    sih.begin(115200);
}

unsigned long lastBeat = 0;

void loop() {
    sih.process();

    // Non-blocking application work: heartbeat every 30 s
    if (millis() - lastBeat > 30000) {
        lastBeat = millis();
#if SIH_ENABLE_WIFI
        if (sih.isConnected()) sih.out().printf("[heartbeat] %s %s\n", sih.getConnectedSSID().c_str(), sih.getLocalIP().c_str());
#else
        sih.out().println("[heartbeat]");
#endif
    }
}
