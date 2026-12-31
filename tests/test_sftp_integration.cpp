#include "config.h"
#include "fileio.h"
#include "platform.h"
#include "sftp_filesystem.h"
#include "server.h"

#include <libssh/libssh.h>
#include <libssh/sftp.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

using namespace fs;

static int g_failed = 0;
static int g_checks = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        ++g_checks;                                                              \
        if (!(cond)) {                                                           \
            ++g_failed;                                                          \
            std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << ": " #cond   \
                      << std::endl;                                              \
        }                                                                        \
    } while (0)

static std::wstring makeDir(const std::wstring& leaf) {
    const auto now = std::chrono::high_resolution_clock::now().time_since_epoch().count();
    wchar_t buf[MAX_PATH + 1];
    const DWORD n = GetTempPathW(MAX_PATH, buf);
    std::wstring base(buf, n);
    if (!base.empty() && base.back() == L'\\') base.pop_back();
    std::wstring full = base + L"\\feathersftp_it_" + leaf + L"_" + std::to_wstring(now);
    CreateDirectoryW(full.c_str(), nullptr);
    return full;
}

static bool connectClient(ssh_session& session, uint16_t port, const char* user,
                          const char* password, bool expectSuccess) {
    session = ssh_new();
    if (!session) return false;
    int portInt = port;
    long timeout = 10;
    ssh_options_set(session, SSH_OPTIONS_HOST, "127.0.0.1");
    ssh_options_set(session, SSH_OPTIONS_PORT, &portInt);
    ssh_options_set(session, SSH_OPTIONS_USER, user);
    ssh_options_set(session, SSH_OPTIONS_TIMEOUT, &timeout);
    if (ssh_connect(session) != SSH_OK) {
        std::cerr << "connect failed: " << ssh_get_error(session) << std::endl;
        ssh_free(session);
        session = nullptr;
        return false;
    }
    const int rc = ssh_userauth_password(session, nullptr, password);
    if (expectSuccess) {
        if (rc != SSH_AUTH_SUCCESS) {
            std::cerr << "auth failed: " << ssh_get_error(session) << std::endl;
            ssh_disconnect(session);
            ssh_free(session);
            session = nullptr;
            return false;
        }
    } else {
        if (rc != SSH_AUTH_DENIED) {
            std::cerr << "unexpected auth rc for bad password: " << rc << std::endl;
            ssh_disconnect(session);
            ssh_free(session);
            session = nullptr;
            return false;
        }
    }
    return true;
}

static sftp_session openSftp(ssh_session session) {
    ssh_channel channel = ssh_channel_new(session);
    if (!channel) return nullptr;
    if (ssh_channel_open_session(channel) != SSH_OK) {
        ssh_channel_free(channel);
        return nullptr;
    }
    if (ssh_channel_request_sftp(channel) != SSH_OK) {
        std::cerr << "subsystem request failed: " << ssh_get_error(session) << std::endl;
        ssh_channel_close(channel);
        ssh_channel_free(channel);
        return nullptr;
    }
    sftp_session sftp = sftp_new_channel(session, channel);
    if (!sftp) {
        ssh_channel_close(channel);
        ssh_channel_free(channel);
        return nullptr;
    }
    if (sftp_init(sftp) != SSH_OK) {
        std::cerr << "sftp_init failed: " << ssh_get_error(session) << std::endl;
        sftp_free(sftp);
        ssh_channel_close(channel);
        ssh_channel_free(channel);
        return nullptr;
    }
    return sftp;
}

static void closeSftp(ssh_session session, sftp_session sftp) {
    if (sftp) {
        // sftp_free frees the associated channel? libssh keeps channel owned by session here.
        sftp_free(sftp);
    }
    if (session) {
        ssh_disconnect(session);
        ssh_free(session);
    }
}

