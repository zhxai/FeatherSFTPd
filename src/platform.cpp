#include "platform.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <winsock2.h>
#include <ws2tcpip.h>
#include <ws2ipdef.h>
#include <windows.h>
#include <bcrypt.h>
#include <iphlpapi.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>

namespace fs {

bool utf8ToWide(const std::string& in, std::wstring& out) {
    out.clear();
    if (in.empty()) return true;
    if (in.size() > static_cast<size_t>(INT_MAX)) return false;
    const int len = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, in.data(),
                                        static_cast<int>(in.size()), nullptr, 0);
    if (len <= 0) return false;
    out.resize(static_cast<size_t>(len));
    const int written = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, in.data(),
                                            static_cast<int>(in.size()), out.data(), len);
    if (written != len) {
        out.clear();
        return false;
    }
    return true;
}

std::wstring utf8ToWide(const std::string& in) {
    std::wstring out;
    utf8ToWide(in, out);
    return out;
}

std::string wideToUtf8(const std::wstring& in) {
    if (in.empty()) return {};
    const int len = WideCharToMultiByte(CP_UTF8, 0, in.data(), static_cast<int>(in.size()),
                                        nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string out(static_cast<size_t>(len), '\0');
    const int written = WideCharToMultiByte(CP_UTF8, 0, in.data(), static_cast<int>(in.size()),
                                            out.data(), len, nullptr, nullptr);
    if (written != len) return {};
    return out;
}

std::wstring executableDir() {
    std::vector<wchar_t> buf(512);
    for (;;) {
        const DWORD n = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
        if (n == 0) return L".";
        if (n < buf.size() - 1) {
            std::wstring path(buf.data(), n);
            const size_t slash = path.find_last_of(L"\\/");
            if (slash == std::wstring::npos) return L".";
            return path.substr(0, slash);
        }
        if (buf.size() >= 32768) return L".";
        buf.resize(buf.size() * 2);
    }
}

std::string executableDirUtf8() {
    return wideToUtf8(executableDir());
}

std::wstring joinPath(const std::wstring& dir, const std::wstring& leaf) {
    if (dir.empty()) return leaf;
    if (leaf.empty()) return dir;
    const wchar_t last = dir.back();
    if (last == L'\\' || last == L'/') return dir + leaf;
    return dir + L"\\" + leaf;
}

static bool isPrivateLanV4(uint32_t hostOrder) {
    const uint32_t a = (hostOrder >> 24) & 0xff;
    const uint32_t b = (hostOrder >> 16) & 0xff;
    if (a == 10) return true;
    if (a == 172 && b >= 16 && b <= 31) return true;
    if (a == 192 && b == 168) return true;
    return false;
}

std::vector<std::string> getLanIPv4Addresses() {
    std::vector<std::string> result;
    ULONG size = 16 * 1024;
    std::vector<unsigned char> buffer(size);
    PIP_ADAPTER_ADDRESSES addrs = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buffer.data());
    ULONG rc = ERROR_BUFFER_OVERFLOW;
    for (int attempt = 0; attempt < 3; ++attempt) {
        rc = GetAdaptersAddresses(AF_INET,
                                  GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
                                      GAA_FLAG_SKIP_DNS_SERVER,
                                  nullptr, addrs, &size);
        if (rc != ERROR_BUFFER_OVERFLOW) break;
        buffer.resize(size);
        addrs = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buffer.data());
    }
    if (rc != NO_ERROR) return result;

    for (PIP_ADAPTER_ADDRESSES a = addrs; a != nullptr; a = a->Next) {
        if (a->OperStatus != IfOperStatusUp) continue;
        if (a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
        if (a->IfType == IF_TYPE_TUNNEL) continue;
        for (PIP_ADAPTER_UNICAST_ADDRESS u = a->FirstUnicastAddress; u != nullptr; u = u->Next) {
            const SOCKADDR* sa = u->Address.lpSockaddr;
            if (!sa || sa->sa_family != AF_INET) continue;
            const auto* sin = reinterpret_cast<const sockaddr_in*>(sa);
            char ip[INET_ADDRSTRLEN] = {0};
            if (!inet_ntop(AF_INET, &sin->sin_addr, ip, sizeof(ip))) continue;
            const uint32_t host = ntohl(sin->sin_addr.s_addr);
            const uint32_t first = (host >> 24) & 0xff;
            const uint32_t second = (host >> 16) & 0xff;
            if (host == 0 || first == 127) continue;
            if (first == 169 && second == 254) continue; // link-local
            const std::string s(ip);
            if (std::find(result.begin(), result.end(), s) == result.end()) {
                result.push_back(s);
            }
        }
    }

    std::stable_sort(result.begin(), result.end(), [](const std::string& lhs, const std::string& rhs) {
        IN_ADDR la{}, ra{};
        inet_pton(AF_INET, lhs.c_str(), &la);
        inet_pton(AF_INET, rhs.c_str(), &ra);
        const bool lp = isPrivateLanV4(ntohl(la.s_addr));
        const bool rp = isPrivateLanV4(ntohl(ra.s_addr));
        return lp && !rp;
    });
    return result;
}

std::string generateRandomPassword(size_t length) {
    static constexpr char kAlphabet[] = "abcdefghijkmnpqrstuvwxyz23456789";
    if (length == 0 || length > 128) return {};

    unsigned char randomBytes[128];
    for (int attempt = 0; attempt < 64; ++attempt) {
        if (BCryptGenRandom(nullptr, randomBytes, static_cast<ULONG>(length),
                            BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) {
            return {};
        }
        std::string out;
        out.reserve(length);
        bool hasLetter = false;
        bool hasDigit = false;
        for (size_t i = 0; i < length; ++i) {
            const unsigned idx = randomBytes[i] & 31u; // 32 is a power of two
            const char c = kAlphabet[idx];
            out.push_back(c);
            if (c >= '0' && c <= '9') hasDigit = true;
            else hasLetter = true;
        }
        if (length < 2 || (hasLetter && hasDigit)) return out;
    }
    return {};
}

} // namespace fs
