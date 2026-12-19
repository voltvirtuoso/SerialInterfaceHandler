/**
 * @file SIH_Shell.cpp - command registry, help, line editor
 * @copyright MIT License
 */
#include "SIH.h"
#include <algorithm>

namespace sihlib {

// ============================================================================
// CommandHandler
// ============================================================================

CommandHandler::CommandHandler(Print* out) : _out(out) {}

String CommandHandler::normalize(const String& s) {
    String k = s;
    k.trim();
    k.toLowerCase();
    return k;
}

bool CommandHandler::registerCommand(const String& command, CommandCallback callback,
                                     const String& description, const String& usage,
                                     const String& category) {
    String key = normalize(command);
    if (key.length() == 0 || !callback) return false;
    Entry e;
    e.callback = callback;
    e.info.description = description;
    e.info.usage = usage;
    e.info.category = category;
    _commands[key] = e;
    return true;
}

bool CommandHandler::unregisterCommand(const String& command) {
    return _commands.erase(normalize(command)) > 0;
}

bool CommandHandler::hasCommand(const String& command) const {
    return _commands.find(normalize(command)) != _commands.end();
}

std::vector<String> CommandHandler::tokenize(const String& line) {
    std::vector<String> out;
    String cur;
    bool inToken = false;
    char quote = 0;
    const size_t n = line.length();
    for (size_t i = 0; i < n; i++) {
        char c = line.charAt(i);
        if (quote) {
            if (c == '\\' && i + 1 < n && (line.charAt(i + 1) == quote || line.charAt(i + 1) == '\\')) {
                cur += line.charAt(++i);
            } else if (c == quote) {
                quote = 0;
            } else {
                cur += c;
            }
        } else if ((c == '"' || c == '\'') && !inToken) {
            quote = c;
            inToken = true;
        } else if (c == ' ' || c == '\t') {
            if (inToken) { out.push_back(cur); cur = ""; inToken = false; }
        } else {
            cur += c;
            inToken = true;
        }
    }
    if (inToken) out.push_back(cur);
    return out;
}

bool CommandHandler::executeCommand(const String& commandLine) {
    std::vector<String> args = tokenize(commandLine);
    if (args.empty()) return false;

    String command = normalize(args[0]);
    args.erase(args.begin());

    std::map<String, Entry>::iterator it = _commands.find(command);
    if (it == _commands.end()) {
        SIH_PRINTF(*_out, "Unknown command: %s\n", command.c_str());
        _out->println(F("Type 'help' for available commands"));
        return false;
    }
    CommandCallback cb = it->second.callback;   // copy: callback may register commands
    cb(args);
    return true;
}

String CommandHandler::getCommandHelp(const String& command) const {
    std::map<String, Entry>::const_iterator it = _commands.find(normalize(command));
    if (it == _commands.end()) return "";
    const CommandInfo& info = it->second.info;
    String help = "Command: " + it->first + "\n";
    help += "Description: " + info.description + "\n";
    help += "Usage: " + info.usage + "\n";
    help += "Category: " + info.category + "\n";
    return help;
}

std::vector<String> CommandHandler::getCategories() const {
    std::vector<String> categories;
    for (std::map<String, Entry>::const_iterator it = _commands.begin(); it != _commands.end(); ++it) {
        const String& c = it->second.info.category;
        if (std::find(categories.begin(), categories.end(), c) == categories.end()) categories.push_back(c);
    }
    std::sort(categories.begin(), categories.end());
    return categories;
}

std::vector<String> CommandHandler::getAvailableCommands(const String& category) const {
    std::vector<String> commands;
    for (std::map<String, Entry>::const_iterator it = _commands.begin(); it != _commands.end(); ++it) {
        if (category.length() == 0 || it->second.info.category.equalsIgnoreCase(category)) {
            commands.push_back(it->first);
        }
    }
    return commands;
}

void CommandHandler::complete(const String& prefix, std::vector<String>& matches) const {
    matches.clear();
    String p = normalize(prefix);
    for (std::map<String, Entry>::const_iterator it = _commands.begin(); it != _commands.end(); ++it) {
        if (it->first.length() >= p.length() && it->first.substring(0, p.length()) == p) matches.push_back(it->first);
    }
}

// ============================================================================
// HelpSystem
// ============================================================================

HelpSystem::HelpSystem(CommandHandler* commandHandler, Print* out)
    : _commandHandler(commandHandler), _out(out) {}

std::vector<String> HelpSystem::getHelpCategories() const { return _commandHandler->getCategories(); }

void HelpSystem::showHelp(const String& command) {
    if (command.length() == 0) {
        _out->println(F("\n=== Serial Interface Help ==="));
        std::vector<String> cats = getHelpCategories();
        for (size_t c = 0; c < cats.size(); c++) {
            SIH_PRINTF(*_out, "\n--- %s ---\n", cats[c].c_str());
            std::vector<String> cmds = _commandHandler->getAvailableCommands(cats[c]);
            for (size_t i = 0; i < cmds.size(); i++) {
                String help = _commandHandler->getCommandHelp(cmds[i]);
                int d = help.indexOf("Description: ");
                String desc = "";
                if (d >= 0) {
                    int e = help.indexOf('\n', d);
                    desc = help.substring(d + 13, e);
                }
                SIH_PRINTF(*_out, "  %-12s %s\n", cmds[i].c_str(), desc.c_str());
            }
        }
        _out->println(F("\n  help <command>   details for one command"));
        _out->println(F("  help <category>  commands in a category"));
        _out->println(F("  Quote arguments that contain spaces: wifi connect \"My WiFi\" secret"));
        return;
    }

    String help = _commandHandler->getCommandHelp(command);
    if (help.length() > 0) {
        _out->println("\n=== Command Help: " + command + " ===");
        _out->println(help);
        return;
    }
    std::vector<String> cats = getHelpCategories();
    for (size_t i = 0; i < cats.size(); i++) {
        if (cats[i].equalsIgnoreCase(command)) { showCategoryHelp(cats[i]); return; }
    }
    _out->println("Command or category not found: " + command);
    _out->println(F("Type 'help' for the list of commands and categories"));
}

void HelpSystem::showQuickHelp() {
    _out->println(F("\n=== Quick Help ==="));
    const char* names[]  = {"?", "help", "menu", "status", "wifi", "creds", "login", "logout"};
    const char* texts[]  = {"this summary", "all commands, grouped by category", "interactive configuration menu",
                            "system status", "WiFi commands (scan, connect, status, auto, disconnect)",
                            "stored credentials (list, remove, clear)", "unlock the shell", "lock the shell"};
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        if (_commandHandler->hasCommand(names[i])) SIH_PRINTF(*_out, "%-8s %s\n", names[i], texts[i]);
    }
}

