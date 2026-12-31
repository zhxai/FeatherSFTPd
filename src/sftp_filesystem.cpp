#include "sftp_filesystem.h"

#include "platform.h"
#include "util.h"

#include <algorithm>
#include <climits>

namespace fs {

namespace {

constexpr uint32_t kModeDirBase = 0040000u;
constexpr uint32_t kModeFileBase = 0100000u;

uint64_t fileTimeToUnix(const FILETIME& ft) {
    ULARGE_INTEGER u{};
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    constexpr uint64_t kEpoch = 116444736000000000ULL;
    if (u.QuadPart <= kEpoch) return 0;
    uint64_t secs = (u.QuadPart - kEpoch) / 10000000ULL;
    if (secs > 0xffffffffULL) secs = 0xffffffffULL;
    return secs;
}

FILETIME unixToFileTime(uint32_t secs) {
    const uint64_t v = static_cast<uint64_t>(secs) * 10000000ULL + 116444736000000000ULL;
    FILETIME ft{};
    ft.dwLowDateTime = static_cast<DWORD>(v & 0xffffffffULL);
    ft.dwHighDateTime = static_cast<DWORD>(v >> 32);
    return ft;
}

StatInfo statFromParts(DWORD attrs, uint64_t size, uint32_t atime, uint32_t mtime) {
    StatInfo s;
    s.exists = true;
    s.is_dir = (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
    s.is_reparse = (attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
    s.size = size;
    s.atime = atime;
    s.mtime = mtime;
    const bool ro = (attrs & FILE_ATTRIBUTE_READONLY) != 0;
    if (s.is_dir) s.mode = kModeDirBase | (ro ? 0555u : 0755u);
    else s.mode = kModeFileBase | (ro ? 0444u : 0644u);
    return s;
}

StatInfo statFromFileInfo(const BY_HANDLE_FILE_INFORMATION& info) {
    const uint64_t size = (static_cast<uint64_t>(info.nFileSizeHigh) << 32) | info.nFileSizeLow;
    return statFromParts(info.dwFileAttributes, size,
                         static_cast<uint32_t>(fileTimeToUnix(info.ftLastAccessTime)),
                         static_cast<uint32_t>(fileTimeToUnix(info.ftLastWriteTime)));
}

StatInfo statFromFindData(const WIN32_FIND_DATAW& fd) {
    const uint64_t size = (static_cast<uint64_t>(fd.nFileSizeHigh) << 32) | fd.nFileSizeLow;
    return statFromParts(fd.dwFileAttributes, size,
                         static_cast<uint32_t>(fileTimeToUnix(fd.ftLastAccessTime)),
                         static_cast<uint32_t>(fileTimeToUnix(fd.ftLastWriteTime)));
}

} // namespace

bool SandboxFs::init(const std::string& utf8Root, std::string& error) {
    std::wstring canonical;
    if (!canonicalRootPath(utf8Root, canonical, error)) return false;
    root_ = std::move(canonical);
    root_utf8_ = wideToUtf8(root_);
    return true;
}

DWORD SandboxFs::checkExistingReparse(const std::vector<std::wstring>& parts) const {
    std::wstring current = root_;
    for (const auto& part : parts) {
        current = joinChild(current, part);
        const DWORD attrs = GetFileAttributesW(current.c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES) {
            const DWORD e = GetLastError();
            if (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) return 0;
            return e;
        }
        if (attrs & FILE_ATTRIBUTE_REPARSE_POINT) return ERROR_ACCESS_DENIED;
    }
    return 0;
}

DWORD SandboxFs::statPath(const VirtualPath& vp, StatInfo& out) const {
    if (!vp.ok) return ERROR_INVALID_NAME;
    const DWORD pre = checkExistingReparse(vp.parts);
    if (pre != 0) return pre;
    const std::wstring full = joinUnderRoot(root_, vp.parts);
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(full.c_str(), GetFileExInfoStandard, &data)) {
        return GetLastError();
    }
    if (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) return ERROR_ACCESS_DENIED;
    const uint64_t size = (static_cast<uint64_t>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
    out = statFromParts(data.dwFileAttributes, size,
                        static_cast<uint32_t>(fileTimeToUnix(data.ftLastAccessTime)),
                        static_cast<uint32_t>(fileTimeToUnix(data.ftLastWriteTime)));
    return 0;
}

DWORD SandboxFs::statHandle(const FileHandle& fh, StatInfo& out) const {
    if (fh.is_dir) {
        out = fh.dir_stat;
        return 0;
    }
    if (fh.handle == INVALID_HANDLE_VALUE) return ERROR_INVALID_HANDLE;
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(fh.handle, &info)) return GetLastError();
    out = statFromFileInfo(info);
    return 0;
}

DWORD SandboxFs::openFile(const VirtualPath& vp, uint32_t pflags, FileHandle& out) const {
    if (!vp.ok) return ERROR_INVALID_NAME;
    if (vp.parts.empty()) return ERROR_ACCESS_DENIED;
    const DWORD pre = checkExistingReparse(vp.parts);
    if (pre != 0) return pre;

    const bool read = (pflags & 0x01u) != 0; // SSH_FXF_READ
    const bool write = (pflags & 0x02u) != 0; // SSH_FXF_WRITE
    const bool append = (pflags & 0x04u) != 0; // SSH_FXF_APPEND
    const bool creat = (pflags & 0x08u) != 0; // SSH_FXF_CREAT
    const bool trunc = (pflags & 0x10u) != 0; // SSH_FXF_TRUNC
    const bool excl = (pflags & 0x20u) != 0; // SSH_FXF_EXCL
    if (!read && !write) return ERROR_INVALID_PARAMETER;
    if (!write && (append || creat || trunc)) return ERROR_ACCESS_DENIED;

    DWORD access = 0;
    if (read) access |= GENERIC_READ;
    if (write) access |= GENERIC_WRITE;

    DWORD disposition = OPEN_EXISTING;
    if (creat && excl) {
        disposition = CREATE_NEW;
    } else if (trunc) {
        disposition = creat ? CREATE_ALWAYS : TRUNCATE_EXISTING;
    } else if (creat) {
        disposition = OPEN_ALWAYS;
    }

    const std::wstring full = joinUnderRoot(root_, vp.parts);
    HANDLE h = CreateFileW(full.c_str(), access,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, disposition, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return GetLastError();

    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(h, &info)) {
        const DWORD e = GetLastError();
        CloseHandle(h);
        return e;
    }
    if (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
        CloseHandle(h);
        return ERROR_ACCESS_DENIED;
    }

    out = FileHandle{};
    out.handle = h;
    out.is_dir = false;
    out.can_read = read;
    out.can_write = write;
    out.append = append;
    out.for_write = write;
    out.full_path = full;
    out.virtual_path = vp.utf8();
    out.vpath = vp;
    return 0;
}

DWORD SandboxFs::openDirectory(const VirtualPath& vp, FileHandle& out) const {
    if (!vp.ok) return ERROR_INVALID_NAME;
    const DWORD pre = checkExistingReparse(vp.parts);
    if (pre != 0) return pre;
    const std::wstring full = joinUnderRoot(root_, vp.parts);
    const DWORD attrs = GetFileAttributesW(full.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) return GetLastError();
    if (attrs & FILE_ATTRIBUTE_REPARSE_POINT) return ERROR_ACCESS_DENIED;
    if ((attrs & FILE_ATTRIBUTE_DIRECTORY) == 0) return ERROR_DIRECTORY;

    const std::wstring pattern = joinChild(full, L"*");
    WIN32_FIND_DATAW fd{};
    HANDLE find = FindFirstFileW(pattern.c_str(), &fd);
    if (find == INVALID_HANDLE_VALUE) return GetLastError();

    std::vector<DirEntry> entries;
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
        DirEntry e;
        e.name = fd.cFileName;
        e.stat = statFromFindData(fd);
        entries.push_back(std::move(e));
    } while (FindNextFileW(find, &fd));
    const DWORD nextErr = GetLastError();
    FindClose(find);
    if (nextErr != ERROR_NO_MORE_FILES) return nextErr;

