#include "ui/surfaces/CompactTransferWindow.h"

#include "app/FluxCopyApp.h"
#include "ui/surfaces/ExplorerFileModel.h"
#include "ui/theme/SvgIcons.h"
#include "ui/theme/ThemeManager.h"
#include "ui/widgets/CustomControls.h"

#include <QCheckBox>
#include <QCloseEvent>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QTimer>
#include <QUuid>
#include <QVBoxLayout>

namespace fluxcopy::ui {

CompactTransferWindow::CompactTransferWindow(
    app::FluxCopyApp* app,
    const device::DeviceEndpoint& endpoint,
    const QStringList& localPaths,
    QWidget* parent)
    : QWidget(parent),
      app_(app),
      endpoint_(endpoint),
      engine_(app->config(), app->queueDb(), this) {
    setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_DeleteOnClose, true);
    setFixedWidth(420);

    const QString pin = !endpoint_.savedPin.isEmpty()
        ? endpoint_.savedPin
        : app_->config()->rememberedPin(endpoint_.id);
    engine_.configureEndpoint(endpoint_, pin);
    engine_.setConflictHandler([this](const transfer::ConflictPrompt& prompt) -> transfer::ConflictResolution {
        std::unique_lock<std::mutex> lock(conflictWaitMutex_);
        conflictResolved_ = false;
        QMetaObject::invokeMethod(this, "onConflictPrompt", Qt::QueuedConnection,
                                  Q_ARG(fluxcopy::transfer::ConflictPrompt, prompt));
        conflictWaitCv_.wait(lock, [this]() { return conflictResolved_ || !engine_.isRunning(); });
        return pendingChoice_;
    });