void HelpSystem::showCategoryHelp(const String& category) {
    _out->println("\n=== Help Category: " + category + " ===");
    std::vector<String> cmds = _commandHandler->getAvailableCommands(category);
    if (cmds.empty()) { _out->println("No commands found in category: " + category); return; }
    for (size_t i = 0; i < cmds.size(); i++) _out->println(_commandHandler->getCommandHelp(cmds[i]));
}

// ============================================================================
// LineReader
// ============================================================================

LineReader::LineReader(Stream* io)
    : _io(io), _prev(0), _esc(0), _lastRx(0)
#if SIH_ENABLE_HISTORY
      , _histPos(-1), _shellMode(false)
#endif
{
    _buf.reserve(SIH_MAX_LINE_LENGTH);
}

// _prev is kept on purpose: a CRLF pair may straddle a reset() and must still collapse to one line end
void LineReader::reset() {
    _buf = "";
    _esc = 0;
#if SIH_ENABLE_HISTORY
    _histPos = -1;
#endif
}

void LineReader::replaceBuffer(const String& text, bool echo) {
    if (echo) {
        for (size_t i = 0; i < _buf.length(); i++) _io->print("\b \b");
        _io->print(text);
    }
    _buf = text;
}

void LineReader::complete(bool echo) {
#if SIH_ENABLE_TAB_COMPLETE
    if (!_completer || !echo || _buf.indexOf(' ') >= 0) return;     // command names only
    std::vector<String> m;
    _completer(_buf, m);
    if (m.empty()) return;
    // longest common prefix of all matches
    String common = m[0];
    for (size_t i = 1; i < m.size(); i++) {
        size_t n = 0;
        while (n < common.length() && n < m[i].length() && common.charAt(n) == m[i].charAt(n)) n++;
        common = common.substring(0, n);
    }
    if (m.size() == 1) common += ' ';
    if (common.length() > _buf.length()) {
        _io->print(common.substring(_buf.length()));
        _buf = common;
    } else if (m.size() > 1) {                                       // no progress: show candidates
        _io->println();
        for (size_t i = 0; i < m.size(); i++) { _io->print("  "); _io->print(m[i]); }
        _io->println();
        _io->print(_prompt);
        _io->print(_buf);
    }
#else
    (void)echo;
#endif
}

