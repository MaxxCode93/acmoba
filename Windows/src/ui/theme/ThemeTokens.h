#pragma once

#include <QColor>
#include <QString>

namespace fluxcopy::ui {

struct ThemePalette {
    bool isDark{true};

    QString bg0;
    QString bg1;
    QString bg2;
    QString bg3;
    QString bg4;

    QString border1;
    QString border2;
    QString borderGlow;

    QString cyan;
    QString cyanDim;
    QString mint;
    QString mintSoft;
    QString accentEnd;

    QString text1;
    QString text2;
    QString text3;
    QString text4;

    QString ok;
    QString warn;
    QString err;

    QString primaryBtnText;
    QString hoverRow;
    QString selectedRow;
    QString footerBg;
};

inline ThemePalette darkPalette() {
    ThemePalette p;
    p.isDark = true;
    p.bg0 = QStringLiteral("#050811");
    p.bg1 = QStringLiteral("#070B14");
    p.bg2 = QStringLiteral("#101829");
    p.bg3 = QStringLiteral("#162035");
    p.bg4 = QStringLiteral("#1D2A42");

    p.border1 = QStringLiteral("rgba(255, 255, 255, 14)");
    p.border2 = QStringLiteral("rgba(255, 255, 255, 23)");
    p.borderGlow = QStringLiteral("rgba(0, 229, 255, 72)");

    p.cyan = QStringLiteral("#00E5FF");
    p.cyanDim = QStringLiteral("#00B8CC");
    p.mint = QStringLiteral("#00F5B8");
    p.mintSoft = QStringLiteral("#64FFDA");
    p.accentEnd = QStringLiteral("#0EA5E9");

    p.text1 = QStringLiteral("#EAF2FF");
    p.text2 = QStringLiteral("#9AABC4");
    p.text3 = QStringLiteral("#5E7089");
    p.text4 = QStringLiteral("#3D4C61");

    p.ok = QStringLiteral("#00F5B8");
    p.warn = QStringLiteral("#FFB020");
    p.err = QStringLiteral("#FF5470");

    p.primaryBtnText = QStringLiteral("#05121A");
    p.hoverRow = QStringLiteral("#162035");
    p.selectedRow = QStringLiteral("rgba(0, 229, 255, 18)");
    p.footerBg = QStringLiteral("rgba(7, 11, 20, 140)");
    return p;
}

inline ThemePalette lightPalette() {
    ThemePalette p;
    p.isDark = false;
    p.bg0 = QStringLiteral("#EBF0F7");
    p.bg1 = QStringLiteral("#F7F9FD");
    p.bg2 = QStringLiteral("#FFFFFF");
    p.bg3 = QStringLiteral("#EDF2FA");
    p.bg4 = QStringLiteral("#DDE6F3");

    p.border1 = QStringLiteral("rgba(15, 30, 55, 18)");
    p.border2 = QStringLiteral("rgba(15, 30, 55, 30)");
    p.borderGlow = QStringLiteral("rgba(0, 153, 184, 96)");

    p.cyan = QStringLiteral("#0094B3");
    p.cyanDim = QStringLiteral("#007A94");
    p.mint = QStringLiteral("#00A87E");
    p.mintSoft = QStringLiteral("#059669");
    p.accentEnd = QStringLiteral("#0284C7");

    p.text1 = QStringLiteral("#0B1526");
    p.text2 = QStringLiteral("#42546E");
    p.text3 = QStringLiteral("#6E809B");
    p.text4 = QStringLiteral("#99A9BE");

    p.ok = QStringLiteral("#00A87E");
    p.warn = QStringLiteral("#D97706");
    p.err = QStringLiteral("#E11D48");

    p.primaryBtnText = QStringLiteral("#FFFFFF");
    p.hoverRow = QStringLiteral("#EDF2FA");
    p.selectedRow = QStringLiteral("rgba(0, 148, 179, 22)");
    p.footerBg = QStringLiteral("rgba(237, 242, 250, 210)");
    return p;
}

} // namespace fluxcopy::ui
