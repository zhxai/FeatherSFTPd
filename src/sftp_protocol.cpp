#include "sftp_protocol.h"

#include "platform.h"
#include "util.h"

#include <algorithm>
#include <climits>
#include <cstdio>
#include <cstring>
#include <ctime>

namespace fs {

class ByteReader {
public:
    ByteReader(const uint8_t* data, size_t len) : data_(data), size_(len), pos_(0) {}

    size_t remaining() const { return size_ - pos_; }
    bool u8(uint8_t& v) {
        if (remaining() < 1) return false;
        v = data_[pos_++];
        return true;
    }
    bool u32(uint32_t& v) {
        if (remaining() < 4) return false;
        v = (static_cast<uint32_t>(data_[pos_]) << 24) |
            (static_cast<uint32_t>(data_[pos_ + 1]) << 16) |
            (static_cast<uint32_t>(data_[pos_ + 2]) << 8) |
            static_cast<uint32_t>(data_[pos_ + 3]);
        pos_ += 4;
        return true;
    }
    bool u64(uint64_t& v) {
        uint32_t hi = 0, lo = 0;
        if (!u32(hi) || !u32(lo)) return false;
        v = (static_cast<uint64_t>(hi) << 32) | lo;
        return true;
    }
    bool str(std::string& v) {
        uint32_t len = 0;
        if (!u32(len)) return false;
        if (len > remaining()) return false;
        v.assign(reinterpret_cast<const char*>(data_ + pos_), len);
        pos_ += len;
        return true;
    }

private:
    const uint8_t* data_;
    size_t size_;
    size_t pos_;
};

namespace {

constexpr uint32_t kMaxPacket = 2u * 1024u * 1024u;
constexpr uint32_t kMaxReadChunk = 64u * 1024u;
constexpr size_t kMaxHandles = 256;
constexpr size_t kMaxDirBatch = 64;
constexpr size_t kMaxDirBatchBytes = 48u * 1024u;
constexpr uint32_t kFileXferVersion = 3;

enum : uint8_t {
    FXP_INIT = 1,
    FXP_VERSION = 2,
    FXP_OPEN = 3,
    FXP_CLOSE = 4,
    FXP_READ = 5,
    FXP_WRITE = 6,
    FXP_LSTAT = 7,
    FXP_FSTAT = 8,
    FXP_SETSTAT = 9,
    FXP_FSETSTAT = 10,
    FXP_OPENDIR = 11,
    FXP_READDIR = 12,
    FXP_REMOVE = 13,
    FXP_MKDIR = 14,
    FXP_RMDIR = 15,
    FXP_REALPATH = 16,
    FXP_STAT = 17,
    FXP_RENAME = 18,
    FXP_READLINK = 19,
    FXP_SYMLINK = 20,
    FXP_EXTENDED = 200,
    FXP_EXTENDED_REPLY = 201,
    FXP_STATUS = 101,
    FXP_HANDLE = 102,
    FXP_DATA = 103,
    FXP_NAME = 104,
    FXP_ATTRS = 105,
};

enum : uint32_t {
    FX_OK = 0,
    FX_EOF = 1,
    FX_NO_SUCH_FILE = 2,
    FX_PERMISSION_DENIED = 3,
    FX_FAILURE = 4,
    FX_BAD_MESSAGE = 5,
    FX_OP_UNSUPPORTED = 8,
};

void writeBE32(uint8_t* p, uint32_t v) {
    p[0] = static_cast<uint8_t>((v >> 24) & 0xff);
    p[1] = static_cast<uint8_t>((v >> 16) & 0xff);
    p[2] = static_cast<uint8_t>((v >> 8) & 0xff);
    p[3] = static_cast<uint8_t>(v & 0xff);
}

class ByteWriter {
public:
    void u8(uint8_t v) { buf_.push_back(v); }
    void u32(uint32_t v) {
        buf_.push_back(static_cast<uint8_t>((v >> 24) & 0xff));
        buf_.push_back(static_cast<uint8_t>((v >> 16) & 0xff));
        buf_.push_back(static_cast<uint8_t>((v >> 8) & 0xff));
        buf_.push_back(static_cast<uint8_t>(v & 0xff));
    }
    void u64(uint64_t v) {
        u32(static_cast<uint32_t>(v >> 32));
        u32(static_cast<uint32_t>(v & 0xffffffffu));
    }
    void str(const char* data, size_t len) {
        u32(static_cast<uint32_t>(len));
        buf_.insert(buf_.end(), reinterpret_cast<const uint8_t*>(data),
                    reinterpret_cast<const uint8_t*>(data) + len);
    }
    void str(const std::string& s) { str(s.data(), s.size()); }
    const std::vector<uint8_t>& data() const { return buf_; }
    std::vector<uint8_t>& mutableData() { return buf_; }

private:
    std::vector<uint8_t> buf_;
};

bool parseAttrs(ByteReader& r, AttrUpdate& a) {
    a = AttrUpdate{};
    if (!r.u32(a.flags)) return false;
    if (a.flags & kAttrSize) {
        if (!r.u64(a.size)) return false;
    }
    if (a.flags & kAttrUidGid) {
        if (!r.u32(a.uid) || !r.u32(a.gid)) return false;
    }
    if (a.flags & kAttrPermissions) {
        if (!r.u32(a.permissions)) return false;
    }
    if (a.flags & kAttrAcmodtime) {
        if (!r.u32(a.atime) || !r.u32(a.mtime)) return false;
    }
    if (a.flags & kAttrExtended) {
        uint32_t count = 0;
        if (!r.u32(count)) return false;
        if (count > 64) return false;
        for (uint32_t i = 0; i < count; ++i) {
            std::string type, data;
            if (!r.str(type) || !r.str(data)) return false;
        }
    }
    return true;
}

void writeAttrs(ByteWriter& w, const StatInfo& st) {
    w.u32(kAttrSize | kAttrPermissions | kAttrAcmodtime);
    w.u64(st.size);
    w.u32(st.mode);
    w.u32(st.atime);
    w.u32(st.mtime);
}

std::string modeString(const StatInfo& st) {
    std::string s(10, '-');
    s[0] = st.is_dir ? 'd' : '-';
    const uint32_t m = st.mode;
    const char rwx[3] = {'r', 'w', 'x'};
    for (int who = 0; who < 3; ++who) {
        const int shift = (2 - who) * 3;
        for (int bit = 0; bit < 3; ++bit) {
            if (m & (1u << (shift + (2 - bit)))) s[1 + who * 3 + bit] = rwx[bit];
        }
    }
    return s;
}

std::string makeLongName(const StatInfo& st, const std::string& name) {
    std::string out = modeString(st);
    out += " 1 owner group ";
    out += std::to_string(st.size);
    out += ' ';
    if (st.mtime != 0) {
        const std::time_t t = static_cast<std::time_t>(st.mtime);
        std::tm tm{};
#if defined(_WIN32)
        localtime_s(&tm, &t);
#else
        localtime_r(&t, &tm);
#endif
        char date[40];
        std::snprintf(date, sizeof(date), "%04d-%02d-%02d %02d:%02d",
                      tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
                      tm.tm_hour, tm.tm_min);
        out += date;
    } else {
        out += "1970-01-01 00:00";
    }
    out += ' ';
    out += name;
    return out;
}

uint32_t normalizeStatusForDisplay(DWORD err) {
    return static_cast<uint32_t>(err & 0xffffu);
}

} // namespace

SftpProtocol::SftpProtocol(ssh_channel channel, std::shared_ptr<SandboxFs> fs, LogFn log)
    : channel_(channel), fs_(std::move(fs)), log_(std::move(log)) {}

SftpProtocol::~SftpProtocol() {
    for (auto& [key, fh] : handles_) {
        SandboxFs::closeHandle(fh);
    }
    handles_.clear();
}

std::string SftpProtocol::allocHandle(FileHandle&& fh) {
    const uint32_t id = nextHandle_++;
    if (nextHandle_ == 0) nextHandle_ = 1;
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%08x", id);
    std::string key(buf);
    handles_.emplace(key, std::move(fh));
    return key;
}

bool SftpProtocol::sendPacket(uint8_t type, const std::vector<uint8_t>& payload) {
    if (failed_) return false;
    std::vector<uint8_t> frame(5 + payload.size());
    writeBE32(frame.data(), static_cast<uint32_t>(payload.size() + 1));
    frame[4] = type;
    if (!payload.empty()) std::memcpy(frame.data() + 5, payload.data(), payload.size());
    size_t sent = 0;
    while (sent < frame.size()) {
        const uint32_t chunk = static_cast<uint32_t>(
            std::min<size_t>(frame.size() - sent, 1u << 20));
        const int n = ssh_channel_write(channel_, frame.data() + sent, chunk);
        if (n <= 0) {
            failed_ = true;
            return false;
        }
        sent += static_cast<size_t>(n);
    }
    return true;
}

void SftpProtocol::sendStatus(uint32_t id, uint32_t code, const std::string& message) {
    ByteWriter w;
    w.u32(id);
    w.u32(code);
    w.str(message);
    w.str("");
    sendPacket(FXP_STATUS, w.data());
}

void SftpProtocol::sendHandle(uint32_t id, const std::string& handle) {
    ByteWriter w;
    w.u32(id);
    w.str(handle);
    sendPacket(FXP_HANDLE, w.data());
}

void SftpProtocol::sendData(uint32_t id, const uint8_t* data, size_t len) {
    ByteWriter w;
    w.u32(id);
    w.u32(static_cast<uint32_t>(len));
    if (len > 0) w.mutableData().insert(w.mutableData().end(), data, data + len);
    sendPacket(FXP_DATA, w.data());
}

void SftpProtocol::sendAttrs(uint32_t id, const StatInfo& st) {
    ByteWriter w;
    w.u32(id);
    writeAttrs(w, st);
    sendPacket(FXP_ATTRS, w.data());
}

void SftpProtocol::sendName(uint32_t id, const std::string& name, const StatInfo& st, bool hasAttrs) {
    ByteWriter w;
    w.u32(id);
    w.u32(1);
    w.str(name);
    w.str(hasAttrs ? makeLongName(st, name) : name);
    if (hasAttrs) writeAttrs(w, st);
    else w.u32(0);
    sendPacket(FXP_NAME, w.data());
}

void SftpProtocol::sendNames(uint32_t id, const std::vector<std::pair<std::string, StatInfo>>& entries) {
    ByteWriter w;
    w.u32(id);
    w.u32(static_cast<uint32_t>(entries.size()));
    for (const auto& [name, st] : entries) {
        w.str(name);
        w.str(makeLongName(st, name));
        writeAttrs(w, st);
    }
    sendPacket(FXP_NAME, w.data());
}

void SftpProtocol::sendFsError(uint32_t id, DWORD err) {
    uint32_t code = FX_FAILURE;
    std::string msg = "Failure (Windows error " + std::to_string(normalizeStatusForDisplay(err)) + ")";
    switch (err) {
        case ERROR_FILE_NOT_FOUND:
        case ERROR_PATH_NOT_FOUND:
            code = FX_NO_SUCH_FILE;
            msg = "No such file or directory";
            break;
        case ERROR_ACCESS_DENIED:
        case ERROR_SHARING_VIOLATION:
        case ERROR_LOCK_VIOLATION:
        case ERROR_PRIVILEGE_NOT_HELD:
            code = FX_PERMISSION_DENIED;
            msg = "Permission denied";
            break;
        case ERROR_WRITE_PROTECT:
            code = FX_PERMISSION_DENIED;
            msg = "Write protected";
            break;
        case ERROR_ALREADY_EXISTS:
        case ERROR_FILE_EXISTS:
            msg = "File exists";
            break;
        case ERROR_DIR_NOT_EMPTY:
            msg = "Directory not empty";
            break;
        case ERROR_DISK_FULL:
        case ERROR_HANDLE_DISK_FULL:
            msg = "No space left on device";
            break;
        case ERROR_NOT_SUPPORTED:
        case ERROR_INVALID_FUNCTION:
        case ERROR_CALL_NOT_IMPLEMENTED:
            code = FX_OP_UNSUPPORTED;
            msg = "Operation not supported";
            break;
        case ERROR_DIRECTORY:
            msg = "Not a directory";
            break;
        case ERROR_INVALID_HANDLE:
            msg = "Invalid handle";
            break;
        case ERROR_INVALID_NAME:
        case ERROR_INVALID_PARAMETER:
            msg = "Invalid argument";
            break;
        default:
            break;
    }
    sendStatus(id, code, msg);
}

bool SftpProtocol::resolvePath(uint32_t id, const std::string& raw, VirtualPath& vp) {
    vp = normalizeVirtualPath(raw);
    if (!vp.ok) {
        if (log_) log_("Rejected path '" + sanitizeForLog(raw, 160) + "': " + vp.error);
        sendStatus(id, FX_PERMISSION_DENIED, vp.error);
        return false;
    }
    return true;
}

void SftpProtocol::handleInit(const uint8_t* body, size_t bodyLen) {
    if (initialized_) {
        if (log_) log_("Protocol error: duplicate SSH_FXP_INIT");
        failed_ = true;
        return;
    }
    ByteReader r(body, bodyLen);
    uint32_t clientVersion = 0;
    if (!r.u32(clientVersion)) {
        if (log_) log_("Protocol error: truncated SSH_FXP_INIT");
        failed_ = true;
        return;
    }
    initialized_ = true;
    ByteWriter w;
    w.u32(kFileXferVersion);
    w.str("posix-rename@openssh.com");
    w.str("1");
    w.str("statvfs@openssh.com");
    w.str("2");
    sendPacket(FXP_VERSION, w.data());
}

void SftpProtocol::handleRequest(uint8_t type, uint32_t id, ByteReader& r) {
    switch (type) {
        case FXP_OPEN: {
            std::string filename;
            uint32_t pflags = 0;
            AttrUpdate attrs;
            if (!r.str(filename) || !r.u32(pflags) || !parseAttrs(r, attrs)) {
                sendStatus(id, FX_BAD_MESSAGE, "Malformed OPEN request");
                return;
            }
            VirtualPath vp;
            if (!resolvePath(id, filename, vp)) return;
            if (handles_.size() >= kMaxHandles) {
                sendStatus(id, FX_FAILURE, "Too many open handles");
                return;
            }
            FileHandle fh;
            const DWORD e = fs_->openFile(vp, pflags, fh);
            if (e != 0) {
                if (log_ && e == ERROR_ACCESS_DENIED) {
                    log_("Open denied: " + vp.utf8());
                }
                sendFsError(id, e);
                return;
            }
            sendHandle(id, allocHandle(std::move(fh)));
            return;
        }
        case FXP_CLOSE: {
            std::string handle;
            if (!r.str(handle)) {
                sendStatus(id, FX_BAD_MESSAGE, "Malformed CLOSE request");
                return;
            }
            auto it = handles_.find(handle);
            if (it == handles_.end()) {
                sendStatus(id, FX_FAILURE, "Invalid handle");
                return;
            }
            FileHandle fh = std::move(it->second);
            handles_.erase(it);
            const bool isDir = fh.is_dir;
            const bool forWrite = fh.for_write;
            const bool canRead = fh.can_read;
            const uint64_t bytes = fh.bytes_moved;
            const std::string vpath = fh.virtual_path;
            SandboxFs::closeHandle(fh);
            if (!isDir && log_) {
                if (forWrite) {
                    log_("Uploaded " + vpath + " (" + std::to_string(bytes) + " bytes)");
                } else if (canRead) {
                    log_("Downloaded " + vpath + " (" + std::to_string(bytes) + " bytes)");
                }
            }
            sendStatus(id, FX_OK);
            return;
        }
        case FXP_READ: {
            std::string handle;
            uint64_t offset = 0;
            uint32_t len = 0;
            if (!r.str(handle) || !r.u64(offset) || !r.u32(len)) {
                sendStatus(id, FX_BAD_MESSAGE, "Malformed READ request");
                return;
            }
            auto it = handles_.find(handle);
            if (it == handles_.end() || it->second.is_dir) {
                sendStatus(id, FX_FAILURE, "Invalid handle");
                return;
            }
            const uint32_t want = std::min<uint32_t>(len, kMaxReadChunk);
            std::vector<uint8_t> data;
            bool eof = false;
            const DWORD e = fs_->readFile(it->second, offset, want, data, eof);
            if (e != 0) {
                sendFsError(id, e);
                return;
            }
            if (eof) {
                sendStatus(id, FX_EOF);
                return;
            }
            sendData(id, data.data(), data.size());
            return;
        }
        case FXP_WRITE: {
            std::string handle;
            uint64_t offset = 0;
            std::string data;
            if (!r.str(handle) || !r.u64(offset) || !r.str(data)) {
                sendStatus(id, FX_BAD_MESSAGE, "Malformed WRITE request");
                return;
            }
            auto it = handles_.find(handle);
            if (it == handles_.end() || it->second.is_dir) {
                sendStatus(id, FX_FAILURE, "Invalid handle");
                return;
            }
            const DWORD e = fs_->writeFile(it->second, offset,
                                           reinterpret_cast<const uint8_t*>(data.data()), data.size());
            if (e != 0) {
                sendFsError(id, e);
                return;
            }
            sendStatus(id, FX_OK);
            return;
        }
        case FXP_LSTAT:
        case FXP_STAT: {
            std::string filename;
            if (!r.str(filename)) {
                sendStatus(id, FX_BAD_MESSAGE, "Malformed STAT request");
                return;
            }
            VirtualPath vp;
            if (!resolvePath(id, filename, vp)) return;
            StatInfo st;
            const DWORD e = fs_->statPath(vp, st);
            if (e != 0) {
                sendFsError(id, e);
                return;
            }
            sendAttrs(id, st);
            return;
        }
        case FXP_FSTAT: {
            std::string handle;
            if (!r.str(handle)) {
                sendStatus(id, FX_BAD_MESSAGE, "Malformed FSTAT request");
                return;
            }
            auto it = handles_.find(handle);
            if (it == handles_.end()) {
                sendStatus(id, FX_FAILURE, "Invalid handle");
                return;
            }
            StatInfo st;
            const DWORD e = fs_->statHandle(it->second, st);
            if (e != 0) {
                sendFsError(id, e);
                return;
            }
            sendAttrs(id, st);
            return;
        }
        case FXP_SETSTAT: {
            std::string filename;
            AttrUpdate attrs;
            if (!r.str(filename) || !parseAttrs(r, attrs)) {
                sendStatus(id, FX_BAD_MESSAGE, "Malformed SETSTAT request");
                return;
            }
            VirtualPath vp;
            if (!resolvePath(id, filename, vp)) return;
            const DWORD e = fs_->setStatPath(vp, attrs);
            if (e != 0) {
                sendFsError(id, e);
                return;
            }
            sendStatus(id, FX_OK);
            return;
        }
        case FXP_FSETSTAT: {
            std::string handle;
            AttrUpdate attrs;
            if (!r.str(handle) || !parseAttrs(r, attrs)) {
                sendStatus(id, FX_BAD_MESSAGE, "Malformed FSETSTAT request");
                return;
            }
            auto it = handles_.find(handle);
            if (it == handles_.end()) {
                sendStatus(id, FX_FAILURE, "Invalid handle");
                return;
            }
            const DWORD e = fs_->setStatHandle(it->second, attrs);
            if (e != 0) {
                sendFsError(id, e);
                return;
            }
            sendStatus(id, FX_OK);
            return;
        }
        case FXP_OPENDIR: {
            std::string filename;
            if (!r.str(filename)) {
                sendStatus(id, FX_BAD_MESSAGE, "Malformed OPENDIR request");
                return;
            }
            VirtualPath vp;
            if (!resolvePath(id, filename, vp)) return;
            if (handles_.size() >= kMaxHandles) {
                sendStatus(id, FX_FAILURE, "Too many open handles");
                return;
            }
            FileHandle fh;
            const DWORD e = fs_->openDirectory(vp, fh);
            if (e != 0) {
                if (log_ && e == ERROR_ACCESS_DENIED) {
                    log_("Directory open denied: " + vp.utf8());
                }
                sendFsError(id, e);
                return;
            }
            sendHandle(id, allocHandle(std::move(fh)));
            return;
        }
        case FXP_READDIR: {
            std::string handle;
            if (!r.str(handle)) {
                sendStatus(id, FX_BAD_MESSAGE, "Malformed READDIR request");
                return;
            }
            auto it = handles_.find(handle);
            if (it == handles_.end() || !it->second.is_dir) {
                sendStatus(id, FX_FAILURE, "Invalid handle");
                return;
            }
            FileHandle& fh = it->second;
            if (fh.dir_pos >= fh.entries.size()) {
                sendStatus(id, FX_EOF);
                return;
            }
            std::vector<std::pair<std::string, StatInfo>> batch;
            size_t approxBytes = 0;
            while (fh.dir_pos < fh.entries.size() && batch.size() < kMaxDirBatch &&
                   approxBytes < kMaxDirBatchBytes) {
                const DirEntry& de = fh.entries[fh.dir_pos++];
                std::string name = wideToUtf8(de.name);
                if (name.empty()) continue;
                approxBytes += name.size() * 2 + 96;
                batch.emplace_back(std::move(name), de.stat);
            }
            if (batch.empty()) {
                sendStatus(id, FX_EOF);
                return;
            }
            sendNames(id, batch);
            return;
        }
        case FXP_REMOVE: {
            std::string filename;
            if (!r.str(filename)) {
                sendStatus(id, FX_BAD_MESSAGE, "Malformed REMOVE request");
                return;
            }
            VirtualPath vp;
            if (!resolvePath(id, filename, vp)) return;
            const DWORD e = fs_->removeFile(vp);
            if (e != 0) {
                sendFsError(id, e);
                return;
            }
            if (log_) log_("Removed file " + vp.utf8());
            sendStatus(id, FX_OK);
            return;
        }
        case FXP_MKDIR: {
            std::string filename;
            AttrUpdate attrs;
            if (!r.str(filename) || !parseAttrs(r, attrs)) {
                sendStatus(id, FX_BAD_MESSAGE, "Malformed MKDIR request");
                return;
            }
            VirtualPath vp;
            if (!resolvePath(id, filename, vp)) return;
            const DWORD e = fs_->makeDirectory(vp);
            if (e != 0) {
                sendFsError(id, e);
                return;
            }
            if (log_) log_("Created directory " + vp.utf8());
            sendStatus(id, FX_OK);
            return;
        }
        case FXP_RMDIR: {
            std::string filename;
            if (!r.str(filename)) {
                sendStatus(id, FX_BAD_MESSAGE, "Malformed RMDIR request");
                return;
            }
            VirtualPath vp;
            if (!resolvePath(id, filename, vp)) return;
            const DWORD e = fs_->removeDirectory(vp);
            if (e != 0) {
                sendFsError(id, e);
                return;
            }
            if (log_) log_("Removed directory " + vp.utf8());
            sendStatus(id, FX_OK);
            return;
        }
        case FXP_REALPATH: {
            std::string filename;
            if (!r.str(filename)) {
                sendStatus(id, FX_BAD_MESSAGE, "Malformed REALPATH request");
                return;
            }
            VirtualPath vp;
            if (!resolvePath(id, filename, vp)) return;
            const std::string canonical = vp.utf8();
            StatInfo st;
            const bool exists = fs_->statPath(vp, st) == 0;
            sendName(id, canonical, st, exists);
            return;
        }
        case FXP_RENAME:
        case FXP_SYMLINK: {
            if (type == FXP_SYMLINK) {
                sendStatus(id, FX_OP_UNSUPPORTED, "Symbolic links are not supported");
                return;
            }
            std::string oldName, newName;
            if (!r.str(oldName) || !r.str(newName)) {
                sendStatus(id, FX_BAD_MESSAGE, "Malformed RENAME request");
                return;
            }
            VirtualPath from, to;
            if (!resolvePath(id, oldName, from)) return;
            if (!resolvePath(id, newName, to)) return;
            const DWORD e = fs_->renamePath(from, to);
            if (e != 0) {
                sendFsError(id, e);
                return;
            }
            if (log_) log_("Renamed " + from.utf8() + " to " + to.utf8());
            sendStatus(id, FX_OK);
            return;
        }
        case FXP_READLINK: {
            std::string filename;
            if (!r.str(filename)) {
                sendStatus(id, FX_BAD_MESSAGE, "Malformed READLINK request");
                return;
            }
            sendStatus(id, FX_OP_UNSUPPORTED, "Symbolic links are not supported");
            return;
        }
        case FXP_EXTENDED: {
            std::string ext;
            if (!r.str(ext)) {
                sendStatus(id, FX_BAD_MESSAGE, "Malformed EXTENDED request");
                return;
            }
            if (ext == "posix-rename@openssh.com") {
                std::string oldName, newName;
                if (!r.str(oldName) || !r.str(newName)) {
                    sendStatus(id, FX_BAD_MESSAGE, "Malformed posix-rename request");
                    return;
                }
                VirtualPath from, to;
                if (!resolvePath(id, oldName, from)) return;
                if (!resolvePath(id, newName, to)) return;
                const DWORD e = fs_->renamePath(from, to);
                if (e != 0) {
                    sendFsError(id, e);
                    return;
                }
                if (log_) log_("Renamed " + from.utf8() + " to " + to.utf8());
                sendStatus(id, FX_OK);
                return;
            }
            if (ext == "statvfs@openssh.com") {
                std::string filename;
                if (!r.str(filename)) {
                    sendStatus(id, FX_BAD_MESSAGE, "Malformed statvfs request");
                    return;
                }
                VirtualPath vp;
                if (!resolvePath(id, filename, vp)) return;
                uint64_t totalBytes = 0, freeBytes = 0;
                const DWORD e = fs_->diskFree(vp, totalBytes, freeBytes);
                if (e != 0) {
                    sendFsError(id, e);
                    return;
                }
                constexpr uint64_t kBlock = 4096;
                ByteWriter w;
                w.u32(id);
                w.u64(kBlock);                 // f_bsize
                w.u64(kBlock);                 // f_frsize
                w.u64(totalBytes / kBlock);    // f_blocks
                w.u64(freeBytes / kBlock);     // f_bfree
                w.u64(freeBytes / kBlock);     // f_bavail
                w.u64(0);                      // f_files
                w.u64(0);                      // f_ffree
                w.u64(0);                      // f_favail
                w.u64(0);                      // f_fsid
                w.u64(0);                      // f_flag
                w.u64(255);                    // f_namemax
                sendPacket(FXP_EXTENDED_REPLY, w.data());
                return;
            }
            sendStatus(id, FX_OP_UNSUPPORTED, "Unsupported extension");
            return;
        }
        default:
            sendStatus(id, FX_OP_UNSUPPORTED, "Operation not supported");
            return;
    }
}

bool SftpProtocol::processPacket(uint8_t type, const uint8_t* body, size_t bodyLen) {
    if (type == FXP_INIT) {
        handleInit(body, bodyLen);
        return !failed_;
    }
    if (!initialized_) {
        if (log_) log_("Protocol error: request before SSH_FXP_INIT");
        failed_ = true;
        return false;
    }
    ByteReader r(body, bodyLen);
    uint32_t id = 0;
    if (!r.u32(id)) {
        if (log_) log_("Protocol error: request without id");
        failed_ = true;
        return false;
    }
    handleRequest(type, id, r);
    return !failed_;
}

bool SftpProtocol::consume(std::vector<uint8_t>& buffer) {
    if (failed_) return false;
    size_t offset = 0;
    while (buffer.size() - offset >= 4) {
        const uint8_t* p = buffer.data() + offset;
        const uint32_t len = (static_cast<uint32_t>(p[0]) << 24) |
                             (static_cast<uint32_t>(p[1]) << 16) |
                             (static_cast<uint32_t>(p[2]) << 8) |
                             static_cast<uint32_t>(p[3]);
        if (len < 1 || len > kMaxPacket) {
            if (log_) log_("Protocol error: invalid SFTP packet length " + std::to_string(len));
            failed_ = true;
            break;
        }
        if (buffer.size() - offset < 4 + static_cast<size_t>(len)) break;
        const uint8_t type = p[4];
        if (!processPacket(type, p + 5, static_cast<size_t>(len) - 1)) break;
        offset += 4 + static_cast<size_t>(len);
    }
    if (offset > 0) buffer.erase(buffer.begin(), buffer.begin() + static_cast<std::ptrdiff_t>(offset));
    return !failed_;
}

} // namespace fs
