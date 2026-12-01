#pragma once

#include <QIcon>
#include <QString>

namespace fluxcopy::ui {

class ThemeManager;

class FileIconProvider {
public:
    static QIcon iconForEntry(const QString& fileName, bool isDirectory, const ThemeManager* theme);
};

} // namespace fluxcopy::ui
