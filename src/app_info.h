#pragma once

namespace fs {

inline constexpr const char* kAppName = "FeatherSFTPd";
inline constexpr const char* kAppVersion = "1.0";
inline constexpr const char* kAppRepoUrl = "https://github.com/zhxai/FeatherSFTPd";
inline constexpr const char* kAppCopyright = "(c) 2027, H. Zhan, https://github.com/zhxai/FeatherSFTPd";
inline constexpr const char* kConfigFileName = "feathersftpd.ini";
inline constexpr const char* kHostKeyFileName = "feathersftpd_host_ed25519_key";
inline constexpr const char* kLangDirName = "data/lang";
inline constexpr uint16_t kDefaultSftpPort = 2222;
inline constexpr const char* kDefaultUsername = "sftp_user";

} // namespace fs
