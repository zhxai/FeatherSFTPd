#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace fs {

bool utf8ToWide(const std::string& in, std::wstring& out);
std::wstring utf8ToWide(const std::string& in);
std::string wideToUtf8(const std::wstring& in);

std::wstring executableDir();
std::string executableDirUtf8();
std::wstring joinPath(const std::wstring& dir, const std::wstring& leaf);

// Returns active, non-loopback, non-link-local IPv4 addresses, private LAN
// addresses first. Empty when no usable LAN address is found.
std::vector<std::string> getLanIPv4Addresses();

// Generates a short, readable password made of lowercase letters and digits
// from an unambiguous alphabet. Always contains at least one letter and one
// digit when length >= 2. Returns an empty string if the RNG fails.
std::string generateRandomPassword(size_t length = 10);

} // namespace fs
