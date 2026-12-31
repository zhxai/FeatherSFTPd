#pragma once

#include "sftp_filesystem.h"

#include <libssh/libssh.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace fs {

// Handles one SFTP v3 session on an already accepted SSH channel. Packet
// reading and flow control are owned by the caller; this class parses complete
// SFTP packets from a byte buffer and writes replies to the channel.
class SftpProtocol {
public:
    using LogFn = std::function<void(const std::string&)>;

    SftpProtocol(ssh_channel channel, std::shared_ptr<SandboxFs> fs, LogFn log);
    ~SftpProtocol();

    SftpProtocol(const SftpProtocol&) = delete;
    SftpProtocol& operator=(const SftpProtocol&) = delete;

    // Processes all complete packets at the front of buffer and removes the
    // consumed bytes. Returns false on a fatal protocol or transport error.
    bool consume(std::vector<uint8_t>& buffer);

    bool failed() const { return failed_; }

private:
    bool processPacket(uint8_t type, const uint8_t* body, size_t bodyLen);
    void handleInit(const uint8_t* body, size_t bodyLen);
    void handleRequest(uint8_t type, uint32_t id, class ByteReader& r);

    bool sendPacket(uint8_t type, const std::vector<uint8_t>& payload);
    void sendStatus(uint32_t id, uint32_t code, const std::string& message = {});
    void sendHandle(uint32_t id, const std::string& handle);
    void sendData(uint32_t id, const uint8_t* data, size_t len);
    void sendAttrs(uint32_t id, const StatInfo& st);
    void sendName(uint32_t id, const std::string& name, const StatInfo& st, bool hasAttrs = true);
    void sendNames(uint32_t id, const std::vector<std::pair<std::string, StatInfo>>& entries);
    void sendFsError(uint32_t id, DWORD err);

    std::string allocHandle(FileHandle&& fh);
    bool resolvePath(uint32_t id, const std::string& raw, VirtualPath& vp);

    ssh_channel channel_;
    std::shared_ptr<SandboxFs> fs_;
    LogFn log_;
    bool failed_ = false;
    bool initialized_ = false;
    uint32_t nextHandle_ = 1;
    std::unordered_map<std::string, FileHandle> handles_;
};

} // namespace fs