    const auto& pal = app_->theme()->palette();
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);

    auto* root = new QFrame(this);
    root->setObjectName(QStringLiteral("CompactRoot"));
    outer->addWidget(root);

    auto* lay = new QVBoxLayout(root);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);

    auto* head = new QFrame(root);
    auto* hLay = new QHBoxLayout(head);
    hLay->setContentsMargins(16, 14, 14, 12);
    hLay->setSpacing(10);

    auto* logoBox = new QFrame(head);
    logoBox->setFixedSize(28, 28);
    logoBox->setStyleSheet(QStringLiteral(
        "background: qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 #0B1324, stop:1 #162035);"
        "border: 1px solid rgba(0, 229, 255, 95); border-radius: 8px;"));
    auto* lLay = new QHBoxLayout(logoBox);
    lLay->setContentsMargins(4, 4, 4, 4);
    auto* svg = new QLabel(logoBox);
    svg->setStyleSheet(QStringLiteral("background: transparent; border: none;"));
    svg->setAlignment(Qt::AlignCenter);
    svg->setPixmap(SvgIcons::renderResource(QStringLiteral(":/icons/fluxcopy_mark.svg"), 18));
    lLay->addWidget(svg);

    auto* tCol = new QVBoxLayout();
    tCol->setSpacing(1);
    auto* tTitle = new QLabel(QStringLiteral("<b>Enviando con FluxCopy</b>"), head);
    const QString linkTxt = endpoint_.linkType == device::LinkType::UsbAdb ? QStringLiteral("USB ADB") : QStringLiteral("Wi-Fi");
    auto* tSub = new QLabel(QStringLiteral("%1 · %2").arg(endpoint_.displayName, linkTxt), head);
    tSub->setObjectName(QStringLiteral("DimText"));
    tSub->setStyleSheet(QStringLiteral("font-family: 'Cascadia Code', monospace; font-size: 10.5px;"));
    tCol->addWidget(tTitle);
    tCol->addWidget(tSub);

    auto* portBadge = new BadgeLabel(app_->theme(), BadgeLabel::Kind::Usb, QString::number(endpoint_.port), true, head);
    auto* closeBtn = new QPushButton(head);
    closeBtn->setObjectName(QStringLiteral("WinCloseBtn"));
    closeBtn->setFixedSize(28, 28);
    closeBtn->setIcon(SvgIcons::icon(QStringLiteral("close"), QColor(pal.text2), 12));
    connect(closeBtn, &QPushButton::clicked, this, &QWidget::close);

    hLay->addWidget(logoBox);
    hLay->addLayout(tCol, 1);
    hLay->addWidget(portBadge);
    hLay->addWidget(closeBtn);
    lay->addWidget(head);

    auto* routeBox = new QFrame(root);
    routeBox->setStyleSheet(QStringLiteral("border-top: 1px solid %1; border-bottom: 1px solid %1;").arg(pal.border1));
    auto* rLay = new QHBoxLayout(routeBox);
    rLay->setContentsMargins(16, 12, 16, 12);
    rLay->setSpacing(10);

    const QString originTxt = localPaths.size() == 1
        ? QFileInfo(localPaths.front()).fileName()
        : QStringLiteral("%1 elementos (%2)").arg(localPaths.size()).arg(QFileInfo(localPaths.front()).dir().dirName());

    auto* srcCol = new QVBoxLayout();
    auto* srcLbl = new QLabel(QStringLiteral("ORIGEN"), routeBox);
    srcLbl->setObjectName(QStringLiteral("DimText"));
    srcLbl->setStyleSheet(QStringLiteral("font-size: 9.5px; font-weight: 700; border: none;"));
    auto* srcVal = new QLabel(originTxt, routeBox);
    srcVal->setStyleSheet(QStringLiteral("font-family: 'Cascadia Code', monospace; font-size: 11px; border: none;"));
    srcCol->addWidget(srcLbl);
    srcCol->addWidget(srcVal);

    auto* arrowLbl = new QLabel(routeBox);
    arrowLbl->setPixmap(SvgIcons::pixmap(QStringLiteral("arrow_right"), QColor(pal.cyan), 14));
    arrowLbl->setStyleSheet(QStringLiteral("border: none;"));

    auto* dstCol = new QVBoxLayout();
    auto* dstLbl = new QLabel(QStringLiteral("DESTINO"), routeBox);
    dstLbl->setObjectName(QStringLiteral("DimText"));
    dstLbl->setStyleSheet(QStringLiteral("font-size: 9.5px; font-weight: 700; border: none;"));
    auto* dstVal = new QLabel(QStringLiteral("/Download/FluxCopy"), routeBox);
    dstVal->setStyleSheet(QStringLiteral("font-family: 'Cascadia Code', monospace; font-size: 11px; border: none;"));
    dstCol->addWidget(dstLbl);
    dstCol->addWidget(dstVal);

    rLay->addLayout(srcCol, 1);
    rLay->addWidget(arrowLbl);
    rLay->addLayout(dstCol, 1);
    lay->addWidget(routeBox);

    auto* speedRow = new QHBoxLayout();
    speedRow->setContentsMargins(16, 16, 16, 8);
    speedRow->setAlignment(Qt::AlignCenter);
    speedNumLbl_ = new QLabel(QStringLiteral("0.0"), root);
    speedNumLbl_->setObjectName(QStringLiteral("BigSpeedLabel"));
    auto* speedUnit = new QLabel(QStringLiteral(" MB/s"), root);
    speedUnit->setObjectName(QStringLiteral("DimText"));
    speedUnit->setStyleSheet(QStringLiteral("font-family: 'Cascadia Code', monospace; font-size: 13px; font-weight: 600;"));
    speedRow->addWidget(speedNumLbl_);
    speedRow->addWidget(speedUnit, 0, Qt::AlignBottom);
    lay->addLayout(speedRow);

    auto* progWrap = new QWidget(root);
    auto* pLay = new QVBoxLayout(progWrap);
    pLay->setContentsMargins(16, 0, 16, 10);
    pLay->setSpacing(6);
    progressBar_ = new GradientProgressBar(app_->theme(), 7, progWrap);
    auto* metaRow = new QHBoxLayout();
    pctLbl_ = new QLabel(QStringLiteral("0%"), progWrap);
    pctLbl_->setObjectName(QStringLiteral("AccentText"));
    pctLbl_->setStyleSheet(QStringLiteral("font-family: 'Cascadia Code', monospace; font-size: 10.5px;"));
    filesEtaLbl_ = new QLabel(QStringLiteral("Preparando..."), progWrap);
    filesEtaLbl_->setObjectName(QStringLiteral("DimText"));
    filesEtaLbl_->setStyleSheet(QStringLiteral("font-family: 'Cascadia Code', monospace; font-size: 10.5px;"));
    bytesLbl_ = new QLabel(QStringLiteral("0 B"), progWrap);
    bytesLbl_->setObjectName(QStringLiteral("DimText"));
    bytesLbl_->setStyleSheet(QStringLiteral("font-family: 'Cascadia Code', monospace; font-size: 10.5px;"));
    metaRow->addWidget(pctLbl_);
    metaRow->addStretch();
    metaRow->addWidget(filesEtaLbl_);
    metaRow->addStretch();
    metaRow->addWidget(bytesLbl_);
    pLay->addWidget(progressBar_);
    pLay->addLayout(metaRow);
    lay->addWidget(progWrap);

    auto* sparkWrap = new QFrame(root);
    sparkWrap->setFixedHeight(36);
    sparkWrap->setStyleSheet(QStringLiteral("margin: 0 16px 10px 16px; border: 1px solid %1; border-radius: 6px;").arg(pal.border1));
    auto* spLay = new QHBoxLayout(sparkWrap);
    spLay->setContentsMargins(6, 4, 6, 4);
    sparkline_ = new SparklineWidget(app_->theme(), true, sparkWrap);
    spLay->addWidget(sparkline_);
    lay->addWidget(sparkWrap);

    conflictBox_ = new QFrame(root);
    conflictBox_->setObjectName(QStringLiteral("ConflictBox"));
    conflictBox_->setVisible(false);
    auto* cWrap = new QHBoxLayout();
    cWrap->setContentsMargins(16, 0, 16, 12);
    cWrap->addWidget(conflictBox_);

    auto* cLay = new QVBoxLayout(conflictBox_);
    cLay->setContentsMargins(12, 10, 12, 10);
    cLay->setSpacing(6);
    auto* cTitle = new QLabel(QStringLiteral("Archivo existente detectado"), conflictBox_);
    cTitle->setStyleSheet(QStringLiteral("font-size: 11.5px; font-weight: 600; color: %1;").arg(pal.warn));
    conflictDescLbl_ = new QLabel(conflictBox_);
    conflictDescLbl_->setWordWrap(true);
    conflictDescLbl_->setObjectName(QStringLiteral("MutedText"));
    conflictDescLbl_->setStyleSheet(QStringLiteral("font-size: 10.5px;"));

    auto* cBtns = new QHBoxLayout();
    cBtns->setSpacing(6);
    auto* btnSkip = new QPushButton(QStringLiteral("Omitir idénticos"), conflictBox_);
    auto* btnOver = new QPushButton(QStringLiteral("Sobrescribir"), conflictBox_);
    btnOver->setObjectName(QStringLiteral("PrimaryBtn"));
    auto* btnRen = new QPushButton(QStringLiteral("Renombrar"), conflictBox_);
    connect(btnSkip, &QPushButton::clicked, this, [this]() { submitConflictChoice(transfer::ConflictAction::SkipIdentical); });
    connect(btnOver, &QPushButton::clicked, this, [this]() { submitConflictChoice(transfer::ConflictAction::Overwrite); });
    connect(btnRen, &QPushButton::clicked, this, [this]() { submitConflictChoice(transfer::ConflictAction::Rename); });
    cBtns->addWidget(btnSkip);
    cBtns->addWidget(btnOver);
    cBtns->addWidget(btnRen);

    applyAllCheck_ = new QCheckBox(QStringLiteral("Aplicar a todos los conflictos"), conflictBox_);
    applyAllCheck_->setChecked(true);
    applyAllCheck_->setStyleSheet(QStringLiteral("font-size: 10.5px;"));

    cLay->addWidget(cTitle);
    cLay->addWidget(conflictDescLbl_);
    cLay->addLayout(cBtns);
    cLay->addWidget(applyAllCheck_);
    lay->addLayout(cWrap);

    auto* foot = new QFrame(root);
    foot->setObjectName(QStringLiteral("FooterBar"));
    auto* fLay = new QHBoxLayout(foot);
    fLay->setContentsMargins(12, 10, 12, 10);

    const QString lcTxt = endpoint_.startedByPc
        ? QStringLiteral("Detendrá la app Android al finalizar (lanzada por PC)")
        : QStringLiteral("Mantendrá la app Android activa (iniciada manualmente)");
    lifecycleLbl_ = new QLabel(lcTxt, foot);
    lifecycleLbl_->setObjectName(QStringLiteral("DimText"));
    lifecycleLbl_->setStyleSheet(QStringLiteral("font-family: 'Cascadia Code', monospace; font-size: 9.5px;"));

    auto* moreBtn = new QPushButton(QStringLiteral("Más detalles"), foot);
    moreBtn->setObjectName(QStringLiteral("GhostBtn"));
    connect(moreBtn, &QPushButton::clicked, this, [this]() {
        app_->openExplorerForDevice(endpoint_.id);
    });

    fLay->addWidget(lifecycleLbl_, 1);
    fLay->addWidget(moreBtn);
    lay->addWidget(foot);

    connect(&engine_, &transfer::TransferEngine::snapshotUpdated, this, &CompactTransferWindow::onSnapshot);
    connect(&engine_, &transfer::TransferEngine::transferFinished, this, &CompactTransferWindow::onTransferFinished);

    startSend(localPaths);
}

