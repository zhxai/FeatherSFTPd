#include "server.h"

#include "hostkey.h"
#include "platform.h"
#include "sftp_filesystem.h"
#include "sftp_protocol.h"
#include "util.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <libssh/callbacks.h>
#include <libssh/libssh.h>
#include <libssh/server.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace fs {

namespace {

constexpr uint32_t kMaxBufferedInput = 8u * 1024u * 1024u;
constexpr int kAuthPollMs = 50;
constexpr int kSessionPollMs = 50;
constexpr int kAuthTimeoutSeconds = 30;
constexpr int kMaxAuthAttempts = 5;

std::string displayFsPath(const std::wstring& path) {
    static const std::wstring kUncPrefix = L"\\\\?\\UNC\\";
    static const std::wstring kPrefix = L"\\\\?\\";
    if (path.rfind(kUncPrefix, 0) == 0) {
        return wideToUtf8(L"\\\\" + path.substr(kUncPrefix.size()));
    }
    if (path.rfind(kPrefix, 0) == 0) {
        return wideToUtf8(path.substr(kPrefix.size()));
    }
    return wideToUtf8(path);
}

bool ensureNetworkReady(std::string& error) {
    static std::once_flag once;
    static bool ok = false;
    static std::string initError;
    std::call_once(once, [] {
        WSADATA wsa{};
        if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
            initError = "Winsock initialization failed.";
            return;
        }
        if (ssh_init() != 0) {
            initError = "libssh initialization failed.";
            return;
        }
        ok = true;
    });
    if (!ok) error = initError;
    return ok;
}

} // namespace

struct SftpServer::Impl {
    struct Connection {
        ssh_session session = nullptr;
        SOCKET fd = INVALID_SOCKET;
        std::string peer;
        std::thread thread;
        std::atomic<bool> done{false};
    };

    struct ConnState {
        Impl* self = nullptr;
        std::shared_ptr<Connection> conn;
        std::shared_ptr<const ServerOptions> options;
        std::shared_ptr<SandboxFs> fs;
        ssh_session session = nullptr;
        ssh_channel channel = nullptr;
        ssh_channel_callbacks_struct channel_cb{};
        bool channel_callbacks_set = false;
        bool authenticated = false;
        int auth_attempts = 0;
        bool sftp_active = false;
        bool eof = false;
        bool closed = false;
        bool protocol_error = false;
        std::vector<uint8_t> inbuf;
        std::unique_ptr<SftpProtocol> sftp;
    };

    explicit Impl(LogCallback logger) : logger_(std::move(logger)) {}

    ~Impl() {
        stop();
    }

    void log(const std::string& message) {
        if (!logger_) return;
        logger_("[" + formatTimestampNow() + "] " + message);
    }

    bool start(const ServerOptions& options, std::string& error);
    void stop();

    void acceptLoop();
    void reapFinished();
    void handleAccepted(SOCKET client, const std::string& peer);
    void connectionMain(const std::shared_ptr<Connection>& conn);

    static int cbAuthPassword(ssh_session session, const char* user, const char* password, void* userdata);
    static ssh_channel cbChannelOpen(ssh_session session, void* userdata);
    static int cbSubsystem(ssh_session session, ssh_channel channel, const char* subsystem, void* userdata);
    static int cbChannelData(ssh_session session, ssh_channel channel, void* data, uint32_t len,
                             int is_stderr, void* userdata);
    static void cbChannelEof(ssh_session session, ssh_channel channel, void* userdata);
    static void cbChannelClose(ssh_session session, ssh_channel channel, void* userdata);

    LogCallback logger_;
    std::mutex lifecycle_mu_;
    std::atomic<bool> running_{false};
    std::atomic<bool> stop_requested_{false};
    std::thread accept_thread_;
    SOCKET listen_socket_ = INVALID_SOCKET;
    ssh_bind bind_ = nullptr;
    std::shared_ptr<const ServerOptions> options_;
    std::shared_ptr<SandboxFs> fs_;
    std::atomic<uint16_t> port_{0};

    std::mutex conn_mu_;
    std::vector<std::shared_ptr<Connection>> conns_;
};

