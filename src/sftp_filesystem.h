#pragma once

#include "sftp_path.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

namespace fs {

inline constexpr uint32_t kAttrSize = 0x00000001u;
inline constexpr uint32_t kAttrUidGid = 0x00000002u;
inline constexpr uint32_t kAttrPermissions = 0x00000004u;
inline constexpr uint32_t kAttrAcmodtime = 0x00000008u;
inline constexpr uint32_t kAttrExtended = 0x80000000u;

struct StatInfo {
    bool exists = false;
    bool is_dir = false;
    bool is_reparse = false;
    uint64_t size = 0;
    uint32_t mode = 0;
    uint32_t atime = 0;
    uint32_t mtime = 0;
};

struct AttrUpdate {
    uint32_t flags = 0;
    uint64_t size = 0;
    uint32_t uid = 0;
    uint32_t gid = 0;
    uint32_t permissions = 0;
    uint32_t atime = 0;
    uint32_t mtime = 0;
};

struct DirEntry {
    std::wstring name;
    StatInfo stat;
};

struct FileHandle {
    HANDLE handle = INVALID_HANDLE_VALUE;
    bool is_dir = false;
    bool can_read = false;
    bool can_write = false;
    bool append = false;
    bool for_write = false;
    bool wrote = false;
    uint64_t bytes_moved = 0;
    std::wstring full_path;
    std::string virtual_path;
    VirtualPath vpath;
    std::vector<DirEntry> entries;
    size_t dir_pos = 0;
    StatInfo dir_stat;
};

// A minimal Windows filesystem view rooted at one directory. All paths are
// built below the canonical root and existing reparse points (symlinks,
// junctions) are rejected so clients cannot escape the shared folder.
class SandboxFs {
public:
    bool init(const std::string& utf8Root, std::string& error);

    const std::wstring& root() const { return root_; }
    const std::string& rootUtf8() const { return root_utf8_; }

    // All operations return 0 on success or a Win32 error code.
    DWORD statPath(const VirtualPath& vp, StatInfo& out) const;
    DWORD statHandle(const FileHandle& fh, StatInfo& out) const;
    DWORD openFile(const VirtualPath& vp, uint32_t pflags, FileHandle& out) const;
    DWORD openDirectory(const VirtualPath& vp, FileHandle& out) const;
    DWORD readFile(FileHandle& fh, uint64_t offset, uint32_t len,
                   std::vector<uint8_t>& out, bool& eof) const;
    DWORD writeFile(FileHandle& fh, uint64_t offset, const uint8_t* data, size_t len) const;
    DWORD removeFile(const VirtualPath& vp) const;
    DWORD makeDirectory(const VirtualPath& vp) const;
    DWORD removeDirectory(const VirtualPath& vp) const;
    DWORD renamePath(const VirtualPath& from, const VirtualPath& to) const;
    DWORD setStatPath(const VirtualPath& vp, const AttrUpdate& update) const;
    DWORD setStatHandle(const FileHandle& fh, const AttrUpdate& update) const;
    DWORD diskFree(const VirtualPath& vp, uint64_t& totalBytes, uint64_t& freeBytes) const;

    static void closeHandle(FileHandle& fh);

private:
    DWORD checkExistingReparse(const std::vector<std::wstring>& parts) const;
    DWORD applyAttributesToHandle(HANDLE h, bool isDir, bool canWrite,
                                  const std::wstring& fullPath, const AttrUpdate& update) const;

    std::wstring root_;
    std::string root_utf8_;
};

} // namespace fs
