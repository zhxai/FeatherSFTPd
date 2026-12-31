#include "config.h"

#include "fileio.h"
#include "util.h"

#include <sstream>
#include <vector>

namespace fs {

constexpr size_t kMaxSavedUsers = 50;

static std::string stripLineEndings(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        if (c == '\r' || c == '\n') continue;
        out.push_back(c);
    }
    return out;
}

static bool hasControlChar(const std::string& s) {
    for (unsigned char c : s) {
        if (c < 0x20 || c == 0x7f) return true;
    }
    return false;
}

static bool isValidSavedUsername(const std::string& s) {
    if (s.empty() || hasControlChar(s)) return false;
    for (unsigned char c : s) {
        if (c <= 0x20) return false;
    }
    return true;
}

static bool isValidSavedPassword(const std::string& s) {
    return !s.empty() && !hasControlChar(s);
}

static const SavedUser* findSavedUser(const AppConfig& cfg, const std::string& username) {
    const std::string wanted = toLowerAscii(trimCopy(username));
    if (wanted.empty()) return nullptr;
    for (const auto& user : cfg.saved_users) {
        if (toLowerAscii(trimCopy(user.username)) == wanted) return &user;
    }
    return nullptr;
}

static const SavedUser* selectedSavedUser(const AppConfig& cfg) {
    const SavedUser* found = findSavedUser(cfg, cfg.selected_saved_user);
    if (found) return found;
    if (!cfg.saved_users.empty()) return &cfg.saved_users.front();
    return nullptr;
}

std::map<std::string, std::string> parseIniText(const std::string& text) {
    std::map<std::string, std::string> result;
    std::string section;
    size_t pos = 0;
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF) {
        pos = 3;
    }
    while (pos <= text.size()) {
        size_t end = text.find('\n', pos);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(pos, end - pos);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        pos = end + 1;
        const std::string t = trimCopy(line);
        if (t.empty() || t[0] == ';' || t[0] == '#') {
            if (end == text.size()) break;
            continue;
        }
        if (t.front() == '[') {
            const size_t close = t.find(']');
            if (close != std::string::npos && close > 1) {
                section = toLowerAscii(trimCopy(t.substr(1, close - 1)));
            }
            if (end == text.size()) break;
            continue;
        }
        const size_t eq = t.find('=');
        if (eq != std::string::npos) {
            const std::string key = toLowerAscii(trimCopy(t.substr(0, eq)));
            if (!key.empty()) {
                std::string value = trimCopy(t.substr(eq + 1));
                const std::string full = section.empty() ? key : section + "." + key;
                result[full] = value;
            }
        }
        if (end == text.size()) break;
    }
    return result;
}

static bool parseBool(const std::map<std::string, std::string>& kv, const std::string& key) {
    auto it = kv.find(key);
    if (it == kv.end()) return false;
    const std::string v = toLowerAscii(trimCopy(it->second));
    return v == "1" || v == "true" || v == "yes" || v == "on";
}

static std::string getOr(const std::map<std::string, std::string>& kv, const std::string& key,
                         const std::string& def = {}) {
    auto it = kv.find(key);
    if (it == kv.end()) return def;
    return it->second;
}

std::string renderConfigIni(const AppConfig& cfg) {
    std::ostringstream out;
    out << "; FeatherSFTPd configuration\r\n"
        << "; language: en, es, pt, it, fr, ru, de, sv, zh\r\n"
        << "[general]\r\n"
        << "language=" << stripLineEndings(cfg.language.empty() ? "en" : cfg.language) << "\r\n"
        << "save_credentials=" << (cfg.save_credentials ? "true" : "false") << "\r\n"
        << "save_directory=" << (cfg.save_directory ? "true" : "false") << "\r\n"
        << "\r\n"
        << "[credentials]\r\n"
        << "; WARNING: saved usernames and passwords are stored in plain text.\r\n";

    const SavedUser* selected = selectedSavedUser(cfg);
    out << "selected_user=" << (selected ? stripLineEndings(selected->username) : std::string()) << "\r\n";
    out << "username="
        << ((cfg.save_credentials && selected) ? stripLineEndings(selected->username) : std::string()) << "\r\n";
    out << "password="
        << ((cfg.save_credentials && selected) ? stripLineEndings(selected->password) : std::string()) << "\r\n";

    size_t written = 0;
    std::vector<std::string> seen;
    for (const auto& user : cfg.saved_users) {
        if (written >= kMaxSavedUsers) break;
        const std::string uname = trimCopy(stripLineEndings(user.username));
        const std::string pass = stripLineEndings(user.password);
        if (!isValidSavedUsername(uname) || !isValidSavedPassword(pass)) continue;
        const std::string key = toLowerAscii(uname);
        bool duplicate = false;
        for (const auto& existing : seen) {
            if (existing == key) {
                duplicate = true;
                break;
            }
        }
        if (duplicate) continue;
        seen.push_back(key);
        ++written;
        out << "saved_username_" << written << "=" << uname << "\r\n";
        out << "saved_password_" << written << "=" << pass << "\r\n";
    }

    out << "\r\n"
        << "[server]\r\n"
        << "directory=" << (cfg.save_directory ? stripLineEndings(cfg.directory) : std::string()) << "\r\n"
        << "remembered_directories=";
    bool first = true;
    int dirsWritten = 0;
    for (const auto& dir : cfg.remembered_directories) {
        const std::string clean = stripLineEndings(dir);
        if (clean.find('|') != std::string::npos) continue;
        if (clean.empty()) continue;
        if (!first) out << '|';
        out << clean;
        first = false;
        if (++dirsWritten >= 12) break;
    }
    out << "\r\n";
    return out.str();
}

