#include "config.h"
#include "fileio.h"
#include "hostkey.h"
#include "i18n.h"
#include "platform.h"
#include "sftp_filesystem.h"
#include "sftp_path.h"
#include "util.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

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

static std::wstring uniqueTempDir(const wchar_t* name) {
    const auto now = std::chrono::high_resolution_clock::now().time_since_epoch().count();
    wchar_t buf[MAX_PATH + 1];
    const DWORD n = GetTempPathW(MAX_PATH, buf);
    std::wstring base(buf, n);
    if (!base.empty() && base.back() == L'\\') base.pop_back();
    std::wstring full = base + L"\\feathersftp_test_" + name + L"_" + std::to_wstring(now);
    CreateDirectoryW(full.c_str(), nullptr);
    return full;
}

static void deleteTree(const std::wstring& dir) {
    std::error_code ec;
    std::filesystem::remove_all(std::filesystem::path(dir), ec);
}

static void testConfig() {
    const std::string ini =
        "; comment\r\n"
        "[General]\r\n"
        "language = zh\r\n"
        "save_credentials = true\r\n"
        "save_directory = 0\r\n"
        "\r\n"
        "[Credentials]\r\n"
        "username = alice\r\n"
        "password = p@ss = word  \r\n"
        "\r\n"
        "[Server]\r\n"
        "directory = C:\\Share\\中文\r\n";
    const auto kv = parseIniText(ini);
    CHECK(kv.at("general.language") == "zh");
    CHECK(kv.at("general.save_credentials") == "true");
    CHECK(kv.at("credentials.username") == "alice");
    CHECK(kv.at("credentials.password") == "p@ss = word");
    CHECK(kv.at("server.directory") == "C:\\Share\\中文");

    AppConfig cfg;
    cfg.language = "de";
    cfg.save_credentials = false;
    cfg.save_directory = false;
    cfg.directory = "C:\\should_not_save_dir";
    const std::string text = renderConfigIni(cfg);
    CHECK(text.find("should_not_save") == std::string::npos);
    CHECK(text.find("language=de") != std::string::npos || text.find("language = de") != std::string::npos);
    const auto emptyKv = parseIniText(text);
    CHECK(emptyKv.at("credentials.username").empty());
    CHECK(emptyKv.at("credentials.password").empty());

    const std::wstring dir = uniqueTempDir(L"config");
    const std::wstring path = dir + L"\\feathersftpd.ini";
    cfg.save_credentials = true;
    cfg.saved_users = { SavedUser{ "alice", "secret123" }, SavedUser{ "bob", "p@ss = word" } };
    cfg.selected_saved_user = "bob";
    cfg.save_directory = true;
    cfg.directory = "C:\\Share";
    unsigned long err = 0;
    CHECK(saveConfigFile(path, cfg, &err));
    CHECK(err == 0);
    AppConfig loaded = loadConfigFile(path);
    CHECK(loaded.language == "de");
    CHECK(loaded.save_credentials);
    CHECK(loaded.saved_users.size() == 2);
    CHECK(loaded.saved_users[0].username == "alice");
    CHECK(loaded.saved_users[0].password == "secret123");
    CHECK(loaded.saved_users[1].username == "bob");
    CHECK(loaded.saved_users[1].password == "p@ss = word");
    CHECK(loaded.selected_saved_user == "bob");
    CHECK(loaded.save_directory);
    CHECK(loaded.directory == "C:\\Share");

    cfg.save_credentials = false;
    cfg.save_directory = false;
    cfg.remembered_directories = { "C:\\Share", "D:\\项目\\传输" };
    CHECK(saveConfigFile(path, cfg, &err));
    loaded = loadConfigFile(path);
    CHECK(!loaded.save_credentials);
    CHECK(loaded.saved_users.size() == 2);
    CHECK(loaded.saved_users[0].username == "alice");
    CHECK(loaded.selected_saved_user == "bob");
    CHECK(!loaded.save_directory);
    CHECK(loaded.directory.empty());
    CHECK(loaded.remembered_directories.size() == 2);
    CHECK(loaded.remembered_directories[0] == "C:\\Share");
    CHECK(loaded.remembered_directories[1] == "D:\\项目\\传输");
    const auto rendered = parseIniText(renderConfigIni(cfg));
    CHECK(rendered.at("credentials.username").empty());
    CHECK(rendered.at("credentials.password").empty());
    CHECK(rendered.at("credentials.saved_username_1") == "alice");
    CHECK(rendered.at("credentials.saved_password_1") == "secret123");
    CHECK(rendered.at("credentials.saved_username_2") == "bob");

    // Legacy single-credential INI continues to load as one saved user.
    {
        const std::wstring legacyPath = dir + L"\\legacy.ini";
        writeFileBytesAtomic(legacyPath,
            "\r\n[general]\r\nsave_credentials=true\r\n\r\n"
            "[credentials]\r\nusername=olduser\r\npassword=oldpass\r\n");
        AppConfig legacy = loadConfigFile(legacyPath);
        CHECK(legacy.save_credentials);
        CHECK(legacy.saved_users.size() == 1);
        CHECK(legacy.saved_users[0].username == "olduser");
        CHECK(legacy.saved_users[0].password == "oldpass");
        CHECK(legacy.selected_saved_user == "olduser");
    }
    deleteTree(dir);
}