CompactTransferWindow::~CompactTransferWindow() {
    engine_.cancelAll();
    conflictWaitCv_.notify_all();
}

void CompactTransferWindow::startSend(const QStringList& localPaths) {
    std::vector<transfer::TransferEntry> entries;
    const QString jobId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString remoteBase = QStringLiteral("/storage/emulated/0/Download/FluxCopy");

    for (const QString& lp : localPaths) {
        const QFileInfo fi(lp);
        if (!fi.exists()) continue;
        if (fi.isFile()) {
            transfer::TransferEntry te;
            te.jobId = jobId.toStdString();
            te.deviceId = endpoint_.id.toStdString();
            te.direction = transfer::Direction::PushToPhone;
            te.sourcePath = fi.absoluteFilePath().toStdString();
            te.destPath = (remoteBase + QLatin1Char('/') + fi.fileName()).toStdString();
            te.sizeBytes = fi.size();
            te.mtimeMs = fi.lastModified().toMSecsSinceEpoch();
            entries.push_back(std::move(te));
        } else if (fi.isDir()) {
            const QDir base(fi.absolutePath());
            QDirIterator it(fi.absoluteFilePath(), QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                it.next();
                const QFileInfo sub = it.fileInfo();
                const QString rel = base.relativeFilePath(sub.absoluteFilePath()).replace(QLatin1Char('\\'), QLatin1Char('/'));
                transfer::TransferEntry te;
                te.jobId = jobId.toStdString();
                te.deviceId = endpoint_.id.toStdString();
                te.direction = transfer::Direction::PushToPhone;
                te.sourcePath = sub.absoluteFilePath().toStdString();
                te.destPath = (remoteBase + QLatin1Char('/') + rel).toStdString();
                te.sizeBytes = sub.size();
                te.mtimeMs = sub.lastModified().toMSecsSinceEpoch();
                entries.push_back(std::move(te));
            }
        }
    }
    engine_.enqueueBatch(std::move(entries));
}

