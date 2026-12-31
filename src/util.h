#pragma once

#include <string>
#include <string_view>

namespace fs {

std::string trimCopy(std::string_view s);
std::string toLowerAscii(std::string s);
std::wstring toLowerAscii(std::wstring s);
std::string formatTimestampNow();
std::string sanitizeForLog(const std::string& s, size_t maxLen = 128);
bool constantTimeEquals(const std::string& a, const std::string& b);

} // namespace fs
