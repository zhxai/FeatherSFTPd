#include "i18n.h"

#include "config.h"
#include "fileio.h"
#include "platform.h"
#include "util.h"

namespace fs {

static const std::map<std::string, std::string>& englishTable() {
    static const std::map<std::string, std::string> table = {
        {"app_title", "FeatherSFTPd"},
        {"subtitle", "Temporary SFTP server for your local network"},
        {"about_button", "About"},
        {"language", "Language:"},
        {"lan_ip", "LAN IP:"},
        {"port", "Port:"},
        {"refresh", "Refresh"},
        {"no_lan_ip", "No LAN IPv4 address found"},
        {"mode_temp", "Temporary user"},
        {"mode_saved", "Saved user"},
        {"note_temp", "Temporary credentials are not saved. Username defaults to sftp_user and a new password is generated at each launch."},
        {"warn_saved", "Warning: saved users are stored in feathersftpd.ini as plain text."},
        {"username", "Username:"},
        {"password", "Password:"},
        {"regenerate", "Regenerate"},
        {"saved_user", "Saved user:"},
        {"save_user", "Save user"},
        {"user_saved_hint", "Saved user. Click Start Server to use it."},
        {"root_directory", "Root directory:"},
        {"browse", "Browse..."},
        {"remember_dir", "Remember root directory in INI"},
        {"saved_dirs", "Remembered..."},
        {"manage_button", "Manage..."},
        {"manage_title", "Manage saved data"},
        {"manage_creds", "Saved users"},
        {"manage_no_creds", "No saved users."},
        {"manage_dirs", "Remembered root directories"},
        {"manage_no_dirs", "No remembered root directories."},
        {"delete", "Delete"},
        {"close_button", "Close"},
        {"start_server", "Start Server"},
        {"stop_server", "Stop Server"},
        {"status_stopped", "Stopped"},
        {"status_running", "Running"},
        {"log_title", "Server log"},
        {"clear", "Clear"},
        {"about_title", "About FeatherSFTPd"},
        {"about_tagline", "A minimalist temporary SFTP server built with FLTK and libssh."},
        {"about_license", "License: GPL v3"},
        {"about_fltk", "FeatherSFTPd is based in part on the work of the FLTK project (https://www.fltk.org)."},
        {"about_libssh", "SSH and SFTP transport by libssh (https://www.libssh.org), LGPL v2.1."},
        {"about_thirdparty", "Third-party notices and license texts are included with the distribution."},
        {"about_developed", "Developed with DeepSeek-V4.1-Flash-1214"},
        {"err_choose_dir", "Please choose a root directory."},
        {"err_dir_invalid", "The root directory does not exist or is not a folder."},
        {"err_username", "Please enter a username."},
        {"err_password", "Please enter a password."},
        {"err_username_chars", "Username cannot contain spaces or control characters."},
        {"err_password_chars", "Password cannot contain control characters."},
        {"err_start_failed", "Could not start the server. See the log for details."},
        {"err_save_config", "Could not save feathersftpd.ini."},
        {"err_saved_limit", "Too many saved users. Delete one first."},
        {"dir_dialog_title", "Choose the SFTP root directory"},
        {"ready_hint", "Configure the server and click Start Server."},
        {"running_hint", "Server is running. Share the LAN IP, port, username and password with the other device."},
    };
    return table;
}

const std::map<std::string, std::string>& englishStrings() {
    return englishTable();
}

const std::vector<LanguageOption>& availableLanguages() {
    static const std::vector<LanguageOption> langs = {
        {"en", "English"},
        {"es", "Español"},
        {"pt", "Português"},
        {"it", "Italiano"},
        {"fr", "Français"},
        {"ru", "Русский"},
        {"de", "Deutsch"},
        {"sv", "Svenska"},
        {"zh", "中文"},
    };
    return langs;
}

std::string normalizeLanguageCode(const std::string& code) {
    const std::string c = toLowerAscii(trimCopy(code));
    for (const auto& l : availableLanguages()) {
        if (c == l.code) return l.code;
    }
    return "en";
}

Translator::Translator(std::string language) : language_("en"), strings_(englishTable()) {
    (void)language;
}

bool Translator::load(const std::string& code, const std::wstring& langDir) {
    const std::string requested = toLowerAscii(trimCopy(code));
    bool known = false;
    for (const auto& l : availableLanguages()) {
        if (requested == l.code) {
            known = true;
            break;
        }
    }
    const std::string wanted = known ? requested : "en";
    std::map<std::string, std::string> strings = englishTable();

    const std::wstring path = joinPath(langDir, utf8ToWide(wanted + ".ini"));
    std::string text;
    if (!readFileBytes(path, text)) {
        if (wanted != "en" || !known) {
            language_ = "en";
            strings_ = std::move(strings);
            return false;
        }
        language_ = "en";
        strings_ = std::move(strings);
        return true;
    }

    const auto kv = parseIniText(text);
    for (const auto& [key, value] : kv) {
        if (englishTable().count(key) != 0 && !value.empty()) {
            strings[key] = value;
        }
    }
    language_ = wanted;
    strings_ = std::move(strings);
    return known;
}

const char* Translator::tr(const char* key) const {
    auto it = strings_.find(key);
    if (it == strings_.end()) return key;
    return it->second.c_str();
}

} // namespace fs
