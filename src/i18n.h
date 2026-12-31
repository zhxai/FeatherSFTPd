#pragma once

#include <map>
#include <string>
#include <vector>

namespace fs {

struct LanguageOption {
    const char* code;
    const char* native_name;
};

const std::vector<LanguageOption>& availableLanguages();
std::string normalizeLanguageCode(const std::string& code);
const std::map<std::string, std::string>& englishStrings();

class Translator {
public:
    explicit Translator(std::string language = "en");

    // Loads data/lang/<code>.ini, filling any missing keys from built-in English.
    // Returns false and falls back to English if a non-English file is missing
    // or unreadable.
    bool load(const std::string& code, const std::wstring& langDir);

    const std::string& language() const { return language_; }
    const char* tr(const char* key) const;

private:
    std::string language_;
    std::map<std::string, std::string> strings_;
};

} // namespace fs
