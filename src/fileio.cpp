#include "fileio.h"

#include <algorithm>
#include <vector>

namespace fs {

static void setErr(DWORD* out, DWORD value) {
    if (out) *out = value;
}

bool readFileBytes(const std::wstring& path, std::string& out, DWORD* error) {
    out.clear();
    setErr(error, 0);
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        setErr(error, GetLastError());
        return false;
    }
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(h, &size)) {
        const DWORD e = GetLastError();
        CloseHandle(h);
        setErr(error, e);
        return false;
    }
    if (size.QuadPart < 0 || size.QuadPart > 16LL * 1024 * 1024) {
        CloseHandle(h);
        setErr(error, ERROR_FILE_TOO_LARGE);
        return false;
    }
    out.resize(static_cast<size_t>(size.QuadPart));
    size_t got = 0;
    while (got < out.size()) {
        const DWORD want = static_cast<DWORD>(std::min<size_t>(out.size() - got, 1u << 20));
        DWORD read = 0;
        if (!ReadFile(h, out.data() + got, want, &read, nullptr)) {
            const DWORD e = GetLastError();
            CloseHandle(h);
            out.clear();
            setErr(error, e);
            return false;
        }
        if (read == 0) break;
        got += read;
    }
    CloseHandle(h);
    out.resize(got);
    return true;
}

bool writeFileBytesAtomic(const std::wstring& path, const std::string& data, DWORD* error) {
    setErr(error, 0);
    const DWORD pid = GetCurrentProcessId();
    const std::wstring tmp = path + L".tmp" + std::to_wstring(pid);
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        setErr(error, GetLastError());
        return false;
    }
    size_t sent = 0;
    while (sent < data.size()) {
        const DWORD chunk = static_cast<DWORD>(std::min<size_t>(data.size() - sent, 1u << 20));
        DWORD written = 0;
        if (!WriteFile(h, data.data() + sent, chunk, &written, nullptr)) {
            const DWORD e = GetLastError();
            CloseHandle(h);
            DeleteFileW(tmp.c_str());
            setErr(error, e);
            return false;
        }
        sent += written;
        if (written == 0) {
            CloseHandle(h);
            DeleteFileW(tmp.c_str());
            setErr(error, ERROR_WRITE_FAULT);
            return false;
        }
    }
    FlushFileBuffers(h);
    CloseHandle(h);
    if (!MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        const DWORD e = GetLastError();
        DeleteFileW(tmp.c_str());
        setErr(error, e);
        return false;
    }
    return true;
}

} // namespace fs