    std::sort(entries.begin(), entries.end(), [](const DirEntry& a, const DirEntry& b) {
        return toLowerAscii(a.name) < toLowerAscii(b.name);
    });

    out = FileHandle{};
    out.is_dir = true;
    out.full_path = full;
    out.virtual_path = vp.utf8();
    out.vpath = vp;
    out.entries = std::move(entries);
    out.dir_pos = 0;
    StatInfo st;
    if (statPath(vp, st) == 0) {
        out.dir_stat = st;
    } else {
        out.dir_stat = statFromParts(attrs, 0, 0, 0);
    }
    return 0;
}

DWORD SandboxFs::readFile(FileHandle& fh, uint64_t offset, uint32_t len,
                          std::vector<uint8_t>& out, bool& eof) const {
    out.clear();
    eof = false;
    if (fh.is_dir || fh.handle == INVALID_HANDLE_VALUE) return ERROR_INVALID_HANDLE;
    if (!fh.can_read) return ERROR_ACCESS_DENIED;
    if (offset > static_cast<uint64_t>(LLONG_MAX)) return ERROR_INVALID_PARAMETER;
    if (len == 0) {
        out.clear();
        return 0;
    }
    LARGE_INTEGER li{};
    li.QuadPart = static_cast<LONGLONG>(offset);
    if (!SetFilePointerEx(fh.handle, li, nullptr, FILE_BEGIN)) return GetLastError();
    out.resize(len);
    DWORD got = 0;
    if (!ReadFile(fh.handle, out.data(), len, &got, nullptr)) {
        const DWORD e = GetLastError();
        out.clear();
        return e;
    }
    out.resize(got);
    if (got == 0) {
        eof = true;
        return 0;
    }
    fh.bytes_moved += got;
    return 0;
}

DWORD SandboxFs::writeFile(FileHandle& fh, uint64_t offset, const uint8_t* data, size_t len) const {
    if (fh.is_dir || fh.handle == INVALID_HANDLE_VALUE) return ERROR_INVALID_HANDLE;
    if (!fh.can_write) return ERROR_ACCESS_DENIED;
    if (len == 0) return 0;
    if (!fh.append && offset > static_cast<uint64_t>(LLONG_MAX)) return ERROR_INVALID_PARAMETER;

    LARGE_INTEGER li{};
    if (fh.append) {
        li.QuadPart = 0;
        if (!SetFilePointerEx(fh.handle, li, nullptr, FILE_END)) return GetLastError();
    } else {
        li.QuadPart = static_cast<LONGLONG>(offset);
        if (!SetFilePointerEx(fh.handle, li, nullptr, FILE_BEGIN)) return GetLastError();
    }

    size_t sent = 0;
    while (sent < len) {
        const DWORD chunk = static_cast<DWORD>(std::min<size_t>(len - sent, 1u << 20));
        DWORD written = 0;
        if (!WriteFile(fh.handle, data + sent, chunk, &written, nullptr)) return GetLastError();
        if (written == 0) return ERROR_WRITE_FAULT;
        sent += written;
    }
    fh.bytes_moved += sent;
    fh.wrote = true;
    return 0;
}

DWORD SandboxFs::removeFile(const VirtualPath& vp) const {
    if (!vp.ok) return ERROR_INVALID_NAME;
    if (vp.parts.empty()) return ERROR_ACCESS_DENIED;
    const DWORD pre = checkExistingReparse(vp.parts);
    if (pre != 0) return pre;
    const std::wstring full = joinUnderRoot(root_, vp.parts);
    DWORD attrs = GetFileAttributesW(full.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) return GetLastError();
    if ((attrs & FILE_ATTRIBUTE_REPARSE_POINT) || (attrs & FILE_ATTRIBUTE_DIRECTORY)) {
        return ERROR_ACCESS_DENIED;
    }
    if (DeleteFileW(full.c_str())) return 0;
    DWORD e = GetLastError();
    if (e == ERROR_ACCESS_DENIED && (attrs & FILE_ATTRIBUTE_READONLY)) {
        attrs &= ~FILE_ATTRIBUTE_READONLY;
        if (!SetFileAttributesW(full.c_str(), attrs)) return GetLastError();
        if (DeleteFileW(full.c_str())) return 0;
        e = GetLastError();
    }
    return e;
}

DWORD SandboxFs::makeDirectory(const VirtualPath& vp) const {
    if (!vp.ok) return ERROR_INVALID_NAME;
    const DWORD pre = checkExistingReparse(vp.parts);
    if (pre != 0) return pre;
    if (vp.parts.empty()) return ERROR_ALREADY_EXISTS;
    const std::wstring full = joinUnderRoot(root_, vp.parts);
    if (CreateDirectoryW(full.c_str(), nullptr)) return 0;
    return GetLastError();
}

DWORD SandboxFs::removeDirectory(const VirtualPath& vp) const {
    if (!vp.ok) return ERROR_INVALID_NAME;
    if (vp.parts.empty()) return ERROR_ACCESS_DENIED;
    const DWORD pre = checkExistingReparse(vp.parts);
    if (pre != 0) return pre;
    const std::wstring full = joinUnderRoot(root_, vp.parts);
    const DWORD attrs = GetFileAttributesW(full.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) return GetLastError();
    if (attrs & FILE_ATTRIBUTE_REPARSE_POINT) return ERROR_ACCESS_DENIED;
    if ((attrs & FILE_ATTRIBUTE_DIRECTORY) == 0) return ERROR_DIRECTORY;
    if (RemoveDirectoryW(full.c_str())) return 0;
    return GetLastError();
}

DWORD SandboxFs::renamePath(const VirtualPath& from, const VirtualPath& to) const {
    if (!from.ok || !to.ok) return ERROR_INVALID_NAME;
    if (from.parts.empty() || to.parts.empty()) return ERROR_ACCESS_DENIED;
    const DWORD preFrom = checkExistingReparse(from.parts);
    if (preFrom != 0) return preFrom;
    const DWORD preTo = checkExistingReparse(to.parts);
    if (preTo != 0) return preTo;

    const std::wstring oldFull = joinUnderRoot(root_, from.parts);
    const std::wstring newFull = joinUnderRoot(root_, to.parts);
    const DWORD oldAttrs = GetFileAttributesW(oldFull.c_str());
    if (oldAttrs == INVALID_FILE_ATTRIBUTES) return GetLastError();
    if (oldAttrs & FILE_ATTRIBUTE_REPARSE_POINT) return ERROR_ACCESS_DENIED;
    if (MoveFileExW(oldFull.c_str(), newFull.c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        return 0;
    }
    return GetLastError();
}

DWORD SandboxFs::applyAttributesToHandle(HANDLE h, bool isDir, bool canWrite,
                                         const std::wstring& fullPath,
                                         const AttrUpdate& update) const {
    if (update.flags & kAttrSize) {
        if (isDir) return ERROR_ACCESS_DENIED;
        if (!canWrite) return ERROR_ACCESS_DENIED;
        if (update.size > static_cast<uint64_t>(LLONG_MAX)) return ERROR_INVALID_PARAMETER;
        LARGE_INTEGER li{};
        li.QuadPart = static_cast<LONGLONG>(update.size);
        if (!SetFilePointerEx(h, li, nullptr, FILE_BEGIN)) return GetLastError();
        if (!SetEndOfFile(h)) return GetLastError();
    }
    if (update.flags & kAttrAcmodtime) {
        FILETIME at = unixToFileTime(update.atime);
        FILETIME mt = unixToFileTime(update.mtime);
        if (!SetFileTime(h, nullptr, &at, &mt)) return GetLastError();
    }
    if ((update.flags & kAttrPermissions) && !fullPath.empty()) {
        const DWORD attrs = GetFileAttributesW(fullPath.c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES) return GetLastError();
        const bool wantReadOnly = (update.permissions & 0222u) == 0;
        const DWORD newAttrs = wantReadOnly ? (attrs | FILE_ATTRIBUTE_READONLY)
                                             : (attrs & ~FILE_ATTRIBUTE_READONLY);
        if (newAttrs != attrs && !SetFileAttributesW(fullPath.c_str(), newAttrs)) {
            return GetLastError();
        }
    }
    return 0;
}

DWORD SandboxFs::setStatHandle(const FileHandle& fh, const AttrUpdate& update) const {
    if (fh.is_dir) {
        if (fh.vpath.ok) return setStatPath(fh.vpath, update);
        return ERROR_INVALID_HANDLE;
    }
    if (fh.handle == INVALID_HANDLE_VALUE) return ERROR_INVALID_HANDLE;
    return applyAttributesToHandle(fh.handle, false, fh.can_write, fh.full_path, update);
}

DWORD SandboxFs::setStatPath(const VirtualPath& vp, const AttrUpdate& update) const {
    if (!vp.ok) return ERROR_INVALID_NAME;
    const DWORD pre = checkExistingReparse(vp.parts);
    if (pre != 0) return pre;
    const std::wstring full = joinUnderRoot(root_, vp.parts);
    const DWORD attrs = GetFileAttributesW(full.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) return GetLastError();
    if (attrs & FILE_ATTRIBUTE_REPARSE_POINT) return ERROR_ACCESS_DENIED;
    const bool isDir = (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;

    const bool wantSize = (update.flags & kAttrSize) != 0;
    const bool wantMeta = (update.flags & (kAttrAcmodtime | kAttrPermissions)) != 0;
    if (wantSize && isDir) return ERROR_ACCESS_DENIED;
    DWORD access = 0;
    if (wantSize) access |= GENERIC_WRITE;
    if (wantMeta) access |= FILE_WRITE_ATTRIBUTES;
    if (access == 0) return 0;

    HANDLE h = CreateFileW(full.c_str(), access,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING,
                           isDir ? FILE_FLAG_BACKUP_SEMANTICS : FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return GetLastError();
    const DWORD rc = applyAttributesToHandle(h, isDir, wantSize, full, update);
    CloseHandle(h);
    return rc;
}

DWORD SandboxFs::diskFree(const VirtualPath& vp, uint64_t& totalBytes, uint64_t& freeBytes) const {
    totalBytes = 0;
    freeBytes = 0;
    if (!vp.ok) return ERROR_INVALID_NAME;
    const DWORD pre = checkExistingReparse(vp.parts);
    if (pre != 0) return pre;
    const std::wstring full = joinUnderRoot(root_, vp.parts);
    ULARGE_INTEGER avail{}, total{}, totalFree{};
    if (!GetDiskFreeSpaceExW(full.c_str(), &avail, &total, &totalFree)) return GetLastError();
    totalBytes = total.QuadPart;
    freeBytes = avail.QuadPart;
    return 0;
}

void SandboxFs::closeHandle(FileHandle& fh) {
    if (fh.handle != INVALID_HANDLE_VALUE) {
        CloseHandle(fh.handle);
        fh.handle = INVALID_HANDLE_VALUE;
    }
}

} // namespace fs
