#include "core/win/WindowsIntegration.h"

#include <QCoreApplication>
#include <QDir>
#include <QProcess>
#include <QSettings>
#include <QWidget>

#ifdef _WIN32
#include <windows.h>
#include <dwmapi.h>
#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_SYSTEMBACKDROP_TYPE
#define DWMWA_SYSTEMBACKDROP_TYPE 38
#endif
#ifndef DWMSBT_AUTO
#define DWMSBT_AUTO 0
#endif
#ifndef DWMSBT_NONE
#define DWMSBT_NONE 1
#endif
#ifndef DWMSBT_MAINWINDOW
#define DWMSBT_MAINWINDOW 2
#endif
#endif

namespace fluxcopy::win {

namespace {

QString resolvedExePath(const QString& overridePath) {
    return overridePath.isEmpty()
        ? QDir::toNativeSeparators(QCoreApplication::applicationFilePath())
        : QDir::toNativeSeparators(overridePath);
}

} // namespace

bool WindowsIntegration::isAutostartEnabled() {
#ifdef _WIN32
    QSettings reg(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run"),
                  QSettings::NativeFormat);
    return reg.contains(QStringLiteral("FluxCopy"));
#else
    return false;
#endif
}

bool WindowsIntegration::setAutostartEnabled(bool enabled, const QString& exePath) {
#ifdef _WIN32
    QSettings reg(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run"),
                  QSettings::NativeFormat);
    if (enabled) {
        reg.setValue(QStringLiteral("FluxCopy"),
                     QStringLiteral("\"%1\" --tray").arg(resolvedExePath(exePath)));
    } else {
        reg.remove(QStringLiteral("FluxCopy"));
    }
    reg.sync();
    return reg.status() == QSettings::NoError;
#else
    Q_UNUSED(enabled);
    Q_UNUSED(exePath);
    return false;
#endif
}

bool WindowsIntegration::isContextMenuEnabled() {
#ifdef _WIN32
    QSettings reg(QStringLiteral("HKEY_CURRENT_USER\\Software\\Classes\\*\\shell\\FluxCopySend"),
                  QSettings::NativeFormat);
    return reg.contains(QStringLiteral("MUIVerb")) || reg.contains(QStringLiteral("."));
#else
    return false;
#endif
}

bool WindowsIntegration::setContextMenuEnabled(bool enabled, const QString& exePath) {
#ifdef _WIN32
    const QString exe = resolvedExePath(exePath);
    const QStringList bases = {
        QStringLiteral("HKEY_CURRENT_USER\\Software\\Classes\\*\\shell\\FluxCopySend"),
        QStringLiteral("HKEY_CURRENT_USER\\Software\\Classes\\Directory\\shell\\FluxCopySend")
    };

    for (const QString& base : bases) {
        if (enabled) {
            QSettings root(base, QSettings::NativeFormat);
            root.setValue(QStringLiteral("."), QStringLiteral("Enviar con FluxCopy"));
            root.setValue(QStringLiteral("MUIVerb"), QStringLiteral("Enviar con FluxCopy"));
            root.setValue(QStringLiteral("Icon"), QStringLiteral("\"%1\",0").arg(exe));
            root.setValue(QStringLiteral("MultiSelectModel"), QStringLiteral("Player"));
            root.sync();

            QSettings cmd(base + QStringLiteral("\\command"), QSettings::NativeFormat);
            cmd.setValue(QStringLiteral("."), QStringLiteral("\"%1\" --send \"%2\"").arg(exe, QStringLiteral("%1")));
            cmd.sync();
        } else {
            QSettings parent(base.section(QLatin1Char('\\'), 0, -2), QSettings::NativeFormat);
            parent.remove(QStringLiteral("FluxCopySend"));
            parent.sync();
        }
    }
    return true;
#else
    Q_UNUSED(enabled);
    Q_UNUSED(exePath);
    return false;
#endif
}

bool WindowsIntegration::isSystemLightTheme() {
#ifdef _WIN32
    QSettings reg(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"),
                  QSettings::NativeFormat);
    return reg.value(QStringLiteral("AppsUseLightTheme"), 0).toInt() != 0;
#else
    return false;
#endif
}

void WindowsIntegration::applyMicaAndTheme(QWidget* window, bool darkTheme, bool enableMica) {
#ifdef _WIN32
    if (!window) return;
    HWND hwnd = reinterpret_cast<HWND>(window->winId());
    if (!hwnd) return;

    const BOOL dark = darkTheme ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));

    const int backdrop = enableMica ? DWMSBT_MAINWINDOW : DWMSBT_NONE;
    DwmSetWindowAttribute(hwnd, DWMWA_SYSTEMBACKDROP_TYPE, &backdrop, sizeof(backdrop));
#else
    Q_UNUSED(window);
    Q_UNUSED(darkTheme);
    Q_UNUSED(enableMica);
#endif
}

void WindowsIntegration::revealInExplorer(const QString& localPath) {
#ifdef _WIN32
    QProcess::startDetached(QStringLiteral("explorer.exe"),
                            {QStringLiteral("/select,"), QDir::toNativeSeparators(localPath)});
#else
    Q_UNUSED(localPath);
#endif
}

} // namespace fluxcopy::win
