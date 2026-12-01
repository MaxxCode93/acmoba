#include "ui/surfaces/TurboQueuePanel.h"

#include "ui/surfaces/ExplorerFileModel.h"
#include "ui/theme/SvgIcons.h"
#include "ui/theme/ThemeManager.h"
#include "ui/widgets/CustomControls.h"

#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

namespace fluxcopy::ui {

namespace {

QString formatEta(int seconds) {
    if (seconds <= 0) return QStringLiteral("00:00");
    const int mins = seconds / 60;
    const int secs = seconds % 60;
    return QStringLiteral("%1:%2").arg(mins, 2, 10, QLatin1Char('0')).arg(secs, 2, 10, QLatin1Char('0'));
}

} // namespace

TurboQueuePanel::TurboQueuePanel(ThemeManager* theme, QWidget* parent)
    : QFrame(parent), theme_(theme) {
    setObjectName(QStringLiteral("TurboPanel"));

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto* header = new QWidget(this);
    header->setFixedHeight(40);
    auto* hLay = new QHBoxLayout(header);
    hLay->setContentsMargins(14, 0, 12, 0);
    hLay->setSpacing(12);

    auto* icon = new QLabel(header);
    icon->setPixmap(SvgIcons::pixmap(QStringLiteral("bolt"), QColor(theme_->palette().cyan), 14));
    auto* title = new QLabel(QStringLiteral("COLA TURBO"), header);
    title->setObjectName(QStringLiteral("AccentText"));
    title->setStyleSheet(QStringLiteral("font-size: 11px; letter-spacing: 0.5px;"));

    speedLbl_ = new QLabel(QStringLiteral("0.0 MB/s"), header);
    speedLbl_->setObjectName(QStringLiteral("MonoText"));
    speedLbl_->setStyleSheet(QStringLiteral("font-size: 12px; font-weight: 700; color: %1;").arg(theme_->palette().cyan));

    filesLbl_ = new QLabel(QStringLiteral("0/0 arch"), header);
    filesLbl_->setObjectName(QStringLiteral("MutedText"));
    filesLbl_->setStyleSheet(QStringLiteral("font-family: 'Cascadia Code', monospace; font-size: 11px;"));

    totalProgress_ = new GradientProgressBar(theme_, 5, header);
    totalProgress_->setFixedWidth(120);

    etaLbl_ = new QLabel(QStringLiteral("00:00 ETA"), header);
    etaLbl_->setObjectName(QStringLiteral("DimText"));
    etaLbl_->setStyleSheet(QStringLiteral("font-family: 'Cascadia Code', monospace; font-size: 11px;"));

    pauseBtn_ = new QPushButton(header);
    pauseBtn_->setObjectName(QStringLiteral("IconBtn"));
    pauseBtn_->setFixedSize(28, 28);
    pauseBtn_->setToolTip(QStringLiteral("Pausar / Reanudar"));
    connect(pauseBtn_, &QPushButton::clicked, this, &TurboQueuePanel::pauseResumeRequested);

    cancelBtn_ = new QPushButton(header);
    cancelBtn_->setObjectName(QStringLiteral("IconBtn"));
    cancelBtn_->setFixedSize(28, 28);
    cancelBtn_->setToolTip(QStringLiteral("Cancelar cola"));
    connect(cancelBtn_, &QPushButton::clicked, this, &TurboQueuePanel::cancelRequested);

    collapseBtn_ = new QPushButton(header);
    collapseBtn_->setObjectName(QStringLiteral("IconBtn"));
    collapseBtn_->setFixedSize(28, 28);
    collapseBtn_->setToolTip(QStringLiteral("Contraer / Expandir"));
    connect(collapseBtn_, &QPushButton::clicked, this, [this]() { setCollapsed(!collapsed_); });

    hLay->addWidget(icon);
    hLay->addWidget(title);
    hLay->addStretch();
    hLay->addWidget(speedLbl_);
    hLay->addWidget(filesLbl_);
    hLay->addWidget(totalProgress_);
    hLay->addWidget(etaLbl_);
    hLay->addWidget(pauseBtn_);
    hLay->addWidget(cancelBtn_);
    hLay->addWidget(collapseBtn_);
    root->addWidget(header);

    bodyContainer_ = new QWidget(this);
    auto* bLay = new QVBoxLayout(bodyContainer_);
    bLay->setContentsMargins(0, 0, 0, 0);
    bLay->setSpacing(0);

    auto* tabsRow = new QWidget(bodyContainer_);
    tabsRow->setFixedHeight(32);
    tabsRow->setStyleSheet(QStringLiteral("border-top: 1px solid %1; border-bottom: 1px solid %1;")
                               .arg(theme_->palette().border1));
    auto* tLay = new QHBoxLayout(tabsRow);
    tLay->setContentsMargins(14, 0, 14, 0);
    tLay->setSpacing(6);

    tabActive_ = new QPushButton(QStringLiteral("En curso (0)"), tabsRow);
    tabHistory_ = new QPushButton(QStringLiteral("Historial (0)"), tabsRow);
    tabFailed_ = new QPushButton(QStringLiteral("Fallidos (0)"), tabsRow);

    auto bindTab = [this](QPushButton* b, int idx) {
        b->setFlat(true);
        b->setCursor(Qt::PointingHandCursor);
        connect(b, &QPushButton::clicked, this, [this, idx]() {
            activeTab_ = idx;
            refreshTabStyles();
            rebuildRows();
        });
    };
    bindTab(tabActive_, 0);
    bindTab(tabHistory_, 1);
    bindTab(tabFailed_, 2);

    tLay->addWidget(tabActive_);
    tLay->addWidget(tabHistory_);
    tLay->addWidget(tabFailed_);
    tLay->addStretch();
    bLay->addWidget(tabsRow);

    auto* sparkWrap = new QWidget(bodyContainer_);
    sparkWrap->setFixedHeight(48);
    auto* sLay = new QHBoxLayout(sparkWrap);
    sLay->setContentsMargins(14, 6, 14, 4);
    sparkline_ = new SparklineWidget(theme_, true, sparkWrap);
    sLay->addWidget(sparkline_);
    bLay->addWidget(sparkWrap);

    auto* scroll = new QScrollArea(bodyContainer_);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setFixedHeight(124);
    scroll->setStyleSheet(QStringLiteral("background: transparent;"));

    auto* rowsHost = new QWidget(scroll);
    rowsLayout_ = new QVBoxLayout(rowsHost);
    rowsLayout_->setContentsMargins(14, 2, 14, 10);
    rowsLayout_->setSpacing(4);
    rowsLayout_->addStretch();
    scroll->setWidget(rowsHost);

    bLay->addWidget(scroll);
    root->addWidget(bodyContainer_);

    refreshTabStyles();
    connect(theme_, &ThemeManager::paletteUpdated, this, &TurboQueuePanel::refreshTabStyles);
}

void TurboQueuePanel::setCollapsed(bool collapsed) {
    collapsed_ = collapsed;
    bodyContainer_->setVisible(!collapsed_);
    refreshTabStyles();
}

void TurboQueuePanel::updateSnapshot(const transfer::QueueSnapshot& snap, const std::vector<double>& sparkSamples) {
    lastSnapshot_ = snap;
    const double mbps = snap.combinedBytesPerSec / (1024.0 * 1024.0);
    speedLbl_->setText(QStringLiteral("%1 MB/s").arg(mbps, 0, 'f', 1));
    filesLbl_->setText(QStringLiteral("%1/%2 arch").arg(snap.completedFiles).arg(snap.totalFiles));
    etaLbl_->setText(QStringLiteral("%1 ETA").arg(formatEta(snap.etaSeconds)));

    const double ratio = (snap.totalBytes > 0)
        ? static_cast<double>(snap.transferredBytes) / static_cast<double>(snap.totalBytes)
        : 0.0;
    totalProgress_->setProgress(ratio);
    sparkline_->setSamples(sparkSamples);

    tabActive_->setText(QStringLiteral("En curso (%1)").arg(snap.activeFiles));
    tabHistory_->setText(QStringLiteral("Historial (%1)").arg(snap.recentHistory.size()));
    tabFailed_->setText(QStringLiteral("Fallidos (%1)").arg(snap.failedItems.size()));

    const QColor icColor(theme_->palette().text2);
    pauseBtn_->setIcon(SvgIcons::icon(snap.paused ? QStringLiteral("play") : QStringLiteral("pause"), icColor, 13));
    rebuildRows();
}

void TurboQueuePanel::refreshTabStyles() {
    const auto& pal = theme_->palette();
    const QColor icColor(pal.text2);
    pauseBtn_->setIcon(SvgIcons::icon(lastSnapshot_.paused ? QStringLiteral("play") : QStringLiteral("pause"), icColor, 13));
    cancelBtn_->setIcon(SvgIcons::icon(QStringLiteral("close"), icColor, 13));
    collapseBtn_->setIcon(SvgIcons::icon(collapsed_ ? QStringLiteral("chevron_up") : QStringLiteral("chevron_down"), icColor, 13));
    speedLbl_->setStyleSheet(QStringLiteral("font-size: 12px; font-weight: 700; color: %1;").arg(pal.cyan));

    auto styleTab = [&pal](QPushButton* b, bool active) {
        b->setStyleSheet(
            active
                ? QStringLiteral("QPushButton { background: transparent; border: none; border-bottom: 2px solid %1; "
                                 "color: %1; font-size: 11.5px; font-weight: 600; padding: 4px 10px; }")
                      .arg(pal.cyan)
                : QStringLiteral("QPushButton { background: transparent; border: none; color: %1; "
                                 "font-size: 11.5px; font-weight: 500; padding: 4px 10px; }")
                      .arg(pal.text3));
    };
    styleTab(tabActive_, activeTab_ == 0);
    styleTab(tabHistory_, activeTab_ == 1);
    styleTab(tabFailed_, activeTab_ == 2);
}

void TurboQueuePanel::rebuildRows() {
    if (activeTab_ == 1) {
        const int64_t topId = lastSnapshot_.recentHistory.empty() ? -1 : lastSnapshot_.recentHistory.front().id;
        if (lastRenderedTab_ == 1 &&
            lastHistoryCount_ == lastSnapshot_.recentHistory.size() &&
            lastTopHistoryId_ == topId) {
            return;
        }
        lastHistoryCount_ = lastSnapshot_.recentHistory.size();
        lastTopHistoryId_ = topId;
    } else if (activeTab_ == 2) {
        const int64_t topId = lastSnapshot_.failedItems.empty() ? -1 : lastSnapshot_.failedItems.front().id;
        if (lastRenderedTab_ == 2 &&
            lastFailedCount_ == lastSnapshot_.failedItems.size() &&
            lastTopFailedId_ == topId) {
            return;
        }
        lastFailedCount_ = lastSnapshot_.failedItems.size();
        lastTopFailedId_ = topId;
    }
    lastRenderedTab_ = activeTab_;

    while (rowsLayout_->count() > 1) {
        QLayoutItem* item = rowsLayout_->takeAt(0);
        if (item->widget()) item->widget()->deleteLater();
        delete item;
    }

    const auto& pal = theme_->palette();
    if (activeTab_ == 0) {
        bool anyActive = false;
        for (const auto& w : lastSnapshot_.workers) {
            if (!w.active) continue;
            anyActive = true;
            auto* row = new QWidget(this);
            auto* rLay = new QHBoxLayout(row);
            rLay->setContentsMargins(0, 3, 0, 3);
            rLay->setSpacing(10);

            auto* wLbl = new QLabel(QStringLiteral("Hilo #%1").arg(w.workerId), row);
            wLbl->setFixedWidth(68);
            wLbl->setObjectName(QStringLiteral("DimText"));
            wLbl->setStyleSheet(QStringLiteral("font-family: 'Cascadia Code', monospace; font-size: 10.5px;"));

            auto* fLbl = new QLabel(QString::fromStdString(w.label), row);
            fLbl->setStyleSheet(QStringLiteral("font-size: 11.5px;"));

            auto* tag = new BadgeLabel(
                theme_,
                w.isBatch ? BadgeLabel::Kind::Wifi : BadgeLabel::Kind::Usb,
                QString::fromStdString(w.tag),
                false,
                row);

            auto* bar = new GradientProgressBar(theme_, 4, row);
            bar->setFixedWidth(120);
            bar->setProgress(w.totalBytes > 0 ? static_cast<double>(w.bytesTransferred) / w.totalBytes : 0.0);

            const double wMbps = w.bytesPerSec / (1024.0 * 1024.0);
            auto* spd = new QLabel(QStringLiteral("%1 MB/s").arg(wMbps, 0, 'f', 1), row);
            spd->setFixedWidth(68);
            spd->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            spd->setStyleSheet(QStringLiteral("font-family: 'Cascadia Code', monospace; font-size: 10.5px; color: %1;").arg(pal.cyan));

            auto* eta = new QLabel(formatEta(w.etaSeconds), row);
            eta->setFixedWidth(48);
            eta->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            eta->setObjectName(QStringLiteral("DimText"));
            eta->setStyleSheet(QStringLiteral("font-family: 'Cascadia Code', monospace; font-size: 10px;"));

            rLay->addWidget(wLbl);
            rLay->addWidget(fLbl, 1);
            rLay->addWidget(tag);
            rLay->addWidget(bar);
            rLay->addWidget(spd);
            rLay->addWidget(eta);
            rowsLayout_->insertWidget(rowsLayout_->count() - 1, row);
        }
        if (!anyActive) {
            auto* idle = new QLabel(QStringLiteral("Sin hilos de transferencia activos. Arrastra archivos para iniciar."), this);
            idle->setObjectName(QStringLiteral("DimText"));
            idle->setStyleSheet(QStringLiteral("font-size: 11.5px; padding: 10px 0;"));
            rowsLayout_->insertWidget(0, idle);
        }
    } else if (activeTab_ == 1) {
        for (const auto& item : lastSnapshot_.recentHistory) {
            auto* row = new QWidget(this);
            auto* rLay = new QHBoxLayout(row);
            rLay->setContentsMargins(0, 3, 0, 3);
            const QString fname = QFileInfo(QString::fromStdString(item.destPath)).fileName();
            auto* lbl = new QLabel(fname, row);
            auto* sz = new QLabel(ExplorerFileModel::formatSize(item.sizeBytes), row);
            sz->setObjectName(QStringLiteral("DimText"));
            sz->setStyleSheet(QStringLiteral("font-family: 'Cascadia Code', monospace; font-size: 10.5px;"));
            auto* okTag = new BadgeLabel(theme_, BadgeLabel::Kind::Wifi,
                                         item.hashVerified ? QStringLiteral("xxHash OK") : QStringLiteral("OK"), false, row);
            rLay->addWidget(lbl, 1);
            rLay->addWidget(sz);
            rLay->addWidget(okTag);
            rowsLayout_->insertWidget(rowsLayout_->count() - 1, row);
        }
    } else {
        for (const auto& item : lastSnapshot_.failedItems) {
            auto* row = new QWidget(this);
            auto* rLay = new QHBoxLayout(row);
            rLay->setContentsMargins(0, 3, 0, 3);
            const QString fname = QFileInfo(QString::fromStdString(item.sourcePath)).fileName();
            auto* lbl = new QLabel(fname, row);
            auto* err = new QLabel(QString::fromStdString(item.errorMessage), row);
            err->setStyleSheet(QStringLiteral("color: %1; font-size: 10.5px;").arg(pal.err));
            rLay->addWidget(lbl, 1);
            rLay->addWidget(err);
            rowsLayout_->insertWidget(rowsLayout_->count() - 1, row);
        }
    }
}

} // namespace fluxcopy::ui
