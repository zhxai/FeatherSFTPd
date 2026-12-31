#include "hostkey.h"

#include "fileio.h"
#include "util.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace fs {

bool loadOrCreateHostKey(const std::wstring& path, ssh_key& outKey, bool& created, std::string& error) {
    outKey = nullptr;
    created = false;
    error.clear();

    const DWORD attrs = GetFileAttributesW(path.c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES) {
        std::string pem;
        DWORD readErr = 0;
        if (!readFileBytes(path, pem, &readErr)) {
            error = "Cannot read host key file (Windows error " + std::to_string(readErr) + ").";
            return false;
        }
        ssh_key key = nullptr;
        const int rc = ssh_pki_import_privkey_base64(pem.c_str(), nullptr, nullptr, nullptr, &key);
        if (rc != SSH_OK || key == nullptr) {
            error = "The host key file is invalid or unreadable.";
            return false;
        }
        if (ssh_key_type(key) != SSH_KEYTYPE_ED25519) {
            ssh_key_free(key);
            error = "The host key file is not an Ed25519 private key.";
            return false;
        }
        outKey = key;
        return true;
    }

    const DWORD missingErr = GetLastError();
    if (missingErr != ERROR_FILE_NOT_FOUND && missingErr != ERROR_PATH_NOT_FOUND) {
        error = "Cannot access the host key file (Windows error " + std::to_string(missingErr) + ").";
        return false;
    }

    ssh_key key = nullptr;
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
    const int genRc = ssh_pki_generate(SSH_KEYTYPE_ED25519, 0, &key);
#pragma GCC diagnostic pop
    if (genRc != SSH_OK || key == nullptr) {
        error = "Failed to generate an Ed25519 host key.";
        return false;
    }

    char* b64 = nullptr;
    const int expRc = ssh_pki_export_privkey_base64(key, nullptr, nullptr, nullptr, &b64);
    if (expRc != SSH_OK || b64 == nullptr) {
        if (b64) ssh_string_free_char(b64);
        ssh_key_free(key);
        error = "Failed to export the generated host key.";
        return false;
    }
    std::string pem(b64);
    ssh_string_free_char(b64);
    if (pem.empty() || pem.back() != '\n') pem.push_back('\n');

    DWORD writeErr = 0;
    if (!writeFileBytesAtomic(path, pem, &writeErr)) {
        ssh_key_free(key);
        error = "Cannot write the host key file (Windows error " + std::to_string(writeErr) + ").";
        return false;
    }
    outKey = key;
    created = true;
    return true;
}

} // namespace fs