static void testI18n(const std::wstring& langDir) {
    const auto& langs = availableLanguages();
    CHECK(langs.size() == 9);
    for (const auto& lang : langs) {
        Translator t(lang.code);
        CHECK(t.load(lang.code, langDir));
        CHECK(t.language() == lang.code);
        const auto& en = englishStrings();
        for (const auto& kv : en) {
            const char* v = t.tr(kv.first.c_str());
            CHECK(v != nullptr && v[0] != 0);
        }
    }
    Translator bad("ru");
    CHECK(!bad.load("zz", langDir));
    CHECK(bad.language() == "en");
    CHECK(std::string(bad.tr("start_server")) == "Start Server");
    CHECK(normalizeLanguageCode("ZH") == "zh");
    CHECK(normalizeLanguageCode("unknown") == "en");
}

static void testPaths() {
    {
        auto vp = normalizeVirtualPath("/");
        CHECK(vp.ok && vp.parts.empty() && vp.utf8() == "/");
    }
    {
        auto vp = normalizeVirtualPath("/a//b/./c/../d");
        CHECK(vp.ok);
        CHECK((vp.parts == std::vector<std::wstring>{L"a", L"b", L"d"}));
        CHECK(vp.utf8() == "/a/b/d");
    }
    {
        auto vp = normalizeVirtualPath("../../../etc/passwd");
        CHECK(vp.ok);
        CHECK((vp.parts == std::vector<std::wstring>{L"etc", L"passwd"}));
    }
    {
        auto vp = normalizeVirtualPath("C:\\Windows\\System32");
        CHECK(!vp.ok);
    }
    {
        auto vp = normalizeVirtualPath("/file.txt:ads");
        CHECK(!vp.ok);
    }
    {
        auto vp = normalizeVirtualPath("/CON");
        CHECK(!vp.ok);
        CHECK(!normalizeVirtualPath("/con.txt").ok);
        CHECK(!normalizeVirtualPath("/lpt1.log").ok);
        CHECK(normalizeVirtualPath("/console.txt").ok);
    }
    {
        auto vp = normalizeVirtualPath("/trailing.");
        CHECK(!vp.ok);
        CHECK(!normalizeVirtualPath("/trailing ").ok);
    }
    {
        auto vp = normalizeVirtualPath("/中文/файл/日本語.txt");
        CHECK(vp.ok);
        CHECK((vp.parts == std::vector<std::wstring>{L"中文", L"файл", L"日本語.txt"}));
    }
    CHECK(!normalizeVirtualPath(std::string("\xff\xfe", 2)).ok);
    CHECK(!normalizeVirtualPath("/bad\x01name").ok);
}

