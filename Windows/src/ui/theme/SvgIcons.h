#pragma once

#include <QColor>
#include <QIcon>
#include <QPixmap>
#include <QString>

namespace fluxcopy::ui {

class SvgIcons {
public:
    static QIcon icon(const QString& name, const QColor& strokeColor, int sizePx = 16);
    static QPixmap pixmap(const QString& name, const QColor& strokeColor, int sizePx = 16);
};

} // namespace fluxcopy::ui
