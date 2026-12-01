#pragma once

#include <QColor>
#include <QString>
#include <QStringList>
#include <QWidget>
#include <vector>

class QPushButton;

namespace fluxcopy::ui {

class ThemeManager;

class ToggleSwitch : public QWidget {
    Q_OBJECT
public:
    explicit ToggleSwitch(ThemeManager* theme, bool checked = false, QWidget* parent = nullptr);

    bool isChecked() const noexcept { return checked_; }
    void setChecked(bool checked, bool emitSignal = false);

signals:
    void toggled(bool checked);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    ThemeManager* theme_{nullptr};
    bool checked_{false};
};

class SegmentedControl : public QWidget {
    Q_OBJECT
public:
    explicit SegmentedControl(ThemeManager* theme, const QStringList& labels, QWidget* parent = nullptr);

    int currentIndex() const noexcept { return currentIndex_; }
    void setCurrentIndex(int index, bool emitSignal = false);

signals:
    void currentIndexChanged(int index);

private slots:
    void refreshStyles();

private:
    ThemeManager* theme_{nullptr};
    std::vector<QPushButton*> buttons_;
    int currentIndex_{0};
};

class BadgeLabel : public QWidget {
    Q_OBJECT
public:
    enum class Kind {
        Usb,
        Wifi,
        Warn,
        Lifecycle
    };

    explicit BadgeLabel(ThemeManager* theme, Kind kind, const QString& text, bool showDot = false, QWidget* parent = nullptr);
    void setBadge(Kind kind, const QString& text, bool showDot = false);

protected:
    void paintEvent(QPaintEvent* event) override;
    QSize sizeHint() const override;

private:
    ThemeManager* theme_{nullptr};
    Kind kind_{Kind::Usb};
    QString text_;
    bool showDot_{false};
};

class GradientProgressBar : public QWidget {
    Q_OBJECT
public:
    explicit GradientProgressBar(ThemeManager* theme, int heightPx = 5, QWidget* parent = nullptr);

    void setProgress(double ratio);
    double progress() const noexcept { return ratio_; }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    ThemeManager* theme_{nullptr};
    double ratio_{0.0};
};

class SparklineWidget : public QWidget {
    Q_OBJECT
public:
    explicit SparklineWidget(ThemeManager* theme, bool fillArea = true, QWidget* parent = nullptr);

    void setSamples(const std::vector<double>& samples);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    ThemeManager* theme_{nullptr};
    bool fillArea_{true};
    std::vector<double> samples_;
};

} // namespace fluxcopy::ui