static void testSandboxFs() {
    const std::wstring dir = uniqueTempDir(L"sandbox");
    const std::wstring share = dir + L"\\share";
    const std::wstring outside = dir + L"\\outside";
    CreateDirectoryW(share.c_str(), nullptr);
    CreateDirectoryW(outside.c_str(), nullptr);
    {
        std::string data = "hello outside";
        writeFileBytesAtomic(outside + L"\\secret.txt", data);
    }

    SandboxFs sfs;
    std::string err;
    const std::wstring shareW = share;
    CHECK(sfs.init(wideToUtf8(shareW), err));
    if (err.empty()) {
        CHECK(sfs.root().rfind(L"\\\\?\\", 0) == 0);
    } else {
        std::cerr << "init error: " << err << std::endl;
    }

    // create file and directory
    FileHandle fh;
    auto vp = normalizeVirtualPath("/hello.txt");
    DWORD rc = sfs.openFile(vp, 0x0002 | 0x0008 | 0x0010, fh); // WRITE|CREAT|TRUNC
    CHECK(rc == 0);
    const char* text = "hello world";
    if (rc == 0) {
        CHECK(sfs.writeFile(fh, 0, reinterpret_cast<const uint8_t*>(text), 11) == 0);
        sfs.closeHandle(fh);
    }
    StatInfo st;
    CHECK(sfs.statPath(vp, st) == 0);
    CHECK(st.exists && !st.is_dir && st.size == 11);
    CHECK((st.mode & 0777) == 0644);

    auto mv = normalizeVirtualPath("/sub");
    CHECK(sfs.makeDirectory(mv) == 0);
    CHECK(sfs.statPath(mv, st) == 0 && st.is_dir);
    auto fv = normalizeVirtualPath("/sub/中文.txt");
    FileHandle fh2;
    rc = sfs.openFile(fv, 0x0002 | 0x0008 | 0x0010, fh2);
    CHECK(rc == 0);
    if (rc == 0) {
        const std::string utf8 = "内容";
        CHECK(sfs.writeFile(fh2, 0, reinterpret_cast<const uint8_t*>(utf8.data()), utf8.size()) == 0);
        sfs.closeHandle(fh2);
    }
    StatInfo st2;
    CHECK(sfs.statPath(fv, st2) == 0 && st2.size == 6);

    // read
    FileHandle rfh;
    rc = sfs.openFile(vp, 0x0001, rfh);
    CHECK(rc == 0);
    if (rc == 0) {
        std::vector<uint8_t> buf;
        bool eof = false;
        CHECK(sfs.readFile(rfh, 0, 100, buf, eof) == 0);
        CHECK(std::string(buf.begin(), buf.end()) == "hello world");
        CHECK(!eof);
        CHECK(sfs.readFile(rfh, 11, 100, buf, eof) == 0);
        CHECK(buf.empty() && eof);
        sfs.closeHandle(rfh);
    }

    // directory listing
    FileHandle dfh;
    rc = sfs.openDirectory(normalizeVirtualPath("/sub"), dfh);
    CHECK(rc == 0);
    if (rc == 0) {
        CHECK(dfh.entries.size() == 1);
        CHECK(dfh.entries[0].name == L"中文.txt");
        sfs.closeHandle(dfh);
    }
    FileHandle rootfh;
    rc = sfs.openDirectory(normalizeVirtualPath("/"), rootfh);
    CHECK(rc == 0);
    if (rc == 0) {
        CHECK(rootfh.entries.size() == 2);
        sfs.closeHandle(rootfh);
    }

    // rename
    CHECK(sfs.renamePath(fv, normalizeVirtualPath("/sub/renamed.txt")) == 0);
    CHECK(sfs.statPath(fv, st2) != 0);
    StatInfo st3;
    CHECK(sfs.statPath(normalizeVirtualPath("/sub/renamed.txt"), st3) == 0);

    // delete
    CHECK(sfs.removeFile(normalizeVirtualPath("/sub/renamed.txt")) == 0);
    CHECK(sfs.removeDirectory(normalizeVirtualPath("/sub")) == 0);
    CHECK(sfs.removeFile(vp) == 0);

    // symlink escape attempt (requires privilege; skip if creation fails)
    if (CreateSymbolicLinkW((outside + L"\\link").c_str(), (outside).c_str(), SYMBOLIC_LINK_FLAG_DIRECTORY)) {
        // nothing
    }

    // junction-like reparse point inside share pointing outside via directory symlink:
    const std::wstring linkPath = share + L"\\escape";
    BOOL created = FALSE;
    if (CreateSymbolicLinkW(linkPath.c_str(), outside.c_str(),
                            SYMBOLIC_LINK_FLAG_DIRECTORY | 0x2 /* ALLOW_UNPRIVILEGED_CREATE */)) {
        created = TRUE;
    }
    if (created) {
        FileHandle h;
        CHECK(sfs.openFile(normalizeVirtualPath("/escape/secret.txt"), 0x1, h) == ERROR_ACCESS_DENIED);
        CHECK(sfs.openDirectory(normalizeVirtualPath("/escape"), h) == ERROR_ACCESS_DENIED);
        CHECK(sfs.statPath(normalizeVirtualPath("/escape/secret.txt"), st) == ERROR_ACCESS_DENIED);
        FileHandle rootEntries;
        CHECK(sfs.openDirectory(normalizeVirtualPath("/"), rootEntries) == 0);
        bool sawEscape = false;
        for (const auto& e : rootEntries.entries) {
            if (e.name == L"escape") sawEscape = true;
        }
        CHECK(!sawEscape);
        if (rootEntries.handle != INVALID_HANDLE_VALUE) sfs.closeHandle(rootEntries);
        RemoveDirectoryW(linkPath.c_str());
    } else {
        std::cout << "note: symlink test skipped (no privilege)" << std::endl;
    }

    // disk free
    uint64_t total = 0, freeB = 0;
    CHECK(sfs.diskFree(normalizeVirtualPath("/"), total, freeB) == 0);
    CHECK(total > 0 && freeB <= total);

    deleteTree(dir);
}