bool LineReader::poll(String& line, bool echo, bool mask, bool shell) {
#if SIH_ENABLE_HISTORY
    _shellMode = shell && !mask;
#else
    (void)shell;
#endif
    while (_io->available()) {
        int raw = _io->read();
        if (raw < 0) break;
        char c = (char)raw;
        _lastRx = millis();

        if (_esc == 1) { _esc = (c == '[' || c == 'O') ? 2 : 0; continue; }
        if (_esc == 2) {
            if (c >= '@' && c <= '~') {                              // final byte of the sequence
                _esc = 0;
#if SIH_ENABLE_HISTORY
                if (_shellMode && echo && (c == 'A' || c == 'B') && !_history.empty()) {
                    if (c == 'A') {                                  // up: older
                        if (_histPos < 0) { _stash = _buf; _histPos = (int)_history.size() - 1; }
                        else if (_histPos > 0) _histPos--;
                        replaceBuffer(_history[_histPos], echo);
                    } else if (_histPos >= 0) {                      // down: newer, then back to the typed line
                        if (_histPos < (int)_history.size() - 1) { _histPos++; replaceBuffer(_history[_histPos], echo); }
                        else { _histPos = -1; replaceBuffer(_stash, echo); }
                    }
                }
#endif
            }
            continue;
        }
        if (c == 0x1B) { _esc = 1; continue; }

        if (c == '\n' && _prev == '\r') { _prev = 0; continue; }   // second half of CRLF

        if (c == '\r' || c == '\n') {
            _prev = c;
            line = _buf;
#if SIH_ENABLE_HISTORY
            if (_shellMode && line.length() > 0 && (_history.empty() || _history.back() != line)) {
                if (_history.size() >= SIH_HISTORY_SIZE) _history.erase(_history.begin());
                _history.push_back(line);
            }
            _histPos = -1;
#endif
            _buf = "";
            if (echo) _io->println();
            return true;
        }
        _prev = c;

        if (c == 8 || c == 127) {
            if (_buf.length() > 0) {
                _buf.remove(_buf.length() - 1);
                if (echo) _io->print("\b \b");
            }
        } else if (c == 21) {                                         // Ctrl-U: clear line
            if (echo) for (size_t i = 0; i < _buf.length(); i++) _io->print("\b \b");
            _buf = "";
        } else if (c == '\t') {
            if (shell && !mask) complete(echo);
        } else if ((uint8_t)c >= 32 && c != 127) {                    // printable + UTF-8 bytes
            if (_buf.length() < SIH_MAX_LINE_LENGTH) {
                _buf += c;
                if (echo) _io->print(mask ? '*' : c);
            }
        }
    }
    return false;
}

} // namespace sihlib
