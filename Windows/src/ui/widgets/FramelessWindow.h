#pragma once

#include <QPoint>
#include <QWidget>

class QFrame;
class QHBoxLayout;
class QLabel;
class QPushButton;
class QVBoxLayout;

namespace fluxcopy::ui {

class ThemeManager;

class FramelessWindow : public QWidget {
    Q_OBJECT
public:
    explicit FramelessWindow(ThemeManager* theme, bool showMinMax = true, QWidget* parent = nullptr);

    void setWindowTitleText(const QString& boldPrefix, const QString& subtitle);
    QVBoxLayout* contentLayout() { return contentLayout_; }

protected:
    void showEvent(QShowEvent* event) override;
    bool eventFilter(QObject* obj, QEvent* event) override;

private slots:
    void updateTitlebarIcons();

private:
    ThemeManager* theme_{nullptr};
    QFrame* container_{nullptr};
    QFrame* titleBar_{nullptr};
    QLabel* titleLabel_{nullptr};
    QPushButton* minBtn_{nullptr};
    QPushButton* maxBtn_{nullptr};
    QPushButton* closeBtn_{nullptr};
    QVBoxLayout* contentLayout_{nullptr};

    bool dragging_{false};
    QPoint dragOffset_;
};

} // namespace fluxcopy::ui
