/**
 * SIH - RTOSTask  (ESP32)
 *
 * Runs the shell in its own FreeRTOS task so loop() is never touched by it.
 * Command callbacks execute in the SIH task; registerCommand() is thread-safe.
 * Protect data that both loop() and a command touch (volatile / mutex / queue).
 *
 * If your firmware owns WiFi itself, build with  -DSIH_ENABLE_WIFI=0  (see README,
 * "Feature flags") and SIH becomes a pure serial shell that never touches the radio.
 * On ESP8266 (no FreeRTOS) this sketch falls back to calling process() from loop().
 */
#include <SIH.h>

SIH sih(&Serial);

volatile uint32_t counter = 0;

void setup() {
    sih.registerCommand("counter", [](const std::vector<String>&) {
        sih.out().printf("counter = %lu\n", (unsigned long)counter);
    }, "Show the loop() counter", "counter", "app");

    sih.begin(115200);

#if SIH_ENABLE_RTOS
    // stack bytes, priority, core (tskNO_AFFINITY lets the scheduler choose)
    if (!sih.startTask(6144, 1, tskNO_AFFINITY)) {
        sih.out().println("could not start the SIH task");
    }
#endif
}

void loop() {
#if !SIH_ENABLE_RTOS
    sih.process();
#endif
    counter = counter + 1;     // your time-critical work runs undisturbed
    delay(10);
}
