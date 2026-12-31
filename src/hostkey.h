#pragma once

#include <libssh/libssh.h>

#include <string>

namespace fs {

// Loads an existing Ed25519 host key from path, or generates and saves a new
// one when the file does not exist. On success outKey receives a key owned by
// the caller (free with ssh_key_free or hand it to ssh_bind via IMPORT_KEY).
bool loadOrCreateHostKey(const std::wstring& path, ssh_key& outKey, bool& created, std::string& error);

} // namespace fs
