#pragma once

#include <map>
#include <string>
#include <vector>

namespace fs {

struct SavedUser {
    std::string username;
    std::string password;
};

struct AppConfig {
    std::string language = "en";
    // True when the "Saved user" mode is active at startup.
    bool save_credentials = false;
    std::vector<SavedUser> saved_users;
    std::string selected_saved_user;
    bool save_directory = false;
    std::string directory;
    std::vector<std::string> remembered_directories;
};

// Parses simple INI text. Keys in [sections] are returned as
// "section.key" (section and key lowercased); bare keys stay lowercased.
// Values are trimmed and kept otherwise verbatim.
std::map<std::string, std::string> parseIniText(const std::string& text);

std::string renderConfigIni(const AppConfig& cfg);
AppConfig loadConfigFile(const std::wstring& path);
bool saveConfigFile(const std::wstring& path, const AppConfig& cfg, unsigned long* error = nullptr);

} // namespace fs
