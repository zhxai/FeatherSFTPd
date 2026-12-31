#include "ui_fonts.h"

#include <algorithm>
#include <cctype>
#include <string>

namespace fs::ui {

namespace {

int g_faceCount = -1;
Fl_Font g_segoeRegular = -1;
Fl_Font g_segoeBold = -1;
Fl_Font g_yaheiRegular = -1;
Fl_Font g_yaheiBold = -1;
Fl_Font g_monoRegular = -1;
Fl_Font g_monoBold = -1;

std::string lowerAscii(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

Fl_Font findFace(const char* family, int attrs) {
    const std::string want = lowerAscii(family);
    for (int i = 0; i < g_faceCount; ++i) {
        int a = 0;
        const char* nm = Fl::get_font_name(static_cast<Fl_Font>(i), &a);
        if (!nm || !*nm) continue;
        std::string s = nm;
        if (s[0] == '@') continue;
        std::string base = s;
        if (a & FL_BOLD) {
            const std::string suf = " bold";
            if (base.size() > suf.size() &&
                lowerAscii(base.substr(base.size() - suf.size())) == suf) {
                base.resize(base.size() - suf.size());
            }
        }
        if (a & FL_ITALIC) {
            const std::string suf = " italic";
            if (base.size() > suf.size() &&
                lowerAscii(base.substr(base.size() - suf.size())) == suf) {
                base.resize(base.size() - suf.size());
            }
        }
        if (lowerAscii(base) == want && (a & (FL_BOLD | FL_ITALIC)) == attrs) {
            return static_cast<Fl_Font>(i);
        }
    }
    return -1;
}

Fl_Font findBaseFallback(const char* family, int attrs) {
    Fl_Font f = findFace(family, attrs);
    if (f >= 0) return f;
    // Accept a name prefix (e.g. "Segoe UI Semibold" for bold requests).
    const std::string want = lowerAscii(family);
    for (int i = 0; i < g_faceCount; ++i) {
        int a = 0;
        const char* nm = Fl::get_font_name(static_cast<Fl_Font>(i), &a);
        if (!nm || !*nm) continue;
        std::string s = nm;
        if (s[0] == '@') continue;
        if (lowerAscii(s).rfind(want, 0) == 0 && (a & FL_ITALIC) == 0) {
            return static_cast<Fl_Font>(i);
        }
    }
    return -1;
}

} // namespace

void initFonts() {
    if (g_faceCount >= 0) return;
    int n = Fl::set_fonts("*");
    if (n <= 0) n = Fl::set_fonts(nullptr);
    g_faceCount = n > 0 ? n : 0;

    g_segoeRegular = findFace("Segoe UI", 0);
    g_segoeBold = findFace("Segoe UI", FL_BOLD);
    if (g_segoeRegular < 0) g_segoeRegular = findBaseFallback("Segoe UI", 0);
    if (g_segoeBold < 0) g_segoeBold = findBaseFallback("Segoe UI", FL_BOLD);

    g_yaheiRegular = findFace("Microsoft YaHei UI", 0);
    g_yaheiBold = findFace("Microsoft YaHei UI", FL_BOLD);
    if (g_yaheiRegular < 0) g_yaheiRegular = findFace("Microsoft YaHei", 0);
    if (g_yaheiBold < 0) g_yaheiBold = findFace("Microsoft YaHei", FL_BOLD);
    if (g_yaheiRegular < 0) g_yaheiRegular = g_segoeRegular;
    if (g_yaheiBold < 0) g_yaheiBold = g_yaheiRegular;

    g_monoRegular = findFace("Consolas", 0);
    g_monoBold = findFace("Consolas", FL_BOLD);
    if (g_monoRegular < 0) g_monoRegular = findFace("Cascadia Mono", 0);
    if (g_monoRegular < 0) g_monoRegular = findFace("Courier New", 0);
    if (g_monoRegular < 0) g_monoRegular = FL_COURIER;
    if (g_monoBold < 0) g_monoBold = g_monoRegular;

    applyLanguageFont("en");
}

void applyLanguageFont(const std::string& languageCode) {
    initFonts();
    const bool chinese = (languageCode == "zh");
    Fl_Font uiR = -1;
    Fl_Font uiB = -1;
    if (chinese) {
        uiR = g_yaheiRegular >= 0 ? g_yaheiRegular : g_segoeRegular;
        uiB = g_yaheiBold >= 0 ? g_yaheiBold : uiR;
    } else {
        uiR = g_segoeRegular >= 0 ? g_segoeRegular : g_yaheiRegular;
        uiB = g_segoeBold >= 0 ? g_segoeBold : uiR;
    }
    if (uiR < 0) uiR = FL_HELVETICA;
    if (uiB < 0) uiB = uiR;

    Fl::set_font(FL_HELVETICA, uiR);
    Fl::set_font(FL_HELVETICA_BOLD, uiB);
    Fl::set_font(FL_HELVETICA_ITALIC, uiR);
    Fl::set_font(FL_HELVETICA_BOLD_ITALIC, uiB);
    if (g_monoRegular >= 0 && g_monoRegular != FL_COURIER) {
        Fl::set_font(FL_COURIER, g_monoRegular);
        Fl::set_font(FL_COURIER_BOLD, g_monoBold);
    }
}

Fl_Font monoFont() {
    initFonts();
    return g_monoRegular >= 0 ? g_monoRegular : FL_COURIER;
}

} // namespace fs::ui
