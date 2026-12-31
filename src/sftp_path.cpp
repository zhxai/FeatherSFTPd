#include "sftp_path.h"

#include "platform.h"
#include "util.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cwctype>

namespace fs {

static bool isForbiddenComponentChar(wchar_t c) {
    return c == L'<' || c == L'>' || c == L':' || c == L'"' || c == L'|' ||
           c == L'?' || c == L'*';
}

bool isReservedDosName(const std::wstring& component) {
    std::wstring base = component;
    const size_t dot = base.find(L'.');
    if (dot != std::wstring::npos) base.resize(dot);
    while (!base.empty() && base.back() == L' ') base.pop_back();
    base = toLowerAscii(base);
    if (base.empty()) return false;
    if (base == L"con" || base == L"prn" || base == L"aux" || base == L"nul" ||
        base == L"conin$" || base == L"conout$") {
        return true;
    }
    if (base.size() == 4 &&
        ((base[0] == L'c' && base[1] == L'o' && base[2] == L'm') ||
         (base[0] == L'l' && base[1] == L'p' && base[2] == L't')) &&
        base[3] >= L'1' && base[3] <= L'9') {
        return true;
    }
    return false;
}

std::string VirtualPath::utf8() const {
    std::string out = "/";
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i) out.push_back('/');
        out += wideToUtf8(parts[i]);
    }
    return out;
}

VirtualPath normalizeVirtualPath(const std::string& utf8Path) {
    VirtualPath result;
    std::wstring wide;
    if (!utf8ToWide(utf8Path, wide)) {
        result.error = "Path is not valid UTF-8.";
        return result;
    }
    for (wchar_t c : wide) {
        if (c < 0x20 || c == 0x7f) {
            result.error = "Path contains control characters.";
            return result;
        }
    }

    std::wstring current;
    auto flush = [&]() -> bool {
        if (current.empty() || current == L".") {
            current.clear();
            return true;
        }
        if (current == L"..") {
            if (!result.parts.empty()) result.parts.pop_back();
            current.clear();
            return true;
        }
        if (current.size() > 255) {
            result.error = "Path component is too long.";
            return false;
        }
        for (wchar_t c : current) {
            if (isForbiddenComponentChar(c)) {
                result.error = "Path contains characters that are not allowed.";
                return false;
            }
        }
        if (current.back() == L'.' || current.back() == L' ') {
            result.error = "Path component ends with a dot or space.";
            return false;
        }
        if (isReservedDosName(current)) {
            result.error = "Path contains a reserved Windows device name.";
            return false;
        }
        result.parts.push_back(current);
        current.clear();
        return true;
    };

    for (wchar_t c : wide) {
        if (c == L'/' || c == L'\\') {
            if (!flush()) return result;
        } else {
            current.push_back(c);
        }
    }
    if (!flush()) return result;
    result.ok = true;
    return result;
}

std::wstring joinUnderRoot(const std::wstring& root, const std::vector<std::wstring>& parts) {
    std::wstring out = root;
    for (const auto& part : parts) {
        if (!out.empty() && out.back() != L'\\' && out.back() != L'/') out.push_back(L'\\');
        out += part;
    }
    return out;
}

std::wstring joinChild(const std::wstring& base, const std::wstring& child) {
    if (base.empty()) return child;
    if (base.back() == L'\\' || base.back() == L'/') return base + child;
    return base + L"\\" + child;
}

static std::string winErrorText(DWORD err) {
    return "Windows error " + std::to_string(err);
}

bool canonicalRootPath(const std::string& utf8Root, std::wstring& out, std::string& error) {
    out.clear();
    error.clear();
    if (trimCopy(utf8Root).empty()) {
        error = "Root directory is empty.";
        return false;
    }
    std::wstring rootWide;
    if (!utf8ToWide(utf8Root, rootWide)) {
        error = "Root directory path is not valid UTF-8.";
        return false;
    }
    HANDLE h = CreateFileW(rootWide.c_str(), 0,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        error = "Cannot open root directory (" + winErrorText(GetLastError()) + ").";
        return false;
    }
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(h, &info)) {
        const DWORD e = GetLastError();
        CloseHandle(h);
        error = "Cannot inspect root directory (" + winErrorText(e) + ").";
        return false;
    }
    if ((info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
        CloseHandle(h);
        error = "Root path is not a directory.";
        return false;
    }
    std::vector<wchar_t> buf(512);
    DWORD n = 0;
    for (;;) {
        n = GetFinalPathNameByHandleW(h, buf.data(), static_cast<DWORD>(buf.size()),
                                      FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
        if (n == 0) {
            const DWORD e = GetLastError();
            CloseHandle(h);
            error = "Cannot resolve root directory (" + winErrorText(e) + ").";
            return false;
        }
        if (n < buf.size()) break;
        if (buf.size() > 32768) {
            CloseHandle(h);
            error = "Root directory path is too long.";
            return false;
        }
        buf.resize(static_cast<size_t>(n) + 1);
    }
    CloseHandle(h);
    std::wstring finalPath(buf.data(), n);
    // Keep a trailing backslash only for a drive root such as \\?\C:\.
    while (finalPath.size() > 4 && finalPath.back() == L'\\') {
        if (finalPath.size() >= 2 && finalPath[finalPath.size() - 2] == L':') break;
        finalPath.pop_back();
    }
    out = std::move(finalPath);
    return true;
}

} // namespace fs
