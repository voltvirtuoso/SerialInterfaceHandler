// Host-side tests for SIH. Build: see run.sh
#include "SIH.h"
#include "mock_serial.h"
#include <memory>
#include <iostream>

#if !SIH_ENABLE_WIFI
int main() { return 0; }          // WiFi tests only apply when WiFi is compiled in
#else

static int g_fail = 0, g_pass = 0;
#define CHECK(cond) do { if (cond) { g_pass++; } else { g_fail++; std::cerr << "FAIL " << __LINE__ << ": " #cond "\n"; } } while (0)
#define CHECK_HAS(hay, needle) do { if ((hay).find(needle) != std::string::npos) { g_pass++; } else { g_fail++; \
    std::cerr << "FAIL " << __LINE__ << ": expected output to contain \"" << needle << "\"\n--- output ---\n" << (hay) << "\n--------------\n"; } } while (0)
#define CHECK_NOT(hay, needle) do { if ((hay).find(needle) == std::string::npos) { g_pass++; } else { g_fail++; \
    std::cerr << "FAIL " << __LINE__ << ": output must NOT contain \"" << needle << "\"\n--- output ---\n" << (hay) << "\n--------------\n"; } } while (0)

static void run(SIH& s, uint32_t ms) { for (uint32_t t = 0; t < ms; t += 50) { s.process(); delay(50); } }
static std::string cmd(SIH& s, MockSerial& io, const std::string& line, uint32_t ms = 300) {
    io.take(); io.feed(line + "\r\n"); run(s, ms); return io.take();
}
static void wipeStorage() {
#if defined(ESP32)
    Preferences::store().clear();
#else
    EEPROM.mem.assign(EEPROM.mem.size(), 0xFF);
#endif
}

