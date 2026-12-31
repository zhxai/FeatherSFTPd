#pragma once

#include <string>
#include <windows.h>

namespace fs {

// Reads a whole file as raw bytes (UTF-8 text files keep their bytes as-is).
bool readFileBytes(const std::wstring& path, std::string& out, DWORD* error = nullptr);

// Writes a file atomically by writing to a sibling temp file and replacing it.
bool writeFileBytesAtomic(const std::wstring& path, const std::string& data, DWORD* error = nullptr);

} // namespace fs
