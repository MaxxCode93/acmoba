#include "ui/widgets/FramelessWindow.h"

#include "ui/theme/SvgIcons.h"
#include "ui/theme/ThemeManager.h"

#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPushButton>
#include <QVBoxLayout>

namespace fluxcopy::ui {

FramelessWindow::FramelessWindow(ThemeManager* theme, bool showMinMax, QWidget* parent)
    : QWidget(parent), theme_(theme) {
    setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowMinimizeButtonHint | Qt::WindowMaximizeButtonHint);
    setAttribute(Qt::WA_TranslucentBackground, true);

    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);

    container_ = new QFrame(this);
    container_->setObjectName(QStringLiteral("SurfaceWindow"));
    outer->addWidget(container_);

    auto* root = new QVBoxLayout(container_);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    titleBar_ = new QFrame(container_);
    titleBar_->setObjectName(QStringLiteral("TitleBar"));
    titleBar_->setFixedHeight(44);
    titleBar_->installEventFilter(this);

    auto* tbLayout = new QHBoxLayout(titleBar_);
    tbLayout->setContentsMargins(14, 0, 10, 0);
    tbLayout->setSpacing(10);

    auto* logoFrame = new QFrame(titleBar_);
    logoFrame->setFixedSize(24, 24);
    logoFrame->setStyleSheet(QStringLiteral(
        "background: qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 #0B1324, stop:1 #162035);"
        "border: 1px solid rgba(0, 229, 255, 90);"
        "border-radius: 7px;"));
    auto* logoLay = new QHBoxLayout(logoFrame);
    logoLay->setContentsMargins(3, 3, 3, 3);
    auto* svgLogo = new QLabel(logoFrame);
    svgLogo->setStyleSheet(QStringLiteral("background: transparent; border: none;"));
    svgLogo->setAlignment(Qt::AlignCenter);
    svgLogo->setPixmap(SvgIcons::renderResource(QStringLiteral(":/icons/fluxcopy_mark.svg"), 16));
    logoLay->addWidget(svgLogo);

    titleLabel_ = new QLabel(QStringLiteral("<b>FluxCopy</b>"), titleBar_);
    titleLabel_->setTextFormat(Qt::RichText);

    tbLayout->addWidget(logoFrame);
    tbLayout->addWidget(titleLabel_, 1);

    if (showMinMax) {
        minBtn_ = new QPushButton(titleBar_);
        minBtn_->setObjectName(QStringLiteral("WinBtn"));
        minBtn_->setFixedSize(34, 28);
        connect(minBtn_, &QPushButton::clicked, this, &QWidget::showMinimized);

        maxBtn_ = new QPushButton(titleBar_);
        maxBtn_->setObjectName(QStringLiteral("WinBtn"));
        maxBtn_->setFixedSize(34, 28);
        connect(maxBtn_, &QPushButton::clicked, this, [this]() {
            if (isMaximized()) showNormal();
            else showMaximized();
        });

        tbLayout->addWidget(minBtn_);
        tbLayout->addWidget(maxBtn_);
    }

    closeBtn_ = new QPushButton(titleBar_);
    closeBtn_->setObjectName(QStringLiteral("WinCloseBtn"));
    closeBtn_->setFixedSize(34, 28);
    connect(closeBtn_, &QPushButton::clicked, this, &QWidget::close);
    tbLayout->addWidget(closeBtn_);

    root->addWidget(titleBar_);

    auto* bodyWidget = new QWidget(container_);
    contentLayout_ = new QVBoxLayout(bodyWidget);
    contentLayout_->setContentsMargins(0, 0, 0, 0);
    contentLayout_->setSpacing(0);
    root->addWidget(bodyWidget, 1);

    updateTitlebarIcons();
    if (theme_) {
        connect(theme_, &ThemeManager::paletteUpdated, this, &FramelessWindow::updateTitlebarIcons);
    }
}

void FramelessWindow::setWindowTitleText(const QString& boldPrefix, const QString& subtitle) {
    setWindowTitle(subtitle.isEmpty() ? boldPrefix : QStringLiteral("%1 · %2").arg(boldPrefix, subtitle));
    if (subtitle.isEmpty()) {
        titleLabel_->setText(QStringLiteral("<b>%1</b>").arg(boldPrefix.toHtmlEscaped()));
    } else {
        titleLabel_->setText(QStringLiteral("<b>%1</b> <span style='opacity:0.75'>· %2</span>")
                                 .arg(boldPrefix.toHtmlEscaped(), subtitle.toHtmlEscaped()));
    }
}

void FramelessWindow::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    if (theme_) theme_->applyToWindow(this);
}

bool FramelessWindow::eventFilter(QObject* obj, QEvent* event) {
    if (obj == titleBar_) {
        if (event->type() == QEvent::MouseButtonPress) {
            auto* me = static_cast<QMouseEvent*>(event);
            if (me->button() == Qt::LeftButton) {
                dragging_ = true;
                dragOffset_ = me->globalPosition().toPoint() - frameGeometry().topLeft();
                return true;
            }
        } else if (event->type() == QEvent::MouseMove && dragging_) {
            auto* me = static_cast<QMouseEvent*>(event);
            if (isMaximized()) showNormal();
            move(me->globalPosition().toPoint() - dragOffset_);
            return true;
        } else if (event->type() == QEvent::MouseButtonRelease) {
            dragging_ = false;
            return true;
        } else if (event->type() == QEvent::MouseButtonDblClick && maxBtn_) {
            if (isMaximized()) showNormal();
            else showMaximized();
            return true;
        }
    }
    return QWidget::eventFilter(obj, event);
}

void FramelessWindow::updateTitlebarIcons() {
    const QColor iconColor = theme_ ? QColor(theme_->palette().text2) : QColor(QStringLiteral("#9AABC4"));
    if (minBtn_) minBtn_->setIcon(SvgIcons::icon(QStringLiteral("min"), iconColor, 12));
    if (maxBtn_) maxBtn_->setIcon(SvgIcons::icon(QStringLiteral("max"), iconColor, 12));
    if (closeBtn_) closeBtn_->setIcon(SvgIcons::icon(QStringLiteral("close"), iconColor, 12));
    if (theme_ && isVisible()) theme_->applyToWindow(this);
}

} // namespace fluxcopy::ui
