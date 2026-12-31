#pragma once

#include <string>
#include <vector>

namespace fs {

struct VirtualPath {
    bool ok = false;
    std::vector<std::wstring> parts;
    std::string error;

    // Canonical SFTP path: "/" or "/dir/file".
    std::string utf8() const;
};

// Normalizes an SFTP path into components relative to the server root.
// Both '/' and '\\' are treated as separators. "." components are ignored and
// ".." never climbs above the root. Invalid Windows path constructs (drive
// letters, alternate data streams, reserved device names, trailing dots or
// spaces) are rejected.
VirtualPath normalizeVirtualPath(const std::string& utf8Path);

// Canonicalizes an existing directory through Win32 and returns its final
// extended-length path (\\?\C:\... or \\?\UNC\server\share\...).
bool canonicalRootPath(const std::string& utf8Root, std::wstring& out, std::string& error);

// Joins normalized components below a canonical root (which may end in '').
std::wstring joinUnderRoot(const std::wstring& root, const std::vector<std::wstring>& parts);
std::wstring joinChild(const std::wstring& base, const std::wstring& child);

bool isReservedDosName(const std::wstring& component);

} // namespace fs
