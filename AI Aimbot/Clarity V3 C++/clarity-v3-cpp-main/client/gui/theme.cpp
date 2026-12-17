#include "gui/theme.h"

#include <QFont>
#include <QFontDatabase>
#include <QStringList>

namespace clarity::gui::theme {
namespace {

QString wrap(const char* body) {
    return QStringLiteral(
               "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\" "
               "fill=\"none\" stroke=\"{c}\" stroke-width=\"1.8\" stroke-linecap=\"round\" "
               "stroke-linejoin=\"round\">") +
           QString::fromUtf8(body) + QStringLiteral("</svg>");
}

QString filled(const char* body) {
    return QStringLiteral(
               "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\" "
               "fill=\"{c}\" stroke=\"none\">") +
           QString::fromUtf8(body) + QStringLiteral("</svg>");
}

}  // namespace

QString fontFamily() {
    const QStringList families = QFontDatabase::families();
    for (const char* candidate : {"Poppins", "Inter", "Segoe UI"}) {
        if (families.contains(QString::fromLatin1(candidate))) {
            return QString::fromLatin1(candidate);
        }
    }
    return QStringLiteral("sans-serif");
}

// order matches the nav (oracle NAV_ITEMS): aim, input, visuals, misc, configs, settings
QString iconName(int index) {
    switch (index) {
        case 0:
            return wrap("<circle cx=\"12\" cy=\"12\" r=\"7.4\"/>"
                        "<circle cx=\"12\" cy=\"12\" r=\"3.4\"/>"
                        "<circle cx=\"12\" cy=\"12\" r=\"0.9\" fill=\"{c}\" stroke=\"none\"/>");
        case 1:
            return wrap("<rect x=\"6.8\" y=\"2.6\" width=\"10.4\" height=\"18.8\" rx=\"5.2\"/>"
                        "<path d=\"M12 3.2V9.4\"/>");
        case 2:
            return wrap("<path d=\"M2.8 12C6 7.2 9 5.4 12 5.4s6 1.8 9.2 6.6"
                        "C18 16.8 15 18.6 12 18.6S6 16.8 2.8 12Z\"/>"
                        "<circle cx=\"12\" cy=\"12\" r=\"2.7\"/>");
        case 3:
            return wrap("<path d=\"M8.4 7.2 4 12l4.4 4.8\"/>"
                        "<path d=\"M15.6 7.2 20 12l-4.4 4.8\"/>");
        case 4:
            return wrap("<path d=\"M3.6 7.2c0-1 .8-1.8 1.8-1.8h3.9l2.1 2.6h7.2"
                        "c1 0 1.8.8 1.8 1.8v7.4c0 1-.8 1.8-1.8 1.8H5.4"
                        "c-1 0-1.8-.8-1.8-1.8Z\"/>");
        case 5:
        default:
            return wrap("<path d=\"M4 7.4h16\"/><path d=\"M4 12h16\"/><path d=\"M4 16.6h16\"/>"
                        "<circle cx=\"9.2\" cy=\"7.4\" r=\"2\" fill=\"{c}\" stroke=\"none\"/>"
                        "<circle cx=\"14.8\" cy=\"12\" r=\"2\" fill=\"{c}\" stroke=\"none\"/>"
                        "<circle cx=\"7.6\" cy=\"16.6\" r=\"2\" fill=\"{c}\" stroke=\"none\"/>");
    }
}

QString gearIcon() {
    return filled(
        "<path d=\"M19.14 12.94c.04-.3.06-.61.06-.94 0-.32-.02-.64-.07-.94"
        "l2.03-1.58c.18-.14.23-.41.12-.61l-1.92-3.32c-.12-.22-.37-.29-.61-.22"
        "l-2.39.96c-.5-.38-1.03-.7-1.62-.94L14.4 2.81c-.04-.24-.24-.41-.5-.41"
        "h-3.84c-.24 0-.43.17-.47.41l-.36 2.54c-.59.24-1.13.57-1.62.94l-2.39-.96"
        "c-.22-.08-.47 0-.61.22L2.7 8.87c-.12.22-.07.47.12.61l2.03 1.58"
        "c-.05.3-.09.63-.09.94s.02.64.07.94l-2.03 1.58c-.18.14-.23.41-.12.61"
        "l1.92 3.32c.12.22.39.29.61.22l2.39-.96c.5.38 1.03.7 1.62.94l.36 2.54"
        "c.05.24.24.41.47.41h3.84c.24 0 .44-.17.47-.41l.36-2.54"
        "c.59-.24 1.13-.56 1.62-.94l2.39.96c.22.08.47 0 .61-.22l1.92-3.32"
        "c.12-.22.07-.47-.12-.61l-2.01-1.58zM12 15.6c-1.98 0-3.6-1.62-3.6-3.6"
        "s1.62-3.6 3.6-3.6 3.6 1.62 3.6 3.6-1.62 3.6-3.6 3.6z\"/>");
}

}  // namespace clarity::gui::theme
