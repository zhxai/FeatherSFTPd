#include "app_window.h"
#include "ui_fonts.h"

#include <FL/Fl.H>

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    fs::ui::initFonts();

    fs::AppWindow window;
    window.show();
    return Fl::run();
}
