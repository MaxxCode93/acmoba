#pragma once

#include <QString>

class QWidget;

namespace fluxcopy::win {

class WindowsIntegration {
public:
    static bool isAutostartEnabled();
    static bool setAutostartEnabled(bool enabled, const QString& exePath = {});

    static bool isContextMenuEnabled();
    static bool setContextMenuEnabled(bool enabled, const QString& exePath = {});

    static bool isSystemLightTheme();
    static void applyMicaAndTheme(QWidget* window, bool darkTheme, bool enableMica);
    static void revealInExplorer(const QString& localPath);
};

} // namespace fluxcopy::win