int SftpServer::Impl::cbAuthPassword(ssh_session, const char* user, const char* password, void* userdata) {
    auto* st = static_cast<ConnState*>(userdata);
    const std::string u = user ? user : "";
    const std::string p = password ? password : "";
    const bool userOk = constantTimeEquals(u, st->options->username);
    const bool passOk = constantTimeEquals(p, st->options->password);
    if (userOk & passOk) {
        st->authenticated = true;
        st->self->log("Authentication succeeded for user '" + sanitizeForLog(u) + "' from " + st->conn->peer);
        return SSH_AUTH_SUCCESS;
    }
    ++st->auth_attempts;
    st->self->log("Authentication failed for user '" + sanitizeForLog(u) + "' from " + st->conn->peer);
    return SSH_AUTH_DENIED;
}

ssh_channel SftpServer::Impl::cbChannelOpen(ssh_session session, void* userdata) {
    auto* st = static_cast<ConnState*>(userdata);
    if (st->channel != nullptr) return nullptr;
    st->channel = ssh_channel_new(session);
    if (!st->channel) return nullptr;
    // Install channel callbacks right away: the client may send the subsystem
    // request in the same packet burst as the channel-open request, so waiting
    // for the auth loop to observe the new channel would miss it.
    st->channel_cb.userdata = st;
    st->channel_cb.channel_data_function = &Impl::cbChannelData;
    st->channel_cb.channel_eof_function = &Impl::cbChannelEof;
    st->channel_cb.channel_close_function = &Impl::cbChannelClose;
    st->channel_cb.channel_subsystem_request_function = &Impl::cbSubsystem;
    ssh_callbacks_init(&st->channel_cb);
    st->channel_callbacks_set = ssh_set_channel_callbacks(st->channel, &st->channel_cb) == SSH_OK;
    return st->channel;
}

int SftpServer::Impl::cbSubsystem(ssh_session, ssh_channel, const char* subsystem, void* userdata) {
    auto* st = static_cast<ConnState*>(userdata);
    if (!st->authenticated || st->sftp_active) return 1;
    if (!subsystem || std::strcmp(subsystem, "sftp") != 0) {
        st->self->log("Rejected subsystem request from " + st->conn->peer + ": " +
                      sanitizeForLog(subsystem ? subsystem : "(null)"));
        return 1;
    }
    st->sftp_active = true;
    const std::string peer = st->conn->peer;
    auto logFn = [self = st->self, peer](const std::string& message) {
        self->log("[" + peer + "] " + message);
    };
    st->sftp = std::make_unique<SftpProtocol>(st->channel, st->fs, std::move(logFn));
    st->self->log("SFTP session started for user '" + sanitizeForLog(st->options->username) +
                  "' from " + peer);
    return 0;
}

int SftpServer::Impl::cbChannelData(ssh_session, ssh_channel, void* data, uint32_t len,
                                    int is_stderr, void* userdata) {
    auto* st = static_cast<ConnState*>(userdata);
    if (!data || len == 0) return 0;
    if (is_stderr) return static_cast<int>(len);
    if (st->inbuf.size() + len > kMaxBufferedInput) {
        st->protocol_error = true;
        return static_cast<int>(len);
    }
    const auto* bytes = static_cast<const uint8_t*>(data);
    st->inbuf.insert(st->inbuf.end(), bytes, bytes + len);
    return static_cast<int>(len);
}

void SftpServer::Impl::cbChannelEof(ssh_session, ssh_channel, void* userdata) {
    static_cast<ConnState*>(userdata)->eof = true;
}

void SftpServer::Impl::cbChannelClose(ssh_session, ssh_channel, void* userdata) {
    static_cast<ConnState*>(userdata)->closed = true;
}

void SftpServer::Impl::reapFinished() {
    std::vector<std::shared_ptr<Connection>> finished;
    {
        std::lock_guard<std::mutex> lk(conn_mu_);
        for (auto it = conns_.begin(); it != conns_.end();) {
            if ((*it)->done.load(std::memory_order_acquire)) {
                finished.push_back(*it);
                it = conns_.erase(it);
            } else {
                ++it;
            }
        }
    }
    for (auto& c : finished) {
        if (c->thread.joinable()) c->thread.join();
    }
}