AppConfig loadConfigFile(const std::wstring& path) {
    AppConfig cfg;
    std::string text;
    if (!readFileBytes(path, text)) return cfg;
    const auto kv = parseIniText(text);
    const std::string lang = trimCopy(getOr(kv, "general.language", "en"));
    cfg.language = lang.empty() ? "en" : lang;
    cfg.save_credentials = parseBool(kv, "general.save_credentials");
    cfg.save_directory = parseBool(kv, "general.save_directory");
    if (cfg.save_directory) {
        cfg.directory = getOr(kv, "server.directory");
    }

    for (size_t i = 1; i <= kMaxSavedUsers; ++i) {
        const std::string suffix = std::to_string(i);
        const auto uIt = kv.find("credentials.saved_username_" + suffix);
        const auto pIt = kv.find("credentials.saved_password_" + suffix);
        if (uIt == kv.end() || pIt == kv.end()) continue;
        const std::string uname = trimCopy(uIt->second);
        const std::string pass = pIt->second;
        if (!isValidSavedUsername(uname) || !isValidSavedPassword(pass)) continue;
        const std::string key = toLowerAscii(uname);
        bool duplicate = false;
        for (const auto& existing : cfg.saved_users) {
            if (toLowerAscii(trimCopy(existing.username)) == key) {
                duplicate = true;
                break;
            }
        }
        if (duplicate) continue;
        cfg.saved_users.push_back(SavedUser{uname, pass});
    }

    // Backward compatibility with INI files that stored a single credential pair.
    if (cfg.saved_users.empty() && cfg.save_credentials) {
        const std::string legacyUser = trimCopy(getOr(kv, "credentials.username"));
        const std::string legacyPass = trimCopy(getOr(kv, "credentials.password"));
        if (isValidSavedUsername(legacyUser) && isValidSavedPassword(legacyPass)) {
            cfg.saved_users.push_back(SavedUser{legacyUser, legacyPass});
        }
    }

    cfg.selected_saved_user = trimCopy(getOr(kv, "credentials.selected_user"));
    if (cfg.saved_users.empty()) {
        cfg.selected_saved_user.clear();
        cfg.save_credentials = false;
    } else if (!findSavedUser(cfg, cfg.selected_saved_user)) {
        cfg.selected_saved_user = cfg.saved_users.front().username;
    } else {
        cfg.selected_saved_user = findSavedUser(cfg, cfg.selected_saved_user)->username;
    }

    const std::string remembered = getOr(kv, "server.remembered_directories");
    {
        size_t start = 0;
        while (start <= remembered.size() && cfg.remembered_directories.size() < 12) {
            size_t end = remembered.find('|', start);
            if (end == std::string::npos) end = remembered.size();
            std::string entry = trimCopy(remembered.substr(start, end - start));
            if (!entry.empty() && entry.size() <= 1024) {
                cfg.remembered_directories.push_back(entry);
            }
            if (end == remembered.size()) break;
            start = end + 1;
        }
    }
    return cfg;
}

bool saveConfigFile(const std::wstring& path, const AppConfig& cfg, unsigned long* error) {
    const std::string text = renderConfigIni(cfg);
    return writeFileBytesAtomic(path, text, error);
}

} // namespace fs
