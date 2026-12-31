#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace fs {

struct ServerOptions {
    std::string username;
    std::string password;
    std::string root_directory;      // Local filesystem path (UTF-8)
    std::wstring host_key_path;      // Full local path of the Ed25519 host key
    std::string bind_address = "0.0.0.0";
    uint16_t port = 2222;            // 0 lets the OS choose a free port (tests)
};

class SftpServer {
public:
    using LogCallback = std::function<void(const std::string&)>;

    explicit SftpServer(LogCallback logger);
    ~SftpServer();

    SftpServer(const SftpServer&) = delete;
    SftpServer& operator=(const SftpServer&) = delete;

    // Starts listening synchronously. On failure returns false and writes an
    // English diagnostic to error; details are also sent to the log callback.
    bool start(const ServerOptions& options, std::string& error);
    void stop();

    bool isRunning() const;
    uint16_t port() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace fs