void SftpServer::Impl::acceptLoop() {
    while (!stop_requested_.load(std::memory_order_acquire)) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(listen_socket_, &rfds);
        timeval tv{};
        tv.tv_sec = 0;
        tv.tv_usec = kSessionPollMs * 1000;
        const int sel = select(0, &rfds, nullptr, nullptr, &tv);
        reapFinished();
        if (stop_requested_.load(std::memory_order_acquire)) break;
        if (sel == SOCKET_ERROR) {
            log("Accept select failed (Windows error " + std::to_string(WSAGetLastError()) + ")");
            Sleep(kSessionPollMs);
            continue;
        }
        if (sel == 0 || !FD_ISSET(listen_socket_, &rfds)) continue;

        sockaddr_in peerAddr{};
        int peerLen = sizeof(peerAddr);
        SOCKET client = accept(listen_socket_, reinterpret_cast<sockaddr*>(&peerAddr), &peerLen);
        if (client == INVALID_SOCKET) {
            if (!stop_requested_.load(std::memory_order_acquire)) {
                log("Accept failed (Windows error " + std::to_string(WSAGetLastError()) + ")");
            }
            continue;
        }
        int nodelay = 1;
        setsockopt(client, IPPROTO_TCP, TCP_NODELAY,
                   reinterpret_cast<const char*>(&nodelay), sizeof(nodelay));
        char ip[INET_ADDRSTRLEN] = {0};
        inet_ntop(AF_INET, &peerAddr.sin_addr, ip, sizeof(ip));
        const std::string peer = std::string(ip) + ":" + std::to_string(ntohs(peerAddr.sin_port));
        handleAccepted(client, peer);
    }
}

void SftpServer::Impl::handleAccepted(SOCKET client, const std::string& peer) {
    ssh_session session = ssh_new();
    if (!session) {
        closesocket(client);
        log("Failed to allocate SSH session for " + peer);
        return;
    }
    if (ssh_bind_accept_fd(bind_, session, client) != SSH_OK) {
        const std::string err = ssh_get_error(bind_);
        const socket_t owned = ssh_get_fd(session);
        if (owned == SSH_INVALID_SOCKET) closesocket(client);
        ssh_free(session);
        log("Failed to accept connection from " + peer + ": " + sanitizeForLog(err));
        return;
    }

    auto conn = std::make_shared<Connection>();
    conn->session = session;
    conn->fd = client;
    conn->peer = peer;
    {
        std::lock_guard<std::mutex> lk(conn_mu_);
        conns_.push_back(conn);
    }
    log("Connection from " + peer);
    try {
        conn->thread = std::thread([this, conn] { connectionMain(conn); });
    } catch (const std::exception& e) {
        {
            std::lock_guard<std::mutex> lk(conn_mu_);
            conns_.erase(std::remove(conns_.begin(), conns_.end(), conn), conns_.end());
        }
        ssh_disconnect(session);
        ssh_free(session);
        log("Failed to start connection thread for " + peer + ": " + e.what());
    }
}

