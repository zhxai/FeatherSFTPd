#pragma once

#include "config.h"
#include "i18n.h"
#include "server.h"

#include <FL/Fl_Window.H>

#include <mutex>
#include <string>
#include <vector>

class Fl_Box;
class Fl_Button;
class Fl_Check_Button;
class Fl_Choice;
class Fl_Input;
class Fl_Menu_Button;
class Fl_Output;
class Fl_Round_Button;
class Fl_Text_Buffer;
class Fl_Text_Display;
class Fl_Widget;

namespace fs {

class AppWindow : public Fl_Window {
public:
    AppWindow();
    ~AppWindow() override;

    int handle(int event) override;

private:
    static constexpr int kWidth = 940;
    static constexpr int kHeight = 610;
    static constexpr int kDefaultPort = 2222;
    static constexpr size_t kMaxSavedUsers = 50;

    void loadState();
    void buildUi();
    void applyLanguage();
    void applyModeUi();
    void refreshLanIps();
    void updateCredentialsNote();
    void updatePortLabel();
    void refreshStatusLabel();
    void updateStoppedUi();
    void setSettingsEnabled(bool enabled);
    void setMessage(const std::string& text, bool error);
    bool saveConfigFromUi();
    void drainLogs();
    void selectLanguageInChoice(const std::string& code);
    void addRememberedDirectory(const std::string& directory);
    void rebuildRememberedMenu();
    bool hasRememberedDirectory(const std::string& directory) const;
    int findSavedUserIndex(const std::string& username) const;
    void rebuildSavedUsersChoice();
    void updateSavedPasswordDisplay();

    void onLanguageChanged();
    void onModeChanged();
    void onRegenerate();
    void onSaveUser();
    void onSavedUserChanged();
    void onBrowse();
    void onStart();
    void onStop();
    void onClearLog();
    void onRefreshLan();
    void onSavedDirSelected();
    void onManage();
    bool deleteSavedUser(const std::string& username);
    bool deleteRememberedDirectory(const std::string& directory);
    void onAbout();
    void onClose();

    static void cbLanguage(Fl_Widget*, void* self);
    static void cbMode(Fl_Widget*, void* self);
    static void cbRegenerate(Fl_Widget*, void* self);
    static void cbSaveUser(Fl_Widget*, void* self);
    static void cbSavedUser(Fl_Widget*, void* self);
    static void cbBrowse(Fl_Widget*, void* self);
    static void cbStart(Fl_Widget*, void* self);
    static void cbStop(Fl_Widget*, void* self);
    static void cbClear(Fl_Widget*, void* self);
    static void cbRefresh(Fl_Widget*, void* self);
    static void cbSavedDir(Fl_Widget*, void* self);
    static void cbManage(Fl_Widget*, void* self);
    static void cbAbout(Fl_Widget*, void* self);
    static void timerCb(void* self);

    std::wstring exeDir_;
    std::wstring configPath_;
    std::wstring hostKeyPath_;
    std::wstring langDir_;

    Translator translator_;
    AppConfig config_;
    bool running_ = false;
    bool closing_ = false;
    int logLineCount_ = 0;
    std::vector<std::string> rememberedDirs_;
    std::vector<SavedUser> savedUsers_;
    std::string selectedSavedUser_;

    std::mutex logMu_;
    std::vector<std::string> pendingLogs_;

    SftpServer server_;
    Fl_Text_Buffer* logBuffer_ = nullptr;
    Fl_Text_Display* logDisplay_ = nullptr;

    Fl_Box* titleLabel_ = nullptr;
    Fl_Box* subtitleLabel_ = nullptr;
    Fl_Button* manageButton_ = nullptr;
    Fl_Button* aboutButton_ = nullptr;

    Fl_Box* lanLabel_ = nullptr;
    Fl_Box* lanIpLabel_ = nullptr;
    Fl_Box* portLabel_ = nullptr;
    Fl_Button* refreshButton_ = nullptr;

    Fl_Box* languageLabel_ = nullptr;
    Fl_Choice* languageChoice_ = nullptr;
    Fl_Round_Button* sessionRadio_ = nullptr;
    Fl_Round_Button* savedRadio_ = nullptr;
    Fl_Box* noteLabel_ = nullptr;

    // Temporary user controls
    Fl_Box* usernameLabel_ = nullptr;
    Fl_Input* usernameInput_ = nullptr;
    Fl_Box* passwordLabel_ = nullptr;
    Fl_Input* passwordInput_ = nullptr;
    Fl_Button* regenerateButton_ = nullptr;
    Fl_Button* saveUserButton_ = nullptr;

    // Saved user controls
    Fl_Box* savedUserLabel_ = nullptr;
    Fl_Choice* savedUserChoice_ = nullptr;
    Fl_Box* savedPasswordLabel_ = nullptr;
    Fl_Output* savedPasswordOutput_ = nullptr;

    Fl_Box* rootLabel_ = nullptr;
    Fl_Input* rootInput_ = nullptr;
    Fl_Button* browseButton_ = nullptr;
    Fl_Menu_Button* savedDirsButton_ = nullptr;
    Fl_Check_Button* rememberCheck_ = nullptr;

    Fl_Button* startButton_ = nullptr;
    Fl_Button* stopButton_ = nullptr;
    Fl_Box* statusLabel_ = nullptr;
    Fl_Box* messageLabel_ = nullptr;

    Fl_Box* logTitleLabel_ = nullptr;
    Fl_Button* clearButton_ = nullptr;

    std::vector<Fl_Widget*> settingsWidgets_;
};

} // namespace fs