void CompactTransferWindow::onSnapshot(const transfer::QueueSnapshot& snap) {
    const double mbps = snap.combinedBytesPerSec / (1024.0 * 1024.0);
    speedNumLbl_->setText(QString::number(mbps, 'f', 1));
    const double ratio = snap.totalBytes > 0
        ? static_cast<double>(snap.transferredBytes) / static_cast<double>(snap.totalBytes)
        : 0.0;
    progressBar_->setProgress(ratio);
    pctLbl_->setText(QStringLiteral("%1%").arg(qRound(ratio * 100.0)));
    filesEtaLbl_->setText(QStringLiteral("%1 de %2 archivos · %3s").arg(snap.completedFiles).arg(snap.totalFiles).arg(snap.etaSeconds));
    bytesLbl_->setText(QStringLiteral("%1 / %2")
                           .arg(ExplorerFileModel::formatSize(snap.transferredBytes),
                                ExplorerFileModel::formatSize(snap.totalBytes)));
    sparkline_->setSamples(engine_.speedHistory());
}

void CompactTransferWindow::onConflictPrompt(const transfer::ConflictPrompt& prompt) {
    conflictDescLbl_->setText(
        prompt.identicalHash
            ? QStringLiteral("%1 ya existe y su hash coincide. ¿Cómo proceder?").arg(QString::fromStdString(prompt.fileName))
            : QStringLiteral("%1 ya existe en el destino. ¿Cómo proceder?").arg(QString::fromStdString(prompt.fileName)));
    conflictBox_->setVisible(true);
    adjustSize();
}

void CompactTransferWindow::submitConflictChoice(transfer::ConflictAction action) {
    {
        std::lock_guard<std::mutex> lock(conflictWaitMutex_);
        pendingChoice_.action = action;
        pendingChoice_.applyToAll = applyAllCheck_->isChecked();
        conflictResolved_ = true;
    }
    conflictBox_->setVisible(false);
    adjustSize();
    conflictWaitCv_.notify_all();
}

void CompactTransferWindow::onTransferFinished(bool ok) {
    progressBar_->setProgress(1.0);
    pctLbl_->setText(QStringLiteral("100%"));
    filesEtaLbl_->setText(ok ? QStringLiteral("Transferencia completada") : QStringLiteral("Completado con errores"));
    emit finishedForDevice(endpoint_.id);
    if (ok) {
        QTimer::singleShot(1400, this, &QWidget::close);
    }
}

void CompactTransferWindow::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    app_->theme()->applyToWindow(this);
}

void CompactTransferWindow::closeEvent(QCloseEvent* event) {
    engine_.cancelAll();
    conflictWaitCv_.notify_all();
    emit finishedForDevice(endpoint_.id);
    QWidget::closeEvent(event);
}

} // namespace fluxcopy::ui