void SftpServer::Impl::connectionMain(const std::shared_ptr<Connection>& conn) {
    ConnState st;
    st.self = this;
    st.conn = conn;
    st.options = options_;
    st.fs = fs_;
    st.session = conn->session;

    ssh_server_callbacks_struct serverCb{};
    serverCb.userdata = &st;
    serverCb.auth_password_function = &Impl::cbAuthPassword;
    serverCb.channel_open_request_session_function = &Impl::cbChannelOpen;
    ssh_callbacks_init(&serverCb);
    ssh_set_server_callbacks(st.session, &serverCb);
    ssh_set_auth_methods(st.session, SSH_AUTH_METHOD_PASSWORD);

    ssh_event event = nullptr;
    bool sessionReady = false;

    if (ssh_handle_key_exchange(st.session) == SSH_OK) {
        event = ssh_event_new();
        if (event && ssh_event_add_session(event, st.session) == SSH_OK) {
            const auto deadline = std::chrono::steady_clock::now() +
                                  std::chrono::seconds(kAuthTimeoutSeconds);
            while (!st.authenticated || st.channel == nullptr) {
                if (stop_requested_.load(std::memory_order_acquire) ||
                    st.eof || st.closed || st.protocol_error) {
                    break;
                }
                if (st.auth_attempts >= kMaxAuthAttempts) {
                    log("Too many failed authentication attempts from " + conn->peer);
                    break;
                }
                if (std::chrono::steady_clock::now() >= deadline) {
                    log("Authentication timed out for " + conn->peer);
                    break;
                }
                if (ssh_event_dopoll(event, kAuthPollMs) == SSH_ERROR) break;
            }
            if (st.authenticated && st.channel != nullptr &&
                st.channel_callbacks_set &&
                !stop_requested_.load(std::memory_order_acquire) && !st.closed) {
                sessionReady = true;
            }
        }
    } else if (!stop_requested_.load(std::memory_order_acquire)) {
        log("Handshake failed from " + conn->peer + ": " + sanitizeForLog(ssh_get_error(st.session)));
    }

    if (sessionReady) {
        while (!stop_requested_.load(std::memory_order_acquire) && !st.closed &&
               ssh_channel_is_open(st.channel) && !ssh_channel_is_eof(st.channel)) {
            if (ssh_event_dopoll(event, kSessionPollMs) == SSH_ERROR) break;
            if (st.protocol_error) {
                log("[" + conn->peer + "] Protocol error: too much buffered data");
                break;
            }
            if (st.sftp && !st.inbuf.empty()) {
                if (!st.sftp->consume(st.inbuf)) break;
            }
        }
    }

    // Mark the connection as finished before cleanup so stop() never shuts
    // down an fd that is already being closed by this thread.
    {
        std::lock_guard<std::mutex> lk(conn_mu_);
        conn->done.store(true, std::memory_order_release);
    }

    st.sftp.reset();
    if (event) ssh_event_free(event);
    if (st.channel_callbacks_set && st.channel) {
        ssh_remove_channel_callbacks(st.channel, &st.channel_cb);
    }
    if (st.channel) {
        if (ssh_channel_is_open(st.channel)) {
            ssh_channel_send_eof(st.channel);
            ssh_channel_close(st.channel);
        }
    }
    ssh_disconnect(st.session);
    ssh_free(st.session);
    conn->session = nullptr;
    log("Disconnected from " + conn->peer);
}

bool SftpServer::Impl::start(const ServerOptions& options, std::string& error) {
    std::lock_guard<std::mutex> lk(lifecycle_mu_);
    error.clear();
    if (running_.load() || accept_thread_.joinable()) {
        error = "Server is already running.";
        return false;
    }
    if (trimCopy(options.username).empty()) {
        error = "Username is empty.";
        log("Start failed: " + error);
        return false;
    }
    if (options.password.empty()) {
        error = "Password is empty.";
        log("Start failed: " + error);
        return false;
    }
    std::string initErr;
    if (!ensureNetworkReady(initErr)) {
        error = initErr;
        log("Start failed: " + error);
        return false;
    }

    auto fs = std::make_shared<SandboxFs>();
    std::string fsErr;
    if (!fs->init(options.root_directory, fsErr)) {
        error = fsErr;
        log("Start failed: " + error);
        return false;
    }

    ssh_key key = nullptr;
    bool created = false;
    std::string keyErr;
    if (!loadOrCreateHostKey(options.host_key_path, key, created, keyErr)) {
        error = keyErr;
        log("Start failed: " + error);
        return false;
    }
    log((created ? "Generated new host key: " : "Loaded host key: ") +
        wideToUtf8(options.host_key_path));

    ssh_bind sshBind = ssh_bind_new();
    if (!sshBind) {
        ssh_key_free(key);
        error = "Failed to allocate SSH server.";
        log("Start failed: " + error);
        return false;
    }
    if (ssh_bind_options_set(sshBind, SSH_BIND_OPTIONS_IMPORT_KEY, key) != SSH_OK) {
        const std::string e = ssh_get_error(sshBind);
        ssh_key_free(key);
        ssh_bind_free(sshBind);
        error = "Failed to configure the host key: " + e;
        log("Start failed: " + error);
        return false;
    }
    key = nullptr; // owned by ssh_bind now

    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) {
        const int e = WSAGetLastError();
        ssh_bind_free(sshBind);
        error = "Cannot create server socket (Windows error " + std::to_string(e) + ").";
        log("Start failed: " + error);
        return false;
    }
    BOOL exclusive = TRUE;
    setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE,
               reinterpret_cast<const char*>(&exclusive), sizeof(exclusive));

    const std::string bindAddr = options.bind_address.empty() ? "0.0.0.0" : options.bind_address;
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(options.port);
    if (inet_pton(AF_INET, bindAddr.c_str(), &addr.sin_addr) != 1) {
        closesocket(s);
        ssh_bind_free(sshBind);
        error = "Invalid bind address.";
        log("Start failed: " + error);
        return false;
    }
    if (::bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR) {
        const int e = WSAGetLastError();
        closesocket(s);
        ssh_bind_free(sshBind);
        error = "Cannot listen on " + bindAddr + ":" + std::to_string(options.port) +
                " (the port may already be in use; Windows error " + std::to_string(e) + ").";
        log("Start failed: " + error);
        return false;
    }
    uint16_t actualPort = options.port;
    if (actualPort == 0) {
        sockaddr_in bound{};
        int boundLen = sizeof(bound);
        if (getsockname(s, reinterpret_cast<sockaddr*>(&bound), &boundLen) == 0) {
            actualPort = ntohs(bound.sin_port);
        }
    }
    if (listen(s, SOMAXCONN) == SOCKET_ERROR) {
        const int e = WSAGetLastError();
        closesocket(s);
        ssh_bind_free(sshBind);
        error = "Cannot listen on port " + std::to_string(actualPort) +
                " (Windows error " + std::to_string(e) + ").";
        log("Start failed: " + error);
        return false;
    }

    options_ = std::make_shared<ServerOptions>(options);
    fs_ = fs;
    bind_ = sshBind;
    listen_socket_ = s;
    port_.store(actualPort);
    stop_requested_.store(false, std::memory_order_release);
    {
        std::lock_guard<std::mutex> connLock(conn_mu_);
        conns_.clear();
    }
    running_.store(true, std::memory_order_release);
    try {
        accept_thread_ = std::thread([this] { acceptLoop(); });
    } catch (const std::exception& e) {
        running_.store(false, std::memory_order_release);
        closesocket(listen_socket_);
        listen_socket_ = INVALID_SOCKET;
        ssh_bind_free(bind_);
        bind_ = nullptr;
        fs_.reset();
        options_.reset();
        port_.store(0);
        error = std::string("Cannot start server thread: ") + e.what();
        log("Start failed: " + error);
        return false;
    }

    log("Server listening on " + bindAddr + ":" + std::to_string(actualPort) +
        " (user: " + sanitizeForLog(options.username) + ")");
    log("Root directory: " + displayFsPath(fs->root()));
    return true;
}

