#pragma once

#include "app/AppConfig.h"
#include "ui/theme/ThemeTokens.h"

#include <QObject>
#include <QString>

class QWidget;

namespace fluxcopy::ui {

class ThemeManager : public QObject {
    Q_OBJECT
public:
    explicit ThemeManager(app::AppConfig* config, QObject* parent = nullptr);

    void apply();
    void applyToWindow(QWidget* window) const;

    const ThemePalette& palette() const noexcept { return palette_; }
    bool isDark() const noexcept { return palette_.isDark; }
    QString buildStylesheet() const;

signals:
    void paletteUpdated();

private:
    bool resolveDarkMode() const;

    app::AppConfig* config_{nullptr};
    ThemePalette palette_;
};

} // namespace fluxcopy::ui