static void testHostKey() {
    const std::wstring dir = uniqueTempDir(L"hostkey");
    const std::wstring keyPath = dir + L"\\host_key";
    ssh_key key = nullptr;
    bool created = false;
    std::string err;
    CHECK(ssh_init() == 0);
    CHECK(loadOrCreateHostKey(keyPath, key, created, err));
    CHECK(created);
    if (key) {
        CHECK(ssh_key_type(key) == SSH_KEYTYPE_ED25519);
        ssh_key_free(key);
        key = nullptr;
    }
    bool created2 = true;
    CHECK(loadOrCreateHostKey(keyPath, key, created2, err));
    CHECK(!created2);
    if (key) {
        CHECK(ssh_key_type(key) == SSH_KEYTYPE_ED25519);
        ssh_key_free(key);
        key = nullptr;
    }
    deleteTree(dir);
}

static void testRandomPassword() {
    for (size_t len : {size_t(2), size_t(10), size_t(32)}) {
        std::string p = generateRandomPassword(len);
        CHECK(p.size() == len);
        bool hasLetter = false, hasDigit = false, okChars = true;
        for (char c : p) {
            if (c >= 'a' && c <= 'z') hasLetter = true;
            else if (c >= '0' && c <= '9') hasDigit = true;
            else okChars = false;
        }
        CHECK(okChars && hasLetter && hasDigit);
    }
    std::string a = generateRandomPassword(12);
    std::string b = generateRandomPassword(12);
    CHECK(a != b);
}

int main(int argc, char** argv) {
    std::string langDir;
    if (argc > 1) langDir = argv[1];
    else langDir = "data/lang";
    testConfig();
    testI18n(fs::utf8ToWide(langDir));
    testPaths();
    testSandboxFs();
    testHostKey();
    testRandomPassword();
    std::cout << g_checks << " checks, " << g_failed << " failed" << std::endl;
    return g_failed == 0 ? 0 : 1;
}