int main() {
    CHECK(ssh_init() == 0);
    const std::wstring base = makeDir(L"root");
    const std::wstring rootDir = base + L"\\share";
    const std::wstring outsideDir = base + L"\\outside";
    CreateDirectoryW(rootDir.c_str(), nullptr);
    CreateDirectoryW(outsideDir.c_str(), nullptr);
    const std::wstring keyPath = base + L"\\host_key";

    std::mutex logMu;
    std::vector<std::string> logs;
    SftpServer server([&](const std::string& line) {
        std::lock_guard<std::mutex> lk(logMu);
        logs.push_back(line);
        std::cout << "[server] " << line << std::endl;
    });

    ServerOptions opts;
    opts.username = "sftp_user";
    opts.password = "TestPass99";
    opts.root_directory = wideToUtf8(rootDir);
    opts.host_key_path = keyPath;
    opts.bind_address = "127.0.0.1";
    opts.port = 0;
    std::string err;
    CHECK(server.start(opts, err));
    if (!err.empty()) std::cerr << "start error: " << err << std::endl;
    const uint16_t port = server.port();
    CHECK(port != 0);
    CHECK(server.isRunning());
    std::cout << "server listening on port " << port << std::endl;

    // 1. bad password, then good password on a new connection.
    {
        ssh_session s = nullptr;
        CHECK(connectClient(s, port, "sftp_user", "wrong-password", false));
        if (s) {
            ssh_disconnect(s);
            ssh_free(s);
        }
        ssh_session s2 = nullptr;
        CHECK(connectClient(s2, port, "sftp_user", "TestPass99", true));
        if (s2) {
            ssh_disconnect(s2);
            ssh_free(s2);
        }
    }

    // 2. full SFTP session.
    {
        ssh_session session = nullptr;
        CHECK(connectClient(session, port, "sftp_user", "TestPass99", true));
        sftp_session sftp = session ? openSftp(session) : nullptr;
        CHECK(sftp != nullptr);
        if (sftp) {
            sftp_attributes rootAttrs = sftp_stat(sftp, "/");
            CHECK(rootAttrs != nullptr);
            if (rootAttrs) {
                CHECK(rootAttrs->type == SSH_FILEXFER_TYPE_DIRECTORY);
                sftp_attributes_free(rootAttrs);
            }

            // upload a ~150 KB binary payload in chunks to exercise read/write loops
            std::string payload;
            payload.reserve(150000);
            for (int i = 0; i < 150000; ++i) payload.push_back(static_cast<char>((i * 31 + 7) & 0xff));
            sftp_file wf = sftp_open(sftp, "/big.bin", O_WRONLY | O_CREAT | O_TRUNC, 0644);
            CHECK(wf != nullptr);
            if (wf) {
                size_t off = 0;
                bool ok = true;
                while (off < payload.size()) {
                    const size_t chunk = std::min<size_t>(payload.size() - off, 32768);
                    const ssize_t n = sftp_write(wf, payload.data() + off, chunk);
                    if (n <= 0) {
                        ok = false;
                        std::cerr << "sftp_write failed: " << n << std::endl;
                        break;
                    }
                    off += static_cast<size_t>(n);
                }
                CHECK(ok && off == payload.size());
                CHECK(sftp_close(wf) == SSH_OK);
            }

            // read back
            sftp_file rf = sftp_open(sftp, "/big.bin", O_RDONLY, 0);
            CHECK(rf != nullptr);
            if (rf) {
                std::string got;
                char buf[8192];
                for (;;) {
                    const ssize_t n = sftp_read(rf, buf, sizeof(buf));
                    if (n > 0) got.append(buf, static_cast<size_t>(n));
                    else if (n == 0) break;
                    else {
                        std::cerr << "sftp_read failed: " << n << std::endl;
                        break;
                    }
                }
                CHECK(got == payload);
                sftp_close(rf);
            }

            // mkdir + unicode file + rename + listing
            CHECK(sftp_mkdir(sftp, "/目录", 0755) == SSH_OK);
            sftp_file uf = sftp_open(sftp, "/目录/中文文件.txt", O_WRONLY | O_CREAT | O_TRUNC, 0644);
            CHECK(uf != nullptr);
            if (uf) {
                const std::string text = "hello unicode 内容";
                CHECK(sftp_write(uf, text.data(), text.size()) == static_cast<ssize_t>(text.size()));
                CHECK(sftp_close(uf) == SSH_OK);
            }
            CHECK(sftp_rename(sftp, "/目录/中文文件.txt", "/目录/重命名.txt") == SSH_OK);
            sftp_attributes st = sftp_stat(sftp, "/目录/重命名.txt");
            CHECK(st != nullptr && st->size == std::string("hello unicode 内容").size());
            if (st) sftp_attributes_free(st);

            sftp_dir dir = sftp_opendir(sftp, "/");
            CHECK(dir != nullptr);
            if (dir) {
                int count = 0;
                bool sawBig = false, sawDir = false;
                while (sftp_attributes e = sftp_readdir(sftp, dir)) {
                    ++count;
                    std::string name = e->name ? e->name : "";
                    if (name == "big.bin") sawBig = true;
                    if (name == "目录") sawDir = true;
                    sftp_attributes_free(e);
                }
                CHECK(sawBig);
                CHECK(sawDir);
                CHECK(count >= 2);
                sftp_closedir(dir);
            }

            // traversal clamps to root, stays inside
            sftp_file tf = sftp_open(sftp, "/../outside.txt", O_WRONLY | O_CREAT | O_TRUNC, 0644);
            CHECK(tf != nullptr);
            if (tf) {
                sftp_write(tf, "clamped", 7);
                sftp_close(tf);
            }
            StatInfo localSt;
            SandboxFs localCheck;
            std::string lerr;
            CHECK(localCheck.init(wideToUtf8(rootDir), lerr));
            CHECK(localCheck.statPath(normalizeVirtualPath("/outside.txt"), localSt) == 0);
            CHECK(localCheck.statPath(normalizeVirtualPath("/../outside.txt"), localSt) == 0);

            // drive path and ADS rejected
            sftp_file bad1 = sftp_open(sftp, "C:/Windows/win.ini", O_RDONLY, 0);
            CHECK(bad1 == nullptr);
            if (bad1) sftp_close(bad1);
            sftp_file bad2 = sftp_open(sftp, "/big.bin:stream", O_RDONLY, 0);
            CHECK(bad2 == nullptr);
            if (bad2) sftp_close(bad2);
            sftp_attributes badSt = sftp_stat(sftp, "/big.bin:stream");
            CHECK(badSt == nullptr);
            if (badSt) sftp_attributes_free(badSt);

            // delete via SFTP
            CHECK(sftp_unlink(sftp, "/目录/重命名.txt") == SSH_OK);
            CHECK(sftp_rmdir(sftp, "/目录") == SSH_OK);

            closeSftp(session, sftp);
        } else if (session) {
            ssh_disconnect(session);
            ssh_free(session);
        }
    }

    // 3. stop while a client is connected and idle.
    {
        ssh_session idle = nullptr;
        CHECK(connectClient(idle, port, "sftp_user", "TestPass99", true));
        const auto t0 = std::chrono::steady_clock::now();
        server.stop();
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now() - t0)
                            .count();
        std::cout << "stop with active client took " << ms << " ms" << std::endl;
        CHECK(ms < 5000);
        CHECK(!server.isRunning());
        if (idle) {
            ssh_disconnect(idle);
            ssh_free(idle);
        }
    }

    // 4. restart works and stops cleanly with no clients
    CHECK(server.start(opts, err));
    CHECK(server.isRunning());
    CHECK(server.port() != 0);
    server.stop();
    CHECK(!server.isRunning());

    {
        std::lock_guard<std::mutex> lk(logMu);
        auto contains = [&](const std::string& needle) {
            for (const auto& l : logs) {
                if (l.find(needle) != std::string::npos) return true;
            }
            return false;
        };
        CHECK(contains("Authentication failed"));
        CHECK(contains("Authentication succeeded"));
        CHECK(contains("SFTP session started"));
        CHECK(contains("Uploaded /big.bin"));
        CHECK(contains("Downloaded /big.bin"));
        CHECK(contains("Server stopped."));
        CHECK(contains("Rejected path"));
    }

    CHECK(GetFileAttributesW(keyPath.c_str()) != INVALID_FILE_ATTRIBUTES);
    {
        std::error_code ec;
        std::filesystem::remove_all(std::filesystem::path(base), ec);
    }

    std::cout << g_checks << " checks, " << g_failed << " failed" << std::endl;
    return g_failed == 0 ? 0 : 1;
}