void SftpServer::Impl::stop() {
    std::lock_guard<std::mutex> lk(lifecycle_mu_);
    if (!running_.load(std::memory_order_acquire) && !accept_thread_.joinable() &&
        listen_socket_ == INVALID_SOCKET) {
        return;
    }
    log("Stopping server...");
    stop_requested_.store(true, std::memory_order_release);
    if (accept_thread_.joinable()) accept_thread_.join();

    std::vector<std::shared_ptr<Connection>> snapshot;
    {
        std::lock_guard<std::mutex> connLock(conn_mu_);
        snapshot = conns_;
        for (auto& c : snapshot) {
            if (!c->done.load(std::memory_order_acquire) && c->fd != INVALID_SOCKET) {
                shutdown(c->fd, SD_BOTH);
            }
        }
    }
    for (auto& c : snapshot) {
        if (c->thread.joinable()) c->thread.join();
    }
    {
        std::lock_guard<std::mutex> connLock(conn_mu_);
        conns_.clear();
    }
    if (listen_socket_ != INVALID_SOCKET) {
        closesocket(listen_socket_);
        listen_socket_ = INVALID_SOCKET;
    }
    if (bind_) {
        ssh_bind_free(bind_);
        bind_ = nullptr;
    }
    fs_.reset();
    options_.reset();
    port_.store(0);
    running_.store(false, std::memory_order_release);
    log("Server stopped.");
}

SftpServer::SftpServer(LogCallback logger) : impl_(std::make_unique<Impl>(std::move(logger))) {}
SftpServer::~SftpServer() = default;

bool SftpServer::start(const ServerOptions& options, std::string& error) {
    return impl_->start(options, error);
}

void SftpServer::stop() {
    impl_->stop();
}

bool SftpServer::isRunning() const {
    return impl_->running_.load(std::memory_order_acquire);
}

uint16_t SftpServer::port() const {
    return impl_->port_.load(std::memory_order_acquire);
}

} // namespace fs
