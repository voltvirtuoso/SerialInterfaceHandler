// Host-side tests for the parts of SIH that exist in every build configuration:
// shell, tab completion, history, PIN lock, FreeRTOS task mode, flag behaviour.
#include "SIH.h"
#include "mock_serial.h"
#include <iostream>
#include <memory>
#include <thread>
#include <chrono>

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
static void addDemoCommands(SIH& s, MockSerial& io) {
    s.registerCommand("say", [&io](const std::vector<String>& a) {
        io.print("SAID:"); for (size_t i = 0; i < a.size(); i++) io.print(a[i]); io.println();
    }, "Say", "say <x>", "demo");
}

int main() {
    // ---- feature string reflects the build flags ------------------------------------------
    {
        std::string f = SIH::features().c_str();
        std::cout << "features: " << f << "\n";
#if SIH_ENABLE_WIFI
        CHECK_HAS(f, "wifi");
#else
        CHECK_NOT(f, "wifi");
#endif
#if SIH_ENABLE_MENU
        CHECK_HAS(f, "menu");
#else
        CHECK_NOT(f, "menu");
#endif
#if SIH_ENABLE_AUTH
        CHECK_HAS(f, "auth");
#else
        CHECK_NOT(f, "auth");
#endif
    }

    // ---- baseline shell: works in every configuration ---------------------------------------
    {
        MockSerial io;
        SIH s(&io);
        addDemoCommands(s, io);
        CHECK(s.begin(115200));
        CHECK(io.baud == 115200);
        std::string boot = io.take();
        CHECK_HAS(boot, "Serial Interface Handler v2.1.0");
        CHECK_HAS(cmd(s, io, "say \"a b\" c"), "SAID:a bc");
        CHECK_HAS(cmd(s, io, "SAY x"), "SAID:x");
        CHECK_HAS(cmd(s, io, "nope"), "Unknown command: nope");
        std::string h = cmd(s, io, "help");
        CHECK_HAS(h, "--- demo ---");
        CHECK_HAS(cmd(s, io, "?"), "Quick Help");

        // compiled-out features must not leave commands behind
        std::string all = h;
#if !SIH_ENABLE_WIFI
        CHECK_NOT(all, "--- wifi ---");
        CHECK_HAS(cmd(s, io, "wifi scan"), "Unknown command: wifi");
        CHECK_HAS(cmd(s, io, "creds list"), "Unknown command: creds");
#endif
#if !SIH_ENABLE_MENU
        CHECK_HAS(cmd(s, io, "menu"), "Unknown command: menu");
#endif
#if !SIH_ENABLE_SYSTEM_COMMANDS
        CHECK_HAS(cmd(s, io, "status"), "Unknown command: status");
#else
        CHECK_HAS(cmd(s, io, "status"), "SIH version");
        CHECK_HAS(cmd(s, io, "status"), SIH::features().c_str());
#endif
#if !SIH_ENABLE_AUTH
        CHECK_HAS(cmd(s, io, "login 1"), "Unknown command: login");
#endif
        CHECK(!s.unregisterCommand("does-not-exist"));
        CHECK(s.unregisterCommand("say"));
        CHECK_HAS(cmd(s, io, "say x"), "Unknown command: say");
    }

#if SIH_ENABLE_TAB_COMPLETE
    // ---- tab completion ----------------------------------------------------------------------
    {
        MockSerial io;
        SIH s(&io);
        s.registerCommand("alpha",    [&io](const std::vector<String>&) { io.println("ALPHA"); }, "a", "alpha", "demo");
        s.registerCommand("alphabet", [&io](const std::vector<String>&) { io.println("ALPHABET"); }, "a", "alphabet", "demo");
        s.registerCommand("beta",     [&io](const std::vector<String>&) { io.println("BETA"); }, "b", "beta", "demo");
        s.begin(0);
        io.take();
        io.feed("be\t\r\n");                           // unique match completes (and adds a space)
        run(s, 200);
        std::string o = io.take();
        CHECK_HAS(o, "beta ");
        CHECK_HAS(o, "BETA");
        io.feed("al\t");                               // common prefix "alpha"
        run(s, 100);
        o = io.take();
        CHECK_HAS(o, "pha");
        io.feed("\t");                                 // no further progress: candidates are listed
        run(s, 100);
        o = io.take();
        CHECK_HAS(o, "alphabet");
        io.feed("\r\n");
        run(s, 100);
        CHECK_HAS(io.take(), "ALPHA");
        io.feed("zz\t");                               // no match: nothing happens
        run(s, 100);
        CHECK(io.take() == "zz");
        io.feed("\r\n"); run(s, 100); io.take();
        io.feed("say x\t\r\n"); run(s, 100);           // only the command word is completed
        CHECK_NOT(io.take(), "say x ");
    }
#endif

#if SIH_ENABLE_HISTORY
    // ---- history -----------------------------------------------------------------------------------
    {
        MockSerial io;
        SIH s(&io);
        addDemoCommands(s, io);
        s.begin(0);
        io.take();
        io.feed("say one\r\nsay two\r\n"); run(s, 200); io.take();
        CHECK_HAS(cmd(s, io, "\x1b[A"), "SAID:two");                       // up -> newest
        CHECK_HAS(cmd(s, io, "\x1b[A\x1b[A"), "SAID:one");                 // up, up -> older
        CHECK_HAS(cmd(s, io, "\x1b[A\x1b[A\x1b[A\x1b[B"), "SAID:two");   // history is [one,two,one]: 3x up = oldest, down = next
        CHECK_HAS(cmd(s, io, "xyz\x1b[A\x1b[B"), "Unknown command: xyz");  // down restores the typed line
        for (int i = 0; i < 10; i++) cmd(s, io, std::string("say c") + std::to_string(i));
        std::string ups; for (int i = 0; i < 12; i++) ups += "\x1b[A";
        CHECK_HAS(cmd(s, io, ups), "SAID:c2");                             // history keeps the last SIH_HISTORY_SIZE (8)
        io.feed("say secret"); run(s, 100); io.take();                     // partial typing is not committed
        io.feed("\x15\r\n"); run(s, 100); io.take();                       // Ctrl-U clears, empty line ignored
    }
#endif

#if SIH_ENABLE_AUTH
    // ---- PIN lock ----------------------------------------------------------------------------------------
    {
        MockSerial io;
        SIH s(&io);
        addDemoCommands(s, io);
        s.setAccessPin("1234");
        s.begin(0);
        CHECK(s.isLocked());
        CHECK_HAS(io.take(), "Locked. Use: login <pin>");
        std::string o = cmd(s, io, "say hi");
        CHECK_HAS(o, "Locked. Use: login <pin>");
        CHECK_NOT(o, "SAID");
        CHECK_HAS(cmd(s, io, "help"), "Serial Interface Help");            // help stays available
        CHECK_HAS(cmd(s, io, "login 0000"), "Wrong PIN.");
        CHECK_HAS(cmd(s, io, "login 1111"), "Wrong PIN.");
        CHECK_HAS(cmd(s, io, "login 2222"), "Login disabled for 30 s");
        CHECK_HAS(cmd(s, io, "login 1234"), "Too many attempts");          // correct PIN refused while locked out
        CHECK(s.isLocked());
        delay(31000);
        CHECK_HAS(cmd(s, io, "login 1234"), "Unlocked.");
        CHECK(!s.isLocked());
        CHECK_HAS(cmd(s, io, "say hi"), "SAID:hi");
        CHECK_HAS(cmd(s, io, "login 1234"), "Already unlocked");
        CHECK_HAS(cmd(s, io, "logout"), "Locked.");
        CHECK_HAS(cmd(s, io, "say hi"), "Locked. Use");

        o = cmd(s, io, "login");                                           // interactive, masked
        CHECK_HAS(o, "PIN: ");
        io.feed("1234\r\n"); run(s, 300);
        o = io.take();
        CHECK_HAS(o, "****");
        CHECK_NOT(o, "1234");
        CHECK_HAS(o, "Unlocked.");

        s.setAutoLock(5000);                                               // idle re-lock
        CHECK_HAS(cmd(s, io, "say hi"), "SAID:hi");
        run(s, 6000);
        CHECK_HAS(io.take(), "Session locked (idle)");
        CHECK(s.isLocked());
        CHECK_HAS(cmd(s, io, "say hi"), "Locked. Use");

        s.setAccessPin("");                                                // disabling the PIN unlocks
        CHECK(!s.isLocked());
        CHECK_HAS(cmd(s, io, "say hi"), "SAID:hi");
        CHECK_HAS(cmd(s, io, "login"), "No PIN is set");
    }
#endif

#if SIH_ENABLE_RTOS
    // ---- FreeRTOS task mode ------------------------------------------------------------------------------
    {
        MockSerial io;
        SIH s(&io);
        addDemoCommands(s, io);
        s.begin(0);
        io.take();
        CHECK(!s.isTaskRunning());
        CHECK(s.startTask());
        CHECK(s.isTaskRunning());

        std::string acc;
        auto waitFor = [&](const std::string& needle) {
            for (int i = 0; i < 400; i++) {
                acc += io.take();
                if (acc.find(needle) != std::string::npos) return true;
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
            return false;
        };
        io.feed("say threaded\r\n");
        CHECK(waitFor("SAID:threaded"));

        for (int i = 0; i < 100; i++) {                                    // thread-safe registration while the task runs
            std::string name = "c" + std::to_string(i);
            s.registerCommand(name.c_str(), [&io, name](const std::vector<String>&) { io.print("RAN:"); io.println(name.c_str()); },
                              "d", "u", "bulk");
        }
        io.feed("c77\r\n");
        CHECK(waitFor("RAN:c77"));

        s.stopTask();
        CHECK(!s.isTaskRunning());
        io.take();
        io.feed("say after\r\n");                                          // nobody is listening any more
        std::this_thread::sleep_for(std::chrono::milliseconds(60));
        CHECK_NOT(io.take(), "SAID:after");
        CHECK(s.startTask());                                              // restartable
        CHECK(waitFor("SAID:after"));
    }
#endif

    std::cout << g_pass << " checks passed, " << g_fail << " failed\n";
    return g_fail ? 1 : 0;
}