int main() {
    // ---- tokenizer ----------------------------------------------------------
    {
        std::vector<String> t = sihlib::CommandHandler::tokenize("wifi connect \"My Home Net\" 'p w' plain it's");
        CHECK(t.size() == 6);
        CHECK(t[0] == "wifi" && t[2] == "My Home Net" && t[3] == "p w" && t[4] == "plain" && t[5] == "it's");
        std::vector<String> e = sihlib::CommandHandler::tokenize("a \"\" b");
        CHECK(e.size() == 3 && e[1].length() == 0);
        std::vector<String> q = sihlib::CommandHandler::tokenize("x \"say \\\"hi\\\"\"");
        CHECK(q.size() == 2 && q[1] == "say \"hi\"");
        CHECK(sihlib::CommandHandler::tokenize("   ").empty());
    }

    wipeStorage();
    WiFi.air["My Net"]    = {String("password123"), -55, 3, 1};
    WiFi.air["Other"]     = {String("rightpass1"),  -70, 3, 6};
    WiFi.air["CoffeeOpen"] = {String(""),           -80, 0, 11};

    MockSerial io;
    std::unique_ptr<SIH> sih(new SIH(&io));

    // ---- begin / banner / help ----------------------------------------------
    sih->registerCommand("echoargs", [&io](const std::vector<String>& a) {
        io.printf("n=%u", (unsigned)a.size());
        for (size_t i = 0; i < a.size(); i++) io.printf("[%s]", a[i].c_str());
        io.println();
    }, "Echo arguments", "echoargs ...", "demo");
    CHECK(sih->begin(115200));
    CHECK(io.baud == 115200);
    std::string boot = io.take();
    CHECK_HAS(boot, "Serial Interface Handler v2.1.0");
    CHECK_HAS(boot, "No saved WiFi networks");

    std::string h = cmd(*sih, io, "help");
    CHECK_HAS(h, "--- wifi ---");
    CHECK_HAS(h, "echoargs");
    CHECK_HAS(h, "Echo arguments");
    CHECK_HAS(cmd(*sih, io, "help wifi"), "Command: wifi");
    CHECK_HAS(cmd(*sih, io, "help demo"), "Command: echoargs");
    CHECK_HAS(cmd(*sih, io, "nonsense"), "Unknown command: nonsense");
    CHECK_HAS(cmd(*sih, io, "ECHOARGS one \"two words\" 3"), "n=3[one][two words][3]");

    // ---- line editing --------------------------------------------------------
    {
        io.take();
        io.feed("status\r\nstatus\r\n");                 // CRLF must not produce extra empty lines
        run(*sih, 200);
        std::string o = io.take(); size_t n = 0, p = 0;
        while ((p = o.find("SIH version", p)) != std::string::npos) { n++; p++; }
        CHECK(n == 2);
        io.feed("statx\bus\n"); run(*sih, 200);        // backspace + LF-only terminator
        CHECK_HAS(io.take(), "SIH version");
        io.feed("\x1b[A\x1b[Bstatus\r"); run(*sih, 200); // arrow keys ignored, CR-only terminator
        CHECK_HAS(io.take(), "SIH version");
    }

    // ---- wifi connect: success, failure, validation ---------------------------
    sih->setAutoReconnect(false);                      // keep this block independent of background retries
    std::string o = cmd(*sih, io, "wifi connect \"My Net\" password123", 3000);
    CHECK_HAS(o, "Connected to My Net");
    CHECK_HAS(o, "192.168.1.50");
    CHECK(sih->isConnected());
    CHECK(sih->getConnectedSSID() == "My Net");
    CHECK_HAS(cmd(*sih, io, "creds list"), "My Net  (successful: 1)");      // counted once, not twice

    o = cmd(*sih, io, "wifi connect Other wrongpass1", 3000);
    CHECK_HAS(o, "Failed to connect to Other");
    CHECK_NOT(cmd(*sih, io, "creds list"), "Other");
    CHECK_HAS(cmd(*sih, io, "wifi connect Other short"), "at least 8 characters");
    CHECK_HAS(cmd(*sih, io, "wifi connect \"\" x"), "SSID is empty");
    CHECK_HAS(cmd(*sih, io, "wifi connect CoffeeOpen", 3000), "Connected to CoffeeOpen");
    CHECK_HAS(cmd(*sih, io, "wifi connect \"My Net\" password123", 3000), "Connected to My Net");
    CHECK_HAS(cmd(*sih, io, "creds list"), "My Net  (successful: 2)");
    CHECK_HAS(cmd(*sih, io, "wifi scan", 3000), "My Net");

    sih->setAutoReconnect(true);

#if SIH_ENABLE_WIFI_AUTORECONNECT
    // ---- reboot: credentials persist, background reconnect, no blocking begin --
    sih.reset();
    WiFi.disconnect();
    io.take();
    sih.reset(new SIH(&io));
    uint32_t t0 = millis();
    CHECK(sih->begin(0));
    CHECK(millis() - t0 < 1000);                       // begin() must not block for WiFi
    CHECK_HAS(io.take(), "Connecting to 2 stored network(s) in the background");
    CHECK(sih->waitForWiFi(40000));
    CHECK(sih->getConnectedSSID() == "My Net");        // most successful network goes first
    CHECK_HAS(io.take(), "WiFi: connected to My Net");

    // ---- connection drop is noticed and repaired -------------------------------
    int calls = WiFi.beginCalls;
    WiFi.dropNow = true;
    run(*sih, 500);
    CHECK_HAS(io.take(), "WiFi: connection lost");
    CHECK(sih->waitForWiFi(40000));
    CHECK(WiFi.beginCalls > calls);

    // ---- explicit disconnect pauses background reconnect -----------------------
    CHECK_HAS(cmd(*sih, io, "wifi disconnect"), "Disconnected");
    calls = WiFi.beginCalls;
    run(*sih, 60000);
    CHECK(!sih->isConnected());
    CHECK(WiFi.beginCalls == calls);
    CHECK_HAS(cmd(*sih, io, "wifi auto", 8000), "Connected to");
    CHECK(sih->isConnected());

#endif

#if SIH_ENABLE_MENU
    // ---- interactive menu (blocking prompts, CRLF straddling) -------------------
    // The whole conversation is queued up front: prompts consume it line by line.
    sih->setAutoReconnect(false);
    io.take();
    io.feed("menu\r\n"          // open menu
            "1\r\n"             // WiFi Configuration
            "1\r\n"             // Scan and Connect
            "3\r\n"             // 3rd network by RSSI = the open one
            "\r\n"              // Press Enter to continue
            "2\r\n"             // Connect by SSID
            "Other\r\n"
            "rightpass1\r\n"    // masked password prompt
            "\r\n"              // Press Enter to continue
            "0\r\n");           // exit
    run(*sih, 6000);
    o = io.take();
    CHECK_HAS(o, "WiFi Configuration");
    CHECK_HAS(o, "Select network (0 to cancel)");
    CHECK_HAS(o, "[saved]");
    CHECK_HAS(o, "Connected to CoffeeOpen");           // open network: no password prompt for it
    CHECK_HAS(o, "Press Enter to continue");
    CHECK_HAS(o, "Enter WiFi password");
    CHECK_NOT(o, "rightpass1");                        // password must be masked
    CHECK_HAS(o, "**********");
    CHECK_HAS(o, "Connected to Other");
    CHECK_HAS(o, "Exited menu mode");
    CHECK_HAS(cmd(*sih, io, "creds list"), "Other");
    sih->setAutoReconnect(true);

    // idle hook runs while a prompt is waiting
    {
        int ticks = 0;
        sih->setIdleHook([&ticks]() { ticks++; });
        io.feed("menu\r\n1\r\n2\r\n");             // ... Connect by SSID, then stay silent
        run(*sih, 200);
        CHECK(ticks > 100);
        io.take();
        sih->setIdleHook(nullptr);
        run(*sih, 1000);
    }

    // ---- menu inactivity timeout ------------------------------------------------
    sih->setTimeout(2000);
    io.feed("menu\r\n"); run(*sih, 300); io.take();
    run(*sih, 3000);
    CHECK_HAS(io.take(), "Menu timeout");
    CHECK_HAS(cmd(*sih, io, "status"), "SIH version");  // back in command mode

#else
    CHECK_HAS(cmd(*sih, io, "wifi connect Other rightpass1", 3000), "Connected to Other");
    CHECK_HAS(cmd(*sih, io, "menu"), "Unknown command: menu");
#endif

    // ---- credential management ----------------------------------------------------
    CHECK_HAS(cmd(*sih, io, "creds remove Other"), "Network removed");
    CHECK_HAS(cmd(*sih, io, "creds remove Other"), "Network not found");
    CHECK_HAS(cmd(*sih, io, "creds clear"), "cleared");
    CHECK_HAS(cmd(*sih, io, "creds list"), "No stored credentials");

    // ---- storage eviction: 6th network replaces the least useful ---------------------
    {
        sihlib::CredentialStore st;
        CHECK(st.begin());
        st.clearAllNetworks();
        for (int i = 0; i < 5; i++) {
            String n = String("net") + String(i);
            st.saveNetwork(n, "password123");
            for (int k = 0; k < i; k++) st.markConnectionSuccessful(n);   // net0 has 0 successes
        }
        CHECK(st.getNetworkCount() == 5);
        st.saveNetwork("net5", "password123");
        CHECK(st.getNetworkCount() == 5);
        sihlib::NetworkCredential c;
        CHECK(!st.getNetwork("net0", c));
        CHECK(st.getNetwork("net5", c));
        CHECK(st.getNetwork("net4", c) && c.successfulConnections == 4);
        // survives re-initialisation
        sihlib::CredentialStore st2;
        CHECK(st2.begin());
        CHECK(st2.getNetworkCount() == 5);
        CHECK(st2.getNetwork("net4", c) && c.successfulConnections == 4);
        st2.clearAllNetworks();
    }

    // ---- unregister / user command overrides built-in ---------------------------------
    {
        MockSerial io2;
        SIH s2(&io2);
        s2.registerCommand("status", [&io2](const std::vector<String>&) { io2.println("custom status"); }, "mine", "status", "system");
        s2.begin(0);
        io2.take();
        CHECK_HAS(cmd(s2, io2, "status"), "custom status");
        CHECK(s2.unregisterCommand("echoargs") == false);
        s2.setPrompt("> ");
        CHECK_HAS(cmd(s2, io2, "status"), "> ");
    }

    // ---- WiFi event callbacks ----------------------------------------------------------------
    {
        WiFi.disconnect();
        MockSerial io3;
        SIH s3(&io3);
        String seen; int downs = 0, ups = 0;
        s3.onWiFiConnected([&](const String& ssid) { seen = ssid; ups++; });
        s3.onWiFiDisconnected([&]() { downs++; });
        s3.begin(0);
        CHECK_HAS(cmd(s3, io3, "wifi connect \"My Net\" password123", 3000), "Connected to My Net");
        CHECK(seen == "My Net" && ups == 1 && downs == 0);
        WiFi.dropNow = true;                           // link drops: callback fires exactly once
        run(s3, 500);
        CHECK(downs == 1);
        run(s3, 500);
        CHECK(downs == 1);
        s3.setAutoReconnect(false);
        CHECK_HAS(cmd(s3, io3, "wifi auto", 3000), "Connected to");
        CHECK(ups == 2);
        cmd(s3, io3, "wifi disconnect");
        CHECK(downs == 2);                             // explicit disconnect reports too
    }

    // ---- unmanaged mode: SIH must not touch the radio on its own -----------------------------
    {
        WiFi.disconnect();
        MockSerial io4;
        SIH s4(&io4);
        s4.setWiFiManaged(false);
        int modes = WiFi.modeCalls, begins = WiFi.beginCalls;
        s4.begin(0);
        run(s4, 40000);                                // a saved network exists, but nothing may happen
        CHECK(WiFi.modeCalls == modes);
        CHECK(WiFi.beginCalls == begins);
        CHECK_HAS(io4.take(), "not managed by SIH");
        CHECK_HAS(cmd(s4, io4, "status"), "(not managed by SIH)");
        CHECK_HAS(cmd(s4, io4, "wifi auto", 8000), "Connected to");     // explicit use still works
    }

#if defined(ESP8266)
    // ---- ESP8266: migrate the SIH 1.x EEPROM layout ----------------------------------------
    {
        EEPROM.mem.assign(SIH_EEPROM_SIZE, 0xFF);
        uint32_t magicV1 = 0x5746434EUL;
        EEPROM.put(0, magicV1);
        EEPROM.write(4, 2); EEPROM.write(5, 0);
        sihlib::NetworkCredential a, b;
        a.set("Broken", "password123");                          // slot 0: first 2 bytes clobbered by 1.x header write
        b.set("OldHome", "oldpassword1"); b.successfulConnections = 7;
        EEPROM.put(6, a);
        EEPROM.put(6 + sizeof(sihlib::NetworkCredential), b);
        EEPROM.write(6, 0); EEPROM.write(7, 0);
        sihlib::CredentialStore st;
        CHECK(st.begin());
        sihlib::NetworkCredential c;
        CHECK(st.getNetworkCount() == 1);
        CHECK(st.getNetwork("OldHome", c) && c.successfulConnections == 7);
        uint32_t m; EEPROM.get(0, m);
        CHECK(m == 0x32484953UL);                                // rewritten as v2
        sihlib::CredentialStore st2; CHECK(st2.begin() && st2.getNetworkCount() == 1);
    }
#else
    // ---- ESP32: records written by SIH 1.x are still readable --------------------------------
    {
        Preferences::store().clear();
        Preferences p; p.begin(SIH_NVS_NAMESPACE, false);
        sihlib::NetworkCredential legacy; legacy.set("LegacyNet", "legacypass1"); legacy.successfulConnections = 3;
        p.putBytes("network_0", &legacy, sizeof(legacy));
        p.putUChar("network_count", 1);
        sihlib::CredentialStore st;
        sihlib::NetworkCredential c;
        CHECK(st.begin() && st.getNetwork("LegacyNet", c) && c.successfulConnections == 3);
        CHECK(String(c.password) == "legacypass1");
    }
#endif

    std::cout << g_pass << " checks passed, " << g_fail << " failed\n";
    return g_fail ? 1 : 0;
}

#endif // SIH_ENABLE_WIFI
