#include "ui/widgets/CustomControls.h"

#include "ui/theme/ThemeManager.h"

#include <QFontMetrics>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <algorithm>

namespace fluxcopy::ui {

ToggleSwitch::ToggleSwitch(ThemeManager* theme, bool checked, QWidget* parent)
    : QWidget(parent), theme_(theme), checked_(checked) {
    setFixedSize(36, 20);
    setCursor(Qt::PointingHandCursor);
    if (theme_) {
        connect(theme_, &ThemeManager::paletteUpdated, this, QOverload<>::of(&QWidget::update));
    }
}

void ToggleSwitch::setChecked(bool checked, bool emitSignal) {
    if (checked_ == checked) return;
    checked_ = checked;
    update();
    if (emitSignal) emit toggled(checked_);
}

void ToggleSwitch::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && rect().contains(event->pos())) {
        setChecked(!checked_, true);
    }
    QWidget::mouseReleaseEvent(event);
}

void ToggleSwitch::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    const auto pal = theme_ ? theme_->palette() : darkPalette();
    const QRectF r = rect().adjusted(1, 1, -1, -1);

    QColor bg = checked_ ? QColor(pal.cyan) : QColor(pal.bg4);
    if (checked_) bg.setAlpha(pal.isDark ? 56 : 48);
    const QColor border = checked_ ? QColor(pal.cyan) : QColor(pal.text4);
    const QColor knob = checked_ ? QColor(pal.cyan) : QColor(pal.text3);

    p.setPen(QPen(border, 1.0));
    p.setBrush(bg);
    p.drawRoundedRect(r, r.height() / 2.0, r.height() / 2.0);

    const qreal d = 13.0;
    const qreal x = checked_ ? (width() - d - 3.5) : 3.5;
    const qreal y = (height() - d) / 2.0;
    p.setPen(Qt::NoPen);
    p.setBrush(knob);
    p.drawEllipse(QRectF(x, y, d, d));
}

SegmentedControl::SegmentedControl(ThemeManager* theme, const QStringList& labels, QWidget* parent)
    : QWidget(parent), theme_(theme) {
    auto* lay = new QHBoxLayout(this);
    lay->setContentsMargins(3, 3, 3, 3);
    lay->setSpacing(2);

    for (int i = 0; i < labels.size(); ++i) {
        auto* btn = new QPushButton(labels[i], this);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setFlat(true);
        connect(btn, &QPushButton::clicked, this, [this, i]() { setCurrentIndex(i, true); });
        lay->addWidget(btn);
        buttons_.push_back(btn);
    }

    refreshStyles();
    if (theme_) {
        connect(theme_, &ThemeManager::paletteUpdated, this, &SegmentedControl::refreshStyles);
    }
}

void SegmentedControl::setCurrentIndex(int index, bool emitSignal) {
    if (index < 0 || index >= static_cast<int>(buttons_.size())) return;
    currentIndex_ = index;
    refreshStyles();
    if (emitSignal) emit currentIndexChanged(index);
}

void SegmentedControl::refreshStyles() {
    const auto pal = theme_ ? theme_->palette() : darkPalette();
    setStyleSheet(QStringLiteral("SegmentedControl { background: %1; border: 1px solid %2; border-radius: 7px; }")
                      .arg(pal.bg1, pal.border2));

    for (size_t i = 0; i < buttons_.size(); ++i) {
        const bool active = static_cast<int>(i) == currentIndex_;
        buttons_[i]->setStyleSheet(
            active
                ? QStringLiteral("QPushButton { background: %1; color: %2; border: none; border-radius: 5px; "
                                 "padding: 4px 10px; font-family: 'Cascadia Code', monospace; font-size: 11px; font-weight: 700; }")
                      .arg(pal.cyan, pal.primaryBtnText)
                : QStringLiteral("QPushButton { background: transparent; color: %1; border: none; border-radius: 5px; "
                                 "padding: 4px 10px; font-family: 'Cascadia Code', monospace; font-size: 11px; font-weight: 600; }"
                                 "QPushButton:hover { color: %2; }")
                      .arg(pal.text3, pal.text1));
    }
}

BadgeLabel::BadgeLabel(ThemeManager* theme, Kind kind, const QString& text, bool showDot, QWidget* parent)
    : QWidget(parent), theme_(theme), kind_(kind), text_(text), showDot_(showDot) {
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    if (theme_) {
        connect(theme_, &ThemeManager::paletteUpdated, this, QOverload<>::of(&QWidget::update));
    }
}

void BadgeLabel::setBadge(Kind kind, const QString& text, bool showDot) {
    kind_ = kind;
    text_ = text;
    showDot_ = showDot;
    updateGeometry();
    update();
}

QSize BadgeLabel::sizeHint() const {
    QFont f(QStringLiteral("Cascadia Code"));
    f.setPixelSize(11);
    f.setBold(true);
    const QFontMetrics fm(f);
    const int extra = showDot_ ? 12 : 0;
    return QSize(fm.horizontalAdvance(text_) + 18 + extra, 22);
}

