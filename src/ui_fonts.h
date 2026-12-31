#pragma once

#include <FL/Fl.H>
#include <string>

namespace fs::ui {

// Scans installed system fonts and locates the UI / CJK / monospace faces.
void initFonts();

// Maps FLTK stock fonts (FL_HELVETICA etc.) to the face appropriate for the
// given UI language. Chinese uses Microsoft YaHei UI; other languages use
// Segoe UI. Safe to call repeatedly after changing the language.
void applyLanguageFont(const std::string& languageCode);

// Resolved monospace face for the log view.
Fl_Font monoFont();

} // namespace fs::ui
