#include "ui/theme/ThemeManager.h"

#include "core/win/WindowsIntegration.h"

#include <QApplication>
#include <QFont>
#include <QGuiApplication>
#include <QStyleHints>
#include <QWidget>

namespace fluxcopy::ui {

ThemeManager::ThemeManager(app::AppConfig* config, QObject* parent)
    : QObject(parent), config_(config) {
    palette_ = darkPalette();
    connect(config_, &app::AppConfig::themeChanged, this, &ThemeManager::apply);
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    if (auto* hints = QGuiApplication::styleHints()) {
        connect(hints, &QStyleHints::colorSchemeChanged, this, [this]() {
            if (config_->themeMode() == app::ThemeMode::System) {
                apply();
            }
        });
    }
#endif
}

bool ThemeManager::resolveDarkMode() const {
    switch (config_->themeMode()) {
    case app::ThemeMode::Light:
        return false;
    case app::ThemeMode::Dark:
        return true;
    case app::ThemeMode::System:
    default:
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
        if (auto* hints = QGuiApplication::styleHints()) {
            const auto scheme = hints->colorScheme();
            if (scheme == Qt::ColorScheme::Light) return false;
            if (scheme == Qt::ColorScheme::Dark) return true;
        }
#endif
        return !win::WindowsIntegration::isSystemLightTheme();
    }
}

void ThemeManager::apply() {
    palette_ = resolveDarkMode() ? darkPalette() : lightPalette();

    if (auto* app = qobject_cast<QApplication*>(QCoreApplication::instance())) {
        QFont uiFont(QStringLiteral("Segoe UI Variable"));
        if (!uiFont.exactMatch()) uiFont = QFont(QStringLiteral("Segoe UI"));
        uiFont.setPointSize(10);
        app->setFont(uiFont);
        app->setStyleSheet(buildStylesheet());

        for (QWidget* w : app->topLevelWidgets()) {
            applyToWindow(w);
        }
    }
    emit paletteUpdated();
}

void ThemeManager::applyToWindow(QWidget* window) const {
    if (!window) return;
    win::WindowsIntegration::applyMicaAndTheme(window, palette_.isDark, config_->enableMica());
}

QString ThemeManager::buildStylesheet() const {
    const auto& p = palette_;
    return QStringLiteral(R"(
QWidget {
    color: %1;
    font-family: 'Segoe UI Variable', 'Segoe UI', sans-serif;
    font-size: 13px;
}
QWidget#SurfaceWindow, QFrame#SurfaceWindow {
    background-color: %2;
    border: 1px solid %3;
    border-radius: 14px;
}
QFrame#FlyoutRoot, QFrame#CompactRoot {
    background-color: %4;
    border: 1px solid %3;
    border-radius: 18px;
}
QFrame#TitleBar {
    background-color: %4;
    border-bottom: 1px solid %5;
    border-top-left-radius: 14px;
    border-top-right-radius: 14px;
}
QFrame#DeviceHeader, QFrame#NavBar, QFrame#Sidebar {
    background-color: %4;
    border-color: %5;
}
QFrame#DeviceHeader, QFrame#NavBar {
    border-bottom: 1px solid %5;
}
QFrame#Sidebar {
    border-right: 1px solid %5;
}
QFrame#TurboPanel {
    background-color: %4;
    border-top: 1px solid %5;
}
QFrame#CardBox, QFrame#SettingRow {
    background-color: %4;
    border: 1px solid %5;
    border-radius: 10px;
}
QFrame#CardBox:hover {
    background-color: %6;
    border-color: %3;
}
QFrame#ConflictBox {
    background-color: %15;
    border: 1px solid %16;
    border-radius: 10px;
}
QFrame#FooterBar {
    background-color: %7;
    border-top: 1px solid %5;
}
QLabel#MutedText {
    color: %8;
}
QLabel#DimText {
    color: %9;
}
QLabel#MonoText {
    font-family: 'Cascadia Code', 'Consolas', monospace;
}
QLabel#AccentText {
    color: %10;
    font-weight: 600;
}
QLabel#BigSpeedLabel {
    font-family: 'Cascadia Code', 'Consolas', monospace;
    font-size: 38px;
    font-weight: 700;
    color: %10;
}
QLineEdit {
    background-color: %2;
    border: 1px solid %3;
    border-radius: 9px;
    padding: 5px 10px;
    color: %1;
    selection-background-color: %10;
    selection-color: %11;
}
QLineEdit:focus {
    border-color: %12;
}
QPushButton {
    background-color: %6;
    border: 1px solid %3;
    border-radius: 9px;
    padding: 6px 13px;
    color: %1;
    font-weight: 500;
}
QPushButton:hover {
    background-color: %13;
    border-color: %12;
}
QPushButton#PrimaryBtn {
    background: qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 %14, stop:0.55 %10, stop:1 %17);
    border: none;
    color: %11;
    font-weight: 600;
}
QPushButton#PrimaryBtn:hover {
    background: qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 %10, stop:1 %14);
}
QPushButton#GhostBtn {
    background-color: transparent;
    border: 1px solid transparent;
    color: %8;
}
QPushButton#GhostBtn:hover {
    background-color: %6;
    color: %1;
}
QPushButton#IconBtn, QPushButton#WinBtn {
    background-color: transparent;
    border: 1px solid transparent;
    border-radius: 7px;
    padding: 4px;
    color: %8;
}
QPushButton#IconBtn:hover, QPushButton#WinBtn:hover {
    background-color: %6;
    color: %1;
    border-color: %5;
}
QPushButton#WinCloseBtn {
    background-color: transparent;
    border: none;
    border-radius: 6px;
    color: %8;
}
QPushButton#WinCloseBtn:hover {
    background-color: #B02A3C;
    color: #FFFFFF;
}
QPushButton#QuickNavBtn {
    text-align: left;
    background-color: transparent;
    border: none;
    border-radius: 6px;
    padding: 7px 10px;
    color: %8;
}
QPushButton#QuickNavBtn:hover {
    background-color: %6;
    color: %1;
}
QPushButton#QuickNavBtn[active="true"] {
    background-color: %18;
    color: %10;
    font-weight: 600;
}
QTreeView, QListView {
    background-color: %2;
    border: none;
    outline: none;
    alternate-background-color: %2;
}
QTreeView::item, QListView::item {
    height: 38px;
    padding: 2px 6px;
    border-bottom: 1px solid %5;
}
QTreeView::item:hover, QListView::item:hover {
    background-color: %6;
}
QTreeView::item:selected, QListView::item:selected {
    background-color: %18;
    color: %10;
}
QHeaderView::section {
    background-color: %2;
    color: %9;
    border: none;
    border-bottom: 1px solid %5;
    padding: 6px 8px;
    font-size: 11px;
    font-weight: 600;
    text-transform: uppercase;
}
QScrollBar:vertical {
    background: transparent;
    width: 9px;
    margin: 2px;
}
QScrollBar::handle:vertical {
    background: %13;
    border-radius: 4px;
    min-height: 24px;
}
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {
    height: 0px;
}
QMenu {
    background-color: %4;
    border: 1px solid %3;
    border-radius: 10px;
    padding: 5px;
}
QMenu::item {
    padding: 7px 16px;
    border-radius: 6px;
}
QMenu::item:selected {
    background-color: %6;
    color: %10;
}
)")
        .arg(p.text1,        // %1
             p.bg1,          // %2
             p.border2,      // %3
             p.bg2,          // %4
             p.border1,      // %5
             p.bg3,          // %6
             p.footerBg,     // %7
             p.text2,        // %8
             p.text3,        // %9
             p.cyan,         // %10
             p.primaryBtnText, // %11
             p.borderGlow,   // %12
             p.bg4,          // %13
             p.mint,         // %14
             p.isDark ? QStringLiteral("rgba(255,176,32,16)") : QStringLiteral("rgba(217,119,6,18)"), // %15
             p.isDark ? QStringLiteral("rgba(255,176,32,68)") : QStringLiteral("rgba(217,119,6,72)"), // %16
             p.accentEnd,    // %17
             p.selectedRow); // %18
}

} // namespace fluxcopy::ui
