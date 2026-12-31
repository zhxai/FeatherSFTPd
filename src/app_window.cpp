#include "app_window.h"

#include "app_info.h"
#include "platform.h"
#include "sftp_path.h"
#include "ui_fonts.h"
#include "util.h"

#include <FL/Fl.H>
#include <FL/Fl_Box.H>
#include <FL/Fl_Browser.H>
#include <FL/Fl_Button.H>
#include <FL/Fl_Check_Button.H>
#include <FL/Fl_Choice.H>
#include <FL/Fl_Hold_Browser.H>
#include <FL/Fl_Input.H>
#include <FL/Fl_Menu_Button.H>
#include <FL/Fl_Native_File_Chooser.H>
#include <FL/Fl_Output.H>
#include <FL/Fl_Round_Button.H>
#include <FL/Fl_Text_Buffer.H>
#include <FL/Fl_Text_Display.H>

#include <algorithm>
#include <cstdio>
#include <functional>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace fs {

namespace {

constexpr int kMaxLogLines = 5000;
constexpr int kKeepLogLines = 4000;

bool isDirectoryW(const std::wstring& path) {
    const DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

std::string defaultRootDirectory() {
    wchar_t buf[32768];
    const DWORD n = GetEnvironmentVariableW(L"USERPROFILE", buf, 32767);
    if (n > 0 && n < 32767) {
        const std::wstring profile(buf, n);
        const std::wstring downloads = joinPath(profile, L"Downloads");
        if (isDirectoryW(downloads)) return wideToUtf8(downloads);
        const std::wstring docs = joinPath(profile, L"Documents");
        if (isDirectoryW(docs)) return wideToUtf8(docs);
        if (isDirectoryW(profile)) return wideToUtf8(profile);
    }
    return wideToUtf8(executableDir());
}

bool hasControlChar(const std::string& s) {
    for (unsigned char c : s) {
        if (c < 0x20 || c == 0x7f) return true;
    }
    return false;
}

bool hasUsernameBadChar(const std::string& s) {
    for (unsigned char c : s) {
        if (c <= 0x20 || c == 0x7f) return true;
    }
    return false;
}

bool pathKeysEqual(const std::string& a, const std::string& b) {
    if (a == b) return true;
    const std::wstring wa = utf8ToWide(a);
    const std::wstring wb = utf8ToWide(b);
    if (wa.empty() || wb.empty()) return false;
    return CompareStringOrdinal(wa.c_str(), static_cast<int>(wa.size()),
                                wb.c_str(), static_cast<int>(wb.size()), TRUE) == CSTR_EQUAL;
}

bool usernamesEqual(const std::string& a, const std::string& b) {
    return toLowerAscii(trimCopy(a)) == toLowerAscii(trimCopy(b));
}

Fl_Box* makeLabel(int x, int y, int w, int h, int size, Fl_Color color, bool bold,
                  Fl_Align align) {
    auto* b = new Fl_Box(x, y, w, h);
    b->box(FL_NO_BOX);
    b->labelfont(bold ? FL_HELVETICA_BOLD : FL_HELVETICA);
    b->labelsize(size);
    b->labelcolor(color);
    b->align(align);
    return b;
}

void centerWindowOn(Fl_Window* child, Fl_Window* parent) {
    int x = 0, y = 0;
    if (parent && parent->shown()) {
        x = parent->x() + (parent->w() - child->w()) / 2;
        y = parent->y() + (parent->h() - child->h()) / 2;
    } else {
        int sx = 0, sy = 0, sw = 0, sh = 0;
        Fl::screen_work_area(sx, sy, sw, sh);
        x = sx + std::max(0, (sw - child->w()) / 2);
        y = sy + std::max(0, (sh - child->h()) / 2);
    }
    child->position(x, y);
}

class AboutDialog : public Fl_Window {
public:
    AboutDialog(Fl_Window* parent, const Translator& tr)
        : Fl_Window(0, 0, 540, 430) {
        copy_label(tr.tr("about_title"));
        set_modal();
        size_range(540, 430, 540, 430);

        const Fl_Align leftTop = static_cast<Fl_Align>(
            FL_ALIGN_LEFT | FL_ALIGN_TOP | FL_ALIGN_INSIDE | FL_ALIGN_WRAP);
        const Fl_Align leftMid = static_cast<Fl_Align>(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);

        auto addLabel = [&](int x, int y, int w, int h, int size, Fl_Color col, bool bold,
                            Fl_Align align, const char* text) {
            auto* b = new Fl_Box(x, y, w, h);
            b->box(FL_NO_BOX);
            b->labelfont(bold ? FL_HELVETICA_BOLD : FL_HELVETICA);
            b->labelsize(size);
            b->labelcolor(col);
            b->align(align);
            b->copy_label(text);
            return b;
        };

        const std::string title = std::string(kAppName) + " " + kAppVersion;
        addLabel(24, 20, 492, 30, 20, FL_FOREGROUND_COLOR, true, leftMid, title.c_str());
        addLabel(24, 54, 492, 36, 12, FL_DARK3, false, leftTop, tr.tr("about_tagline"));

        auto addDivider = [&](int y) {
            auto* line = new Fl_Box(24, y, 492, 2);
            line->box(FL_ENGRAVED_FRAME);
        };
        addDivider(96);

        addLabel(24, 106, 492, 20, 12, FL_FOREGROUND_COLOR, true, leftMid, tr.tr("about_license"));
        addLabel(24, 132, 492, 38, 12, FL_FOREGROUND_COLOR, false, leftTop, tr.tr("about_fltk"));
        addLabel(24, 174, 492, 38, 12, FL_FOREGROUND_COLOR, false, leftTop, tr.tr("about_libssh"));
        addLabel(24, 216, 492, 38, 12, FL_FOREGROUND_COLOR, false, leftTop, tr.tr("about_thirdparty"));
        addDivider(262);

        addLabel(24, 272, 492, 20, 12, FL_FOREGROUND_COLOR, false, leftMid, kAppCopyright);
        addLabel(24, 298, 492, 20, 12, FL_DARK3, false, leftMid, tr.tr("about_developed"));

        auto* ok = new Fl_Button(422, 370, 94, 34, "OK");
        ok->callback([](Fl_Widget*, void* v) { static_cast<AboutDialog*>(v)->hide(); }, this);
        end();
        centerWindowOn(this, parent);
    }

    int handle(int event) override {
        if (event == FL_CLOSE) {
            hide();
            return 1;
        }
        return Fl_Window::handle(event);
    }
};

class ManageDialog : public Fl_Window {
public:
    using UsersFn = std::function<std::vector<std::string>()>;
    using DirsFn = std::function<std::vector<std::string>()>;
    using UserDelFn = std::function<bool(const std::string&)>;
    using DirDelFn = std::function<bool(const std::string&)>;

    ManageDialog(Fl_Window* parent, const Translator& tr,
                 UsersFn users, DirsFn dirs,
                 UserDelFn deleteUser, DirDelFn deleteDir)
        : Fl_Window(0, 0, 560, 320),
          tr_(tr),
          users_(std::move(users)),
          dirs_(std::move(dirs)),
          deleteUser_(std::move(deleteUser)),
          deleteDir_(std::move(deleteDir)) {
        copy_label(tr_.tr("manage_title"));
        set_modal();
        size_range(560, 320, 560, 320);

        const Fl_Align leftMid = static_cast<Fl_Align>(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);

        auto* credsHead = makeLabel(20, 12, 520, 22, 14, FL_FOREGROUND_COLOR, true, leftMid);
        credsHead->copy_label(tr.tr("manage_creds"));

        credsBrowser_ = new Fl_Hold_Browser(20, 38, 420, 46);
        credsBrowser_->textfont(FL_HELVETICA);
        credsBrowser_->textsize(13);
        credsDelete_ = new Fl_Button(452, 38, 88, 28, tr.tr("delete"));
        credsDelete_->callback(cbDeleteCreds, this);

        auto* dirsHead = makeLabel(20, 96, 520, 22, 14, FL_FOREGROUND_COLOR, true, leftMid);
        dirsHead->copy_label(tr.tr("manage_dirs"));

        dirsBrowser_ = new Fl_Hold_Browser(20, 122, 420, 104);
        dirsBrowser_->textfont(FL_HELVETICA);
        dirsBrowser_->textsize(13);
        dirsDelete_ = new Fl_Button(452, 122, 88, 28, tr.tr("delete"));
        dirsDelete_->callback(cbDeleteDir, this);

        errorLabel_ = makeLabel(20, 232, 420, 22, 12, FL_RED, false, leftMid);
        errorLabel_->copy_label(tr.tr("err_save_config"));
        errorLabel_->hide();

        auto* closeButton = new Fl_Button(452, 268, 88, 28, tr.tr("close_button"));
        closeButton->callback([](Fl_Widget*, void* v) { static_cast<ManageDialog*>(v)->hide(); }, this);

        refresh();
        end();
        centerWindowOn(this, parent);
    }

    void refresh() {
        const std::vector<std::string> users = users_ ? users_() : std::vector<std::string>{};
        credsBrowser_->clear();
        for (const auto& user : users) {
            credsBrowser_->add(user.c_str());
        }
        if (users.empty()) credsDelete_->deactivate();
        else credsDelete_->activate();

        const std::vector<std::string> dirs = dirs_ ? dirs_() : std::vector<std::string>{};
        dirsBrowser_->clear();
        for (const auto& dir : dirs) {
            dirsBrowser_->add(dir.c_str());
        }
        if (dirs.empty()) dirsDelete_->deactivate();
        else dirsDelete_->activate();
        redraw();
    }

    int handle(int event) override {
        if (event == FL_CLOSE) {
            hide();
            return 1;
        }
        return Fl_Window::handle(event);
    }

private:
    void setSaveError(bool failed) {
        if (failed) errorLabel_->show();
        else errorLabel_->hide();
        errorLabel_->redraw();
    }

    static void cbDeleteCreds(Fl_Widget*, void* v) {
        auto* dlg = static_cast<ManageDialog*>(v);
        const int line = dlg->credsBrowser_->value();
        if (line < 1) return;
        const char* text = dlg->credsBrowser_->text(line);
        if (!text) return;
        const std::string username = text;
        const bool ok = dlg->deleteUser_ ? dlg->deleteUser_(username) : true;
        dlg->refresh();
        dlg->setSaveError(!ok);
    }

    static void cbDeleteDir(Fl_Widget*, void* v) {
        auto* dlg = static_cast<ManageDialog*>(v);
        const int line = dlg->dirsBrowser_->value();
        if (line < 1) return;
        const char* text = dlg->dirsBrowser_->text(line);
        if (!text) return;
        const std::string path = text;
        const bool ok = dlg->deleteDir_ ? dlg->deleteDir_(path) : true;
        dlg->refresh();
        dlg->setSaveError(!ok);
    }

    const Translator& tr_;
    UsersFn users_;
    DirsFn dirs_;
    UserDelFn deleteUser_;
    DirDelFn deleteDir_;

    Fl_Hold_Browser* credsBrowser_ = nullptr;
    Fl_Button* credsDelete_ = nullptr;
    Fl_Hold_Browser* dirsBrowser_ = nullptr;
    Fl_Button* dirsDelete_ = nullptr;
    Fl_Box* errorLabel_ = nullptr;
};

} // namespace

AppWindow::AppWindow()
    : Fl_Window(0, 0, kWidth, kHeight),
      translator_("en"),
      server_([this](const std::string& line) {
          std::lock_guard<std::mutex> lk(logMu_);
          pendingLogs_.push_back(line);
      }) {
    const std::string title = std::string(kAppName) + " " + kAppVersion;
    copy_label(title.c_str());
    size_range(kWidth, kHeight, kWidth, kHeight);
    callback([](Fl_Widget*, void* v) { static_cast<AppWindow*>(v)->onClose(); }, this);

    exeDir_ = executableDir();
    configPath_ = joinPath(exeDir_, utf8ToWide(kConfigFileName));
    hostKeyPath_ = joinPath(exeDir_, utf8ToWide(kHostKeyFileName));
    langDir_ = joinPath(exeDir_, L"data\\lang");

    int sx = 0, sy = 0, sw = 0, sh = 0;
    Fl::screen_work_area(sx, sy, sw, sh);
    position(sx + std::max(0, (sw - kWidth) / 2), sy + std::max(0, (sh - kHeight) / 2));

    loadState();
    buildUi();
    applyLanguage();

    Fl::add_timeout(0.1, timerCb, this);
}

AppWindow::~AppWindow() {
    closing_ = true;
    Fl::remove_timeout(timerCb, this);
    server_.stop();
    if (logDisplay_) logDisplay_->buffer(nullptr);
    delete logBuffer_;
    logBuffer_ = nullptr;
}

void AppWindow::loadState() {
    AppConfig cfg = loadConfigFile(configPath_);
    std::string lang = normalizeLanguageCode(cfg.language);
    if (!translator_.load(lang, langDir_)) {
        lang = "en";
        translator_.load("en", langDir_);
    }
    config_ = cfg;
    config_.language = lang;
    savedUsers_.clear();
    for (const auto& user : config_.saved_users) {
        const std::string name = trimCopy(user.username);
        if (name.empty() || user.password.empty()) continue;
        if (findSavedUserIndex(name) >= 0) continue;
        savedUsers_.push_back(SavedUser{name, user.password});
        if (savedUsers_.size() >= kMaxSavedUsers) break;
    }
    selectedSavedUser_ = trimCopy(config_.selected_saved_user);
    if (findSavedUserIndex(selectedSavedUser_) < 0) {
        selectedSavedUser_ = savedUsers_.empty() ? std::string() : savedUsers_.front().username;
    }
    if (savedUsers_.empty()) config_.save_credentials = false;
    rememberedDirs_.clear();
    for (const auto& raw : config_.remembered_directories) {
        const std::string dir = trimCopy(raw);
        if (dir.empty() || dir.find('|') != std::string::npos || dir.size() > 1024) continue;
        if (hasRememberedDirectory(dir)) continue;
        rememberedDirs_.push_back(dir);
        if (rememberedDirs_.size() >= 8) break;
    }
    if (config_.save_directory && !trimCopy(config_.directory).empty()) {
        addRememberedDirectory(config_.directory);
    }
}

void AppWindow::buildUi() {
    // Header
    titleLabel_ = makeLabel(24, 10, 420, 30, 22, FL_FOREGROUND_COLOR, true,
                            static_cast<Fl_Align>(FL_ALIGN_LEFT | FL_ALIGN_INSIDE));
    titleLabel_->copy_label((std::string(kAppName) + " " + kAppVersion).c_str());
    subtitleLabel_ = makeLabel(24, 40, 660, 20, 13, FL_DARK3, false,
                               static_cast<Fl_Align>(FL_ALIGN_LEFT | FL_ALIGN_INSIDE));
    manageButton_ = new Fl_Button(712, 18, 112, 28);
    manageButton_->labelsize(13);
    manageButton_->callback(cbManage, this);
    aboutButton_ = new Fl_Button(834, 18, 86, 28);
    aboutButton_->labelsize(13);
    aboutButton_->callback(cbAbout, this);

    // LAN info row
    lanLabel_ = makeLabel(24, 76, 126, 28, 13, FL_DARK3, false,
                          static_cast<Fl_Align>(FL_ALIGN_LEFT | FL_ALIGN_INSIDE));
    lanIpLabel_ = makeLabel(160, 76, 500, 28, 14, FL_DARK_GREEN, true,
                            static_cast<Fl_Align>(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_CLIP));
    portLabel_ = makeLabel(680, 76, 110, 28, 13, FL_DARK3, false,
                           static_cast<Fl_Align>(FL_ALIGN_RIGHT | FL_ALIGN_INSIDE));
    refreshButton_ = new Fl_Button(810, 76, 94, 28);
    refreshButton_->labelsize(13);
    refreshButton_->callback(cbRefresh, this);

    // Settings
    languageLabel_ = makeLabel(36, 128, 140, 26, 13, FL_FOREGROUND_COLOR, false,
                               static_cast<Fl_Align>(FL_ALIGN_RIGHT | FL_ALIGN_INSIDE));
    languageChoice_ = new Fl_Choice(186, 128, 210, 26);
    languageChoice_->textfont(FL_HELVETICA);
    languageChoice_->textsize(13);
    for (const auto& lang : availableLanguages()) {
        languageChoice_->add(lang.native_name);
    }
    selectLanguageInChoice(translator_.language());
    languageChoice_->callback(cbLanguage, this);

    sessionRadio_ = new Fl_Round_Button(406, 128, 190, 26);
    sessionRadio_->type(FL_RADIO_BUTTON);
    sessionRadio_->labelsize(13);
    sessionRadio_->callback(cbMode, this);
    savedRadio_ = new Fl_Round_Button(602, 128, 300, 26);
    savedRadio_->type(FL_RADIO_BUTTON);
    savedRadio_->labelsize(13);
    savedRadio_->callback(cbMode, this);
    if (config_.save_credentials && !savedUsers_.empty()) savedRadio_->value(1);
    else sessionRadio_->value(1);

    noteLabel_ = makeLabel(186, 158, 718, 32, 12, FL_DARK3, false,
                           static_cast<Fl_Align>(FL_ALIGN_LEFT | FL_ALIGN_TOP |
                                                 FL_ALIGN_INSIDE | FL_ALIGN_WRAP));

    // Temporary user controls
    usernameLabel_ = makeLabel(20, 198, 132, 26, 13, FL_FOREGROUND_COLOR, false,
                               static_cast<Fl_Align>(FL_ALIGN_RIGHT | FL_ALIGN_INSIDE));
    usernameInput_ = new Fl_Input(158, 198, 180, 26);
    usernameInput_->textfont(FL_HELVETICA);
    usernameInput_->textsize(13);

    passwordLabel_ = makeLabel(346, 198, 100, 26, 13, FL_FOREGROUND_COLOR, false,
                               static_cast<Fl_Align>(FL_ALIGN_RIGHT | FL_ALIGN_INSIDE));
    passwordInput_ = new Fl_Input(452, 198, 154, 26);
    passwordInput_->textfont(FL_HELVETICA);
    passwordInput_->textsize(13);
    regenerateButton_ = new Fl_Button(614, 198, 142, 26);
    regenerateButton_->labelsize(13);
    regenerateButton_->callback(cbRegenerate, this);
    saveUserButton_ = new Fl_Button(764, 198, 138, 26);
    saveUserButton_->labelsize(13);
    saveUserButton_->callback(cbSaveUser, this);

    // Saved user controls
    savedUserLabel_ = makeLabel(20, 198, 200, 26, 13, FL_FOREGROUND_COLOR, false,
                                static_cast<Fl_Align>(FL_ALIGN_RIGHT | FL_ALIGN_INSIDE));
    savedUserChoice_ = new Fl_Choice(226, 198, 250, 26);
    savedUserChoice_->textfont(FL_HELVETICA);
    savedUserChoice_->textsize(13);
    savedUserChoice_->callback(cbSavedUser, this);
    savedPasswordLabel_ = makeLabel(484, 198, 100, 26, 13, FL_FOREGROUND_COLOR, false,
                                    static_cast<Fl_Align>(FL_ALIGN_RIGHT | FL_ALIGN_INSIDE));
    savedPasswordOutput_ = new Fl_Output(590, 198, 312, 26);
    savedPasswordOutput_->textfont(FL_HELVETICA);
    savedPasswordOutput_->textsize(13);

    rootLabel_ = makeLabel(36, 234, 140, 26, 13, FL_FOREGROUND_COLOR, false,
                           static_cast<Fl_Align>(FL_ALIGN_RIGHT | FL_ALIGN_INSIDE));
    rootInput_ = new Fl_Input(186, 234, 404, 26);
    rootInput_->textfont(FL_HELVETICA);
    rootInput_->textsize(13);
    browseButton_ = new Fl_Button(596, 234, 120, 26);
    browseButton_->labelsize(13);
    browseButton_->callback(cbBrowse, this);
    savedDirsButton_ = new Fl_Menu_Button(722, 234, 182, 26);
    savedDirsButton_->labelsize(13);
    savedDirsButton_->callback(cbSavedDir, this);

    rememberCheck_ = new Fl_Check_Button(186, 268, 718, 26);
    rememberCheck_->labelsize(13);
    rememberCheck_->value(config_.save_directory ? 1 : 0);

    // Initial field values
    usernameInput_->value(kDefaultUsername);
    std::string password;
    for (int i = 0; i < 5 && password.empty(); ++i) {
        password = generateRandomPassword(10);
    }
    passwordInput_->value(password.c_str());
    std::string directory;
    if (config_.save_directory) {
        directory = trimCopy(config_.directory);
    }
    if (directory.empty()) directory = defaultRootDirectory();

    rootInput_->value(directory.c_str());

    if (savedUsers_.empty()) savedRadio_->deactivate();
    rebuildRememberedMenu();
    rebuildSavedUsersChoice();
    settingsWidgets_ = {
        languageChoice_, sessionRadio_, savedRadio_, usernameInput_, passwordInput_,
        regenerateButton_, saveUserButton_, savedUserChoice_, rootInput_, browseButton_,
        savedDirsButton_, rememberCheck_, manageButton_,
    };

    // Server controls
    startButton_ = new Fl_Button(20, 310, 156, 34);
    startButton_->labelsize(14);
    startButton_->callback(cbStart, this);
    stopButton_ = new Fl_Button(186, 310, 156, 34);
    stopButton_->labelsize(14);
    stopButton_->callback(cbStop, this);
    statusLabel_ = makeLabel(358, 314, 240, 26, 13, FL_DARK3, true,
                             static_cast<Fl_Align>(FL_ALIGN_LEFT | FL_ALIGN_INSIDE));
    messageLabel_ = makeLabel(20, 352, 900, 30, 12, FL_DARK3, false,
                              static_cast<Fl_Align>(FL_ALIGN_LEFT | FL_ALIGN_TOP |
                                                    FL_ALIGN_INSIDE | FL_ALIGN_WRAP));

    // Log area
    logTitleLabel_ = makeLabel(24, 392, 240, 26, 14, FL_FOREGROUND_COLOR, true,
                               static_cast<Fl_Align>(FL_ALIGN_LEFT | FL_ALIGN_INSIDE));
    clearButton_ = new Fl_Button(838, 390, 82, 26);
    clearButton_->labelsize(13);
    clearButton_->callback(cbClear, this);

    logBuffer_ = new Fl_Text_Buffer();
    logDisplay_ = new Fl_Text_Display(20, 422, 900, 176);
    logDisplay_->textfont(ui::monoFont());
    logDisplay_->textsize(12);
    logDisplay_->buffer(logBuffer_);
    logDisplay_->wrap_mode(Fl_Text_Display::WRAP_AT_BOUNDS, 0);
    logDisplay_->insert_position(0);

    updateStoppedUi();
    end();
}

void AppWindow::selectLanguageInChoice(const std::string& code) {
    const auto& langs = availableLanguages();
    for (size_t i = 0; i < langs.size(); ++i) {
        if (code == langs[i].code) {
            languageChoice_->value(static_cast<int>(i));
            return;
        }
    }
    languageChoice_->value(0);
}

bool AppWindow::hasRememberedDirectory(const std::string& directory) const {
    for (const auto& d : rememberedDirs_) {
        if (pathKeysEqual(d, directory)) return true;
    }
    return false;
}

void AppWindow::addRememberedDirectory(const std::string& directory) {
    const std::string dir = trimCopy(directory);
    if (dir.empty() || dir.find('|') != std::string::npos || dir.size() > 1024) return;
    rememberedDirs_.erase(
        std::remove_if(rememberedDirs_.begin(), rememberedDirs_.end(),
                       [&](const std::string& existing) { return pathKeysEqual(existing, dir); }),
        rememberedDirs_.end());
    rememberedDirs_.insert(rememberedDirs_.begin(), dir);
    if (rememberedDirs_.size() > 8) rememberedDirs_.resize(8);
    if (savedDirsButton_) rebuildRememberedMenu();
}

void AppWindow::rebuildRememberedMenu() {
    if (!savedDirsButton_) return;
    savedDirsButton_->clear();
    for (const auto& dir : rememberedDirs_) {
        savedDirsButton_->add(dir.c_str());
    }
    savedDirsButton_->callback(cbSavedDir, this);
    if (rememberedDirs_.empty()) savedDirsButton_->deactivate();
    else savedDirsButton_->activate();
    savedDirsButton_->redraw();
}

int AppWindow::findSavedUserIndex(const std::string& username) const {
    for (size_t i = 0; i < savedUsers_.size(); ++i) {
        if (usernamesEqual(savedUsers_[i].username, username)) return static_cast<int>(i);
    }
    return -1;
}

void AppWindow::updateSavedPasswordDisplay() {
    if (!savedPasswordOutput_) return;
    const int idx = findSavedUserIndex(selectedSavedUser_);
    if (idx >= 0 && static_cast<size_t>(idx) < savedUsers_.size()) {
        savedPasswordOutput_->value(savedUsers_[static_cast<size_t>(idx)].password.c_str());
    } else {
        savedPasswordOutput_->value("");
    }
    savedPasswordOutput_->redraw();
}

void AppWindow::rebuildSavedUsersChoice() {
    if (!savedUserChoice_) return;
    savedUserChoice_->clear();
    for (const auto& user : savedUsers_) {
        savedUserChoice_->add(user.username.c_str());
    }
    int idx = findSavedUserIndex(selectedSavedUser_);
    if (savedUsers_.empty()) {
        selectedSavedUser_.clear();
        savedUserChoice_->value(-1);
    } else {
        if (idx < 0) {
            idx = 0;
            selectedSavedUser_ = savedUsers_.front().username;
        }
        savedUserChoice_->value(idx);
    }
    updateSavedPasswordDisplay();
    savedUserChoice_->redraw();
}

void AppWindow::applyModeUi() {
    if (!sessionRadio_ || !savedRadio_) return;
    if (savedUsers_.empty()) {
        if (savedRadio_->value() != 0) {
            savedRadio_->value(0);
            sessionRadio_->value(1);
        }
        savedRadio_->deactivate();
    } else if (!running_) {
        savedRadio_->activate();
    }
    const bool saved = savedRadio_->value() != 0 && !savedUsers_.empty();

    auto setShown = [](Fl_Widget* w, bool shown) {
        if (!w) return;
        if (shown) w->show();
        else w->hide();
    };
    setShown(usernameLabel_, !saved);
    setShown(usernameInput_, !saved);
    setShown(passwordLabel_, !saved);
    setShown(passwordInput_, !saved);
    setShown(regenerateButton_, !saved);
    setShown(saveUserButton_, !saved);
    setShown(savedUserLabel_, saved);
    setShown(savedUserChoice_, saved);
    setShown(savedPasswordLabel_, saved);
    setShown(savedPasswordOutput_, saved);

    if (saved && !savedUsers_.empty()) {
        int idx = findSavedUserIndex(selectedSavedUser_);
        if (idx < 0) {
            idx = 0;
            selectedSavedUser_ = savedUsers_.front().username;
        }
        savedUserChoice_->value(idx);
        updateSavedPasswordDisplay();
    }
    updateCredentialsNote();
    redraw();
}

void AppWindow::applyLanguage() {
    ui::applyLanguageFont(translator_.language());

    manageButton_->copy_label(translator_.tr("manage_button"));
    aboutButton_->copy_label(translator_.tr("about_button"));
    lanLabel_->copy_label(translator_.tr("lan_ip"));
    refreshButton_->copy_label(translator_.tr("refresh"));
    languageLabel_->copy_label(translator_.tr("language"));
    sessionRadio_->copy_label(translator_.tr("mode_temp"));
    savedRadio_->copy_label(translator_.tr("mode_saved"));
    usernameLabel_->copy_label(translator_.tr("username"));
    passwordLabel_->copy_label(translator_.tr("password"));
    regenerateButton_->copy_label(translator_.tr("regenerate"));
    saveUserButton_->copy_label(translator_.tr("save_user"));
    savedUserLabel_->copy_label(translator_.tr("saved_user"));
    savedPasswordLabel_->copy_label(translator_.tr("password"));
    rootLabel_->copy_label(translator_.tr("root_directory"));
    browseButton_->copy_label(translator_.tr("browse"));
    savedDirsButton_->copy_label(translator_.tr("saved_dirs"));
    rememberCheck_->copy_label(translator_.tr("remember_dir"));
    startButton_->copy_label(translator_.tr("start_server"));
    stopButton_->copy_label(translator_.tr("stop_server"));
    logTitleLabel_->copy_label(translator_.tr("log_title"));
    clearButton_->copy_label(translator_.tr("clear"));
    subtitleLabel_->copy_label(translator_.tr("subtitle"));

    updatePortLabel();
    applyModeUi();
    refreshStatusLabel();
    refreshLanIps();

    if (running_) setMessage(translator_.tr("running_hint"), false);
    else setMessage(translator_.tr("ready_hint"), false);

    redraw();
    Fl::redraw();
}

void AppWindow::refreshLanIps() {
    const auto ips = getLanIPv4Addresses();
    std::string text;
    for (const auto& ip : ips) {
        if (!text.empty()) text += ", ";
        text += ip;
    }
    if (text.empty()) {
        lanIpLabel_->copy_label(translator_.tr("no_lan_ip"));
        lanIpLabel_->labelfont(FL_HELVETICA);
        lanIpLabel_->labelsize(12);
        lanIpLabel_->labelcolor(FL_DARK3);
    } else {
        lanIpLabel_->copy_label(text.c_str());
        lanIpLabel_->labelfont(FL_HELVETICA_BOLD);
        lanIpLabel_->labelsize(14);
        lanIpLabel_->labelcolor(FL_DARK_GREEN);
    }
    lanIpLabel_->redraw();
}

void AppWindow::updatePortLabel() {
    const std::string text = std::string(translator_.tr("port")) + " " + std::to_string(kDefaultPort);
    portLabel_->copy_label(text.c_str());
    portLabel_->redraw();
}

void AppWindow::updateCredentialsNote() {
    const bool saved = savedRadio_->value() != 0;
    noteLabel_->copy_label(translator_.tr(saved ? "warn_saved" : "note_temp"));
    noteLabel_->labelcolor(saved ? FL_RED : FL_DARK3);
    noteLabel_->labelfont(saved ? FL_HELVETICA_BOLD : FL_HELVETICA);
    noteLabel_->redraw();
}

void AppWindow::refreshStatusLabel() {
    statusLabel_->copy_label(translator_.tr(running_ ? "status_running" : "status_stopped"));
    statusLabel_->labelcolor(running_ ? FL_DARK_GREEN : FL_DARK3);
    statusLabel_->redraw();
}

void AppWindow::updateStoppedUi() {
    running_ = false;
    refreshStatusLabel();
    startButton_->activate();
    stopButton_->deactivate();
    setSettingsEnabled(true);
}

void AppWindow::setSettingsEnabled(bool enabled) {
    for (Fl_Widget* w : settingsWidgets_) {
        if (!w) continue;
        if (enabled) w->activate();
        else w->deactivate();
    }
}

void AppWindow::setMessage(const std::string& text, bool error) {
    messageLabel_->copy_label(text.c_str());
    messageLabel_->labelcolor(error ? FL_RED : FL_DARK3);
    messageLabel_->labelfont(error ? FL_HELVETICA_BOLD : FL_HELVETICA);
    messageLabel_->redraw();
}

bool AppWindow::saveConfigFromUi() {
    AppConfig cfg;
    cfg.language = translator_.language();
    cfg.save_credentials = savedRadio_->value() != 0 && !savedUsers_.empty();
    cfg.saved_users = savedUsers_;
    cfg.selected_saved_user = selectedSavedUser_;
    if (findSavedUserIndex(cfg.selected_saved_user) < 0) {
        cfg.selected_saved_user = cfg.saved_users.empty() ? std::string() : cfg.saved_users.front().username;
    }
    cfg.save_directory = rememberCheck_->value() != 0;
    if (cfg.save_directory) {
        const char* d = rootInput_->value();
        cfg.directory = trimCopy(d ? d : "");
        if (!cfg.directory.empty() && !hasRememberedDirectory(cfg.directory)) {
            addRememberedDirectory(cfg.directory);
        }
    }
    cfg.remembered_directories = rememberedDirs_;
    unsigned long err = 0;
    if (!saveConfigFile(configPath_, cfg, &err)) {
        return false;
    }
    config_ = cfg;
    return true;
}

void AppWindow::drainLogs() {
    std::vector<std::string> lines;
    {
        std::lock_guard<std::mutex> lk(logMu_);
        lines.swap(pendingLogs_);
    }
    if (lines.empty() || !logBuffer_ || !logDisplay_) return;

    std::string chunk;
    chunk.reserve(lines.size() * 64);
    for (const auto& line : lines) {
        chunk += line;
        chunk += '\n';
    }
    logBuffer_->append(chunk.c_str());
    logLineCount_ += static_cast<int>(lines.size());

    if (logLineCount_ > kMaxLogLines) {
        const int drop = logLineCount_ - kKeepLogLines;
        const int pos = logBuffer_->skip_lines(0, drop);
        if (pos > 0) logBuffer_->remove(0, pos);
        logLineCount_ -= drop;
        if (logLineCount_ < 0) logLineCount_ = 0;
    }

    logDisplay_->redraw();
    const int total = logBuffer_->count_lines(0, logBuffer_->length());
    logDisplay_->scroll(total > 0 ? total - 1 : 0, 0);
}

void AppWindow::onLanguageChanged() {
    if (running_) return;
    const auto& langs = availableLanguages();
    const int idx = languageChoice_->value();
    if (idx < 0 || static_cast<size_t>(idx) >= langs.size()) return;
    const std::string code = langs[static_cast<size_t>(idx)].code;
    if (code == translator_.language()) return;

    const bool ok = translator_.load(code, langDir_);
    if (!ok) {
        translator_.load("en", langDir_);
        selectLanguageInChoice("en");
    }
    applyLanguage();
    if (!saveConfigFromUi()) {
        setMessage(translator_.tr("err_save_config"), true);
    }
}

void AppWindow::onModeChanged() {
    if (running_) return;
    if (savedRadio_->value() != 0 && savedUsers_.empty()) {
        sessionRadio_->value(1);
        savedRadio_->value(0);
    }
    applyModeUi();
    if (!saveConfigFromUi()) {
        setMessage(translator_.tr("err_save_config"), true);
    } else {
        setMessage(translator_.tr("ready_hint"), false);
    }
}

void AppWindow::onRegenerate() {
    if (running_ || savedRadio_->value() != 0) return;
    std::string pw;
    for (int i = 0; i < 5 && pw.empty(); ++i) {
        pw = generateRandomPassword(10);
    }
    if (!pw.empty()) {
        passwordInput_->value(pw.c_str());
        passwordInput_->redraw();
    }
}

void AppWindow::onSaveUser() {
    if (running_ || savedRadio_->value() != 0) return;
    const char* uRaw = usernameInput_->value();
    const char* pRaw = passwordInput_->value();
    const std::string username = trimCopy(uRaw ? uRaw : "");
    const std::string password = pRaw ? pRaw : "";
    if (username.empty()) {
        setMessage(translator_.tr("err_username"), true);
        usernameInput_->take_focus();
        return;
    }
    if (hasUsernameBadChar(username)) {
        setMessage(translator_.tr("err_username_chars"), true);
        usernameInput_->take_focus();
        return;
    }
    if (password.empty()) {
        setMessage(translator_.tr("err_password"), true);
        passwordInput_->take_focus();
        return;
    }
    if (hasControlChar(password)) {
        setMessage(translator_.tr("err_password_chars"), true);
        passwordInput_->take_focus();
        return;
    }

    const int existing = findSavedUserIndex(username);
    if (existing >= 0) {
        savedUsers_[static_cast<size_t>(existing)].password = password;
        selectedSavedUser_ = savedUsers_[static_cast<size_t>(existing)].username;
    } else {
        if (savedUsers_.size() >= kMaxSavedUsers) {
            setMessage(translator_.tr("err_saved_limit"), true);
            return;
        }
        savedUsers_.push_back(SavedUser{username, password});
        selectedSavedUser_ = username;
    }

    savedRadio_->activate();
    sessionRadio_->value(0);
    savedRadio_->value(1);
    sessionRadio_->redraw();
    savedRadio_->redraw();
    rebuildSavedUsersChoice();
    applyModeUi();
    if (!saveConfigFromUi()) {
        setMessage(translator_.tr("err_save_config"), true);
    } else {
        setMessage(translator_.tr("user_saved_hint"), false);
    }
}

void AppWindow::onSavedUserChanged() {
    if (running_ || !savedUserChoice_) return;
    const int idx = savedUserChoice_->value();
    if (idx < 0 || static_cast<size_t>(idx) >= savedUsers_.size()) return;
    selectedSavedUser_ = savedUsers_[static_cast<size_t>(idx)].username;
    updateSavedPasswordDisplay();
    if (!saveConfigFromUi()) {
        setMessage(translator_.tr("err_save_config"), true);
    } else {
        setMessage(translator_.tr("ready_hint"), false);
    }
}

void AppWindow::onBrowse() {
    if (running_) return;
    Fl_Native_File_Chooser chooser;
    chooser.type(Fl_Native_File_Chooser::BROWSE_DIRECTORY);
    chooser.title(translator_.tr("dir_dialog_title"));
    const char* cur = rootInput_->value();
    if (cur && *cur) {
        const std::string current = trimCopy(cur);
        const std::wstring wideCurrent = utf8ToWide(current);
        if (!wideCurrent.empty() && isDirectoryW(wideCurrent)) {
            chooser.directory(current.c_str());
        }
    }
    if (chooser.show() == 0) {
        const char* picked = chooser.filename();
        if (picked && *picked) {
            rootInput_->value(picked);
            rootInput_->redraw();
        }
    }
}

void AppWindow::onStart() {
    if (running_ || server_.isRunning()) return;

    const bool savedMode = savedRadio_->value() != 0 && !savedUsers_.empty();
    std::string username;
    std::string password;
    if (savedMode) {
        int idx = findSavedUserIndex(selectedSavedUser_);
        if (idx < 0 && !savedUsers_.empty()) idx = 0;
        if (idx >= 0 && static_cast<size_t>(idx) < savedUsers_.size()) {
            selectedSavedUser_ = savedUsers_[static_cast<size_t>(idx)].username;
            username = savedUsers_[static_cast<size_t>(idx)].username;
            password = savedUsers_[static_cast<size_t>(idx)].password;
        }
    } else {
        const char* uRaw = usernameInput_->value();
        const char* pRaw = passwordInput_->value();
        username = trimCopy(uRaw ? uRaw : "");
        password = pRaw ? pRaw : "";
    }
    const char* dRaw = rootInput_->value();
    const std::string root = trimCopy(dRaw ? dRaw : "");

    if (username.empty()) {
        setMessage(translator_.tr("err_username"), true);
        if (!savedMode) usernameInput_->take_focus();
        return;
    }
    if (hasUsernameBadChar(username)) {
        setMessage(translator_.tr("err_username_chars"), true);
        if (!savedMode) usernameInput_->take_focus();
        return;
    }
    if (password.empty()) {
        setMessage(translator_.tr("err_password"), true);
        if (!savedMode) passwordInput_->take_focus();
        return;
    }
    if (hasControlChar(password)) {
        setMessage(translator_.tr("err_password_chars"), true);
        if (!savedMode) passwordInput_->take_focus();
        return;
    }
    if (root.empty()) {
        setMessage(translator_.tr("err_choose_dir"), true);
        rootInput_->take_focus();
        return;
    }
    std::wstring canonical;
    std::string pathErr;
    if (!canonicalRootPath(root, canonical, pathErr)) {
        setMessage(translator_.tr("err_dir_invalid"), true);
        rootInput_->take_focus();
        return;
    }

    if (!savedMode) usernameInput_->value(username.c_str());
    rootInput_->value(root.c_str());

    const bool savedOk = saveConfigFromUi();

    ServerOptions options;
    options.username = username;
    options.password = password;
    options.root_directory = root;
    options.host_key_path = hostKeyPath_;
    options.bind_address = "0.0.0.0";
    options.port = static_cast<uint16_t>(kDefaultPort);

    setSettingsEnabled(false);
    startButton_->deactivate();
    stopButton_->deactivate();

    std::string error;
    if (!server_.start(options, error)) {
        setSettingsEnabled(true);
        startButton_->activate();
        stopButton_->deactivate();
        running_ = false;
        refreshStatusLabel();
        setMessage(translator_.tr("err_start_failed"), true);
        return;
    }

    running_ = true;
    refreshStatusLabel();
    stopButton_->activate();
    if (!savedOk) setMessage(translator_.tr("err_save_config"), true);
    else setMessage(translator_.tr("running_hint"), false);
}

void AppWindow::onStop() {
    if (!running_ && !server_.isRunning()) return;
    stopButton_->deactivate();
    server_.stop();
    running_ = false;
    refreshStatusLabel();
    startButton_->activate();
    stopButton_->deactivate();
    setSettingsEnabled(true);
    applyModeUi();
    setMessage(translator_.tr("ready_hint"), false);
}

void AppWindow::onClearLog() {
    if (logBuffer_) logBuffer_->text("");
    logLineCount_ = 0;
    if (logDisplay_) logDisplay_->redraw();
}

void AppWindow::onRefreshLan() {
    refreshLanIps();
}

void AppWindow::onSavedDirSelected() {
    if (running_ || !savedDirsButton_) return;
    const Fl_Menu_Item* item = savedDirsButton_->mvalue();
    if (!item || !item->label()) return;
    rootInput_->value(item->label());
    rootInput_->redraw();
    savedDirsButton_->redraw();
}

void AppWindow::onManage() {
    if (running_) return;
    ManageDialog dlg(
        this, translator_,
        [this]() {
            std::vector<std::string> names;
            names.reserve(savedUsers_.size());
            for (const auto& user : savedUsers_) names.push_back(user.username);
            return names;
        },
        [this]() { return rememberedDirs_; },
        [this](const std::string& username) { return deleteSavedUser(username); },
        [this](const std::string& dir) { return deleteRememberedDirectory(dir); });
    dlg.show();
    while (dlg.shown()) {
        Fl::wait();
    }
}

bool AppWindow::deleteSavedUser(const std::string& username) {
    if (running_) return true;
    const int idx = findSavedUserIndex(username);
    if (idx < 0) return true;
    const std::string removedName = savedUsers_[static_cast<size_t>(idx)].username;
    const bool wasSelected = usernamesEqual(removedName, selectedSavedUser_);
    savedUsers_.erase(savedUsers_.begin() + idx);
    if (wasSelected || findSavedUserIndex(selectedSavedUser_) < 0) {
        selectedSavedUser_ = savedUsers_.empty() ? std::string() : savedUsers_.front().username;
    }
    rebuildSavedUsersChoice();
    if (savedUsers_.empty()) {
        sessionRadio_->value(1);
        savedRadio_->value(0);
        savedRadio_->deactivate();
    } else {
        savedRadio_->activate();
    }
    sessionRadio_->redraw();
    savedRadio_->redraw();
    applyModeUi();
    return saveConfigFromUi();
}

bool AppWindow::deleteRememberedDirectory(const std::string& directory) {
    if (running_) return true;
    rememberedDirs_.erase(
        std::remove_if(rememberedDirs_.begin(), rememberedDirs_.end(),
                       [&](const std::string& existing) { return pathKeysEqual(existing, directory); }),
        rememberedDirs_.end());
    rebuildRememberedMenu();
    const char* cur = rootInput_->value();
    if (cur && pathKeysEqual(trimCopy(cur), directory) && rememberCheck_->value()) {
        rememberCheck_->value(0);
        rememberCheck_->redraw();
    }
    return saveConfigFromUi();
}

void AppWindow::onAbout() {
    AboutDialog dlg(this, translator_);
    dlg.show();
    while (dlg.shown()) {
        Fl::wait();
    }
}

void AppWindow::onClose() {
    if (closing_) return;
    closing_ = true;
    Fl::remove_timeout(timerCb, this);
    if (server_.isRunning() || running_) {
        server_.stop();
    }
    saveConfigFromUi();
    hide();
}

int AppWindow::handle(int event) {
    if (event == FL_CLOSE) {
        onClose();
        return 1;
    }
    return Fl_Window::handle(event);
}

void AppWindow::cbLanguage(Fl_Widget*, void* self) {
    static_cast<AppWindow*>(self)->onLanguageChanged();
}
void AppWindow::cbMode(Fl_Widget*, void* self) {
    static_cast<AppWindow*>(self)->onModeChanged();
}
void AppWindow::cbRegenerate(Fl_Widget*, void* self) {
    static_cast<AppWindow*>(self)->onRegenerate();
}
void AppWindow::cbSaveUser(Fl_Widget*, void* self) {
    static_cast<AppWindow*>(self)->onSaveUser();
}
void AppWindow::cbSavedUser(Fl_Widget*, void* self) {
    static_cast<AppWindow*>(self)->onSavedUserChanged();
}
void AppWindow::cbBrowse(Fl_Widget*, void* self) {
    static_cast<AppWindow*>(self)->onBrowse();
}
void AppWindow::cbStart(Fl_Widget*, void* self) {
    static_cast<AppWindow*>(self)->onStart();
}
void AppWindow::cbStop(Fl_Widget*, void* self) {
    static_cast<AppWindow*>(self)->onStop();
}
void AppWindow::cbClear(Fl_Widget*, void* self) {
    static_cast<AppWindow*>(self)->onClearLog();
}
void AppWindow::cbRefresh(Fl_Widget*, void* self) {
    static_cast<AppWindow*>(self)->onRefreshLan();
}
void AppWindow::cbSavedDir(Fl_Widget*, void* self) {
    static_cast<AppWindow*>(self)->onSavedDirSelected();
}
void AppWindow::cbManage(Fl_Widget*, void* self) {
    static_cast<AppWindow*>(self)->onManage();
}
void AppWindow::cbAbout(Fl_Widget*, void* self) {
    static_cast<AppWindow*>(self)->onAbout();
}
void AppWindow::timerCb(void* self) {
    auto* w = static_cast<AppWindow*>(self);
    if (!w || w->closing_) return;
    w->drainLogs();
    Fl::repeat_timeout(0.1, timerCb, self);
}

} // namespace fs