void BadgeLabel::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const auto pal = theme_ ? theme_->palette() : darkPalette();

    QColor fg(pal.cyan);
    if (kind_ == Kind::Wifi) fg = QColor(pal.mint);
    else if (kind_ == Kind::Warn) fg = QColor(pal.warn);
    else if (kind_ == Kind::Lifecycle) fg = QColor(pal.text2);

    QColor bg = fg;
    bg.setAlpha(kind_ == Kind::Lifecycle ? 16 : 26);
    QColor bd = fg;
    bd.setAlpha(kind_ == Kind::Lifecycle ? 40 : 75);

    const QRectF r = rect().adjusted(0.5, 0.5, -0.5, -0.5);
    p.setPen(QPen(bd, 1.0));
    p.setBrush(bg);
    p.drawRoundedRect(r, 5, 5);

    int textLeft = 9;
    if (showDot_) {
        p.setPen(Qt::NoPen);
        p.setBrush(kind_ == Kind::Warn ? QColor(pal.warn) : QColor(pal.ok));
        p.drawEllipse(QRectF(8, (height() - 6) / 2.0, 6, 6));
        textLeft = 19;
    }

    QFont f(QStringLiteral("Cascadia Code"));
    f.setPixelSize(11);
    f.setBold(true);
    p.setFont(f);
    p.setPen(fg);
    p.drawText(QRect(textLeft, 0, width() - textLeft - 7, height()), Qt::AlignVCenter | Qt::AlignLeft, text_);
}

GradientProgressBar::GradientProgressBar(ThemeManager* theme, int heightPx, QWidget* parent)
    : QWidget(parent), theme_(theme) {
    setFixedHeight(heightPx);
    if (theme_) {
        connect(theme_, &ThemeManager::paletteUpdated, this, QOverload<>::of(&QWidget::update));
    }
}

void GradientProgressBar::setProgress(double ratio) {
    ratio_ = std::clamp(ratio, 0.0, 1.0);
    update();
}

void GradientProgressBar::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const auto pal = theme_ ? theme_->palette() : darkPalette();
    const qreal r = height() / 2.0;

    p.setPen(Qt::NoPen);
    p.setBrush(QColor(pal.bg4));
    p.drawRoundedRect(rect(), r, r);

    if (ratio_ > 0.005) {
        const qreal fw = std::max<qreal>(height(), width() * ratio_);
        QLinearGradient grad(0, 0, fw, 0);
        grad.setColorAt(0.0, QColor(pal.mint));
        grad.setColorAt(1.0, QColor(pal.cyan));
        p.setBrush(grad);
        p.drawRoundedRect(QRectF(0, 0, fw, height()), r, r);
    }
}

SparklineWidget::SparklineWidget(ThemeManager* theme, bool fillArea, QWidget* parent)
    : QWidget(parent), theme_(theme), fillArea_(fillArea) {
    setMinimumHeight(32);
    if (theme_) {
        connect(theme_, &ThemeManager::paletteUpdated, this, QOverload<>::of(&QWidget::update));
    }
}

void SparklineWidget::setSamples(const std::vector<double>& samples) {
    samples_ = samples;
    update();
}

void SparklineWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const auto pal = theme_ ? theme_->palette() : darkPalette();

    if (samples_.size() < 2) return;

    double maxVal = 10.0;
    for (double v : samples_) {
        if (v > maxVal) maxVal = v;
    }
    maxVal *= 1.15;

    const qreal w = width();
    const qreal h = height();
    const qreal padY = 3.0;

    QPainterPath linePath;
    for (size_t i = 0; i < samples_.size(); ++i) {
        const qreal x = (w * static_cast<qreal>(i)) / static_cast<qreal>(samples_.size() - 1);
        const qreal norm = std::clamp(samples_[i] / maxVal, 0.0, 1.0);
        const qreal y = h - padY - norm * (h - padY * 2.0);
        if (i == 0) linePath.moveTo(x, y);
        else linePath.lineTo(x, y);
    }

    if (fillArea_) {
        QPainterPath areaPath = linePath;
        areaPath.lineTo(w, h);
        areaPath.lineTo(0, h);
        areaPath.closeSubpath();

        QLinearGradient fillGrad(0, 0, 0, h);
        QColor top(pal.cyan);
        top.setAlpha(85);
        QColor bot(pal.cyan);
        bot.setAlpha(0);
        fillGrad.setColorAt(0.0, top);
        fillGrad.setColorAt(1.0, bot);
        p.fillPath(areaPath, fillGrad);
    }

    QLinearGradient strokeGrad(0, 0, w, 0);
    strokeGrad.setColorAt(0.0, QColor(pal.mint));
    strokeGrad.setColorAt(1.0, QColor(pal.cyan));
    p.setPen(QPen(QBrush(strokeGrad), 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPath(linePath);
}

} // namespace fluxcopy::ui
