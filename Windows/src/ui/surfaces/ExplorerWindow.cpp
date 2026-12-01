#include "ui/surfaces/ExplorerWindow.h"

#include "app/FluxCopyApp.h"
#include "core/protocol/Flx1Client.h"
#include "core/sync/SyncManager.h"
#include "core/win/ClipboardBridge.h"
#include "ui/surfaces/ExplorerFileModel.h"
#include "ui/surfaces/TurboQueuePanel.h"
#include "ui/theme/SvgIcons.h"
#include "ui/theme/ThemeManager.h"
#include "ui/widgets/CustomControls.h"

#include <QCloseEvent>
#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHeaderView>
#include <QHostInfo>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStyle>
#include <QThreadPool>
#include <QTreeView>
#include <QUuid>
#include <QVBoxLayout>

namespace fluxcopy::ui {

namespace {

QString formatGb(int64_t bytes) {
    if (bytes < 0) return QStringLiteral("—");
    return QString::number(static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0), 'f', 1) + QStringLiteral(" GB");
}

} // namespace

ExplorerWindow::ExplorerWindow(app::FluxCopyApp* app, const device::DeviceEndpoint& endpoint, QWidget* parent)
    : FramelessWindow(app->theme(), true, parent),
      app_(app),
      endpoint_(endpoint),
      engine_(app->config(), app->queueDb(), this) {
    setAcceptDrops(true);
    resize(1120, 740);
    setMinimumSize(900, 600);
    setWindowTitleText(QStringLiteral("FluxCopy"), endpoint_.displayName);

    const QString pin = !endpoint_.savedPin.isEmpty()
        ? endpoint_.savedPin
        : app_->config()->rememberedPin(endpoint_.id);
    engine_.configureEndpoint(endpoint_, pin);

    auto* root = contentLayout();
    buildDeviceHeader(root);
    buildNavBar(root);
    buildBody(root);

    turboPanel_ = new TurboQueuePanel(app_->theme(), this);
    root->addWidget(turboPanel_);

    connect(turboPanel_, &TurboQueuePanel::pauseResumeRequested, this, [this]() {
        if (engine_.isPaused()) engine_.resume();
        else engine_.pause();
    });
    connect(turboPanel_, &TurboQueuePanel::cancelRequested, &engine_, &transfer::TransferEngine::cancelAll);

    connect(&engine_, &transfer::TransferEngine::snapshotUpdated, this, [this](const transfer::QueueSnapshot& snap) {
        turboPanel_->updateSnapshot(snap, engine_.speedHistory());
    });
    connect(&engine_, &transfer::TransferEngine::transferFinished, this, [this](bool) {
        refreshCurrentDirectory();
    });

    connect(app_->theme(), &ThemeManager::paletteUpdated, this, &ExplorerWindow::refreshIconsForTheme);

    allDevices_ = app_->deviceManager()->devices();
    updateDeviceTelemetry(endpoint_, allDevices_);

    currentPath_ = QStringLiteral("/storage/emulated/0");
    rebuildBreadcrumbs();
    refreshCurrentDirectory();

    const QPointer<ExplorerWindow> self(this);
    const QString host = endpoint_.host;
    const uint16_t port = endpoint_.port;
    const QString hostName = QHostInfo::localHostName();
    QThreadPool::globalInstance()->start([self, host, port, pin, hostName]() {
        protocol::Flx1Client client;
        std::vector<device::StorageVolume> vols;
        if (client.connectAndHandshake(host, port, protocol::Role::Control, hostName, pin, 4000)) {
            client.listRoots(vols);
        }
        if (auto* core = QCoreApplication::instance()) {
            QMetaObject::invokeMethod(core, [self, vols = std::move(vols)]() mutable {
                if (!self || self->closed_.load()) return;
                self->volumes_ = std::move(vols);
                self->rebuildVolumes(self->volumes_);
                if (!self->volumes_.empty() &&
                    self->currentPath_ == QStringLiteral("/storage/emulated/0")) {
                    const QString firstRoot = QString::fromStdString(self->volumes_.front().path);
                    if (firstRoot != self->currentPath_) {
                        self->navigateToPath(firstRoot, false);
                    }
                }
            }, Qt::QueuedConnection);
        }
    });
}

ExplorerWindow::~ExplorerWindow() = default;

void ExplorerWindow::buildDeviceHeader(QVBoxLayout* root) {
    const auto& pal = app_->theme()->palette();
    auto* hdr = new QFrame(this);
    hdr->setObjectName(QStringLiteral("DeviceHeader"));
    hdr->setFixedHeight(62);

    auto* lay = new QHBoxLayout(hdr);
    lay->setContentsMargins(16, 0, 14, 0);
    lay->setSpacing(12);

    auto* iconBox = new QFrame(hdr);
    iconBox->setFixedSize(38, 38);
    iconBox->setStyleSheet(QStringLiteral(
        "background: rgba(0, 229, 255, 28); border: 1px solid rgba(0, 229, 255, 80); border-radius: 10px;"));
    auto* iLay = new QHBoxLayout(iconBox);
    iLay->setContentsMargins(0, 0, 0, 0);
    auto* icLbl = new QLabel(iconBox);
    icLbl->setAlignment(Qt::AlignCenter);
    icLbl->setPixmap(SvgIcons::pixmap(QStringLiteral("phone"), QColor(pal.cyan), 19));
    iLay->addWidget(icLbl);

    auto* infoCol = new QVBoxLayout();
    infoCol->setSpacing(3);
    devNameLbl_ = new QLabel(endpoint_.displayName, hdr);
    devNameLbl_->setStyleSheet(QStringLiteral("font-size: 13.5px; font-weight: 600;"));
    auto* badgeRow = new QHBoxLayout();
    badgeRow->setSpacing(6);
    linkBadge_ = new BadgeLabel(app_->theme(), BadgeLabel::Kind::Usb, QStringLiteral("USB ADB"), true, hdr);
    lifecycleBadge_ = new BadgeLabel(app_->theme(), BadgeLabel::Kind::Lifecycle, QStringLiteral("Conectado"), false, hdr);
    badgeRow->addWidget(linkBadge_);
    badgeRow->addWidget(lifecycleBadge_);
    badgeRow->addStretch();

    infoCol->addWidget(devNameLbl_);
    infoCol->addLayout(badgeRow);

    lay->addWidget(iconBox);
    lay->addLayout(infoCol);
    lay->addStretch();

    auto makeTel = [this, hdr, &pal](const QString& iconName, QLabel** outLbl) {
        auto* w = new QWidget(hdr);
        auto* wl = new QHBoxLayout(w);
        wl->setContentsMargins(0, 0, 0, 0);
        wl->setSpacing(5);
        auto* ic = new QLabel(w);
        ic->setPixmap(SvgIcons::pixmap(iconName, QColor(pal.text3), 14));
        *outLbl = new QLabel(QStringLiteral("—"), w);
        (*outLbl)->setStyleSheet(QStringLiteral("font-family: 'Cascadia Code', monospace; font-size: 11.5px; font-weight: 600;"));
        wl->addWidget(ic);
        wl->addWidget(*outLbl);
        return w;
    };

    lay->addWidget(makeTel(QStringLiteral("battery"), &batteryLbl_));
    lay->addSpacing(8);
    lay->addWidget(makeTel(QStringLiteral("temp"), &tempLbl_));
    lay->addSpacing(8);
    lay->addWidget(makeTel(QStringLiteral("storage"), &freeLbl_));
    lay->addSpacing(10);

    auto* div = new QFrame(hdr);
    div->setFixedSize(1, 22);
    div->setStyleSheet(QStringLiteral("background: %1;").arg(pal.border2));
    lay->addWidget(div);

    auto* btnRef = new QPushButton(hdr);
    btnRef->setObjectName(QStringLiteral("IconBtn"));
    btnRef->setFixedSize(30, 30);
    btnRef->setToolTip(QStringLiteral("Refrescar"));
    btnRef->setIcon(SvgIcons::icon(QStringLiteral("refresh"), QColor(pal.text2), 15));
    connect(btnRef, &QPushButton::clicked, this, &ExplorerWindow::refreshCurrentDirectory);

    auto* btnMkdir = new QPushButton(hdr);
    btnMkdir->setObjectName(QStringLiteral("IconBtn"));
    btnMkdir->setFixedSize(30, 30);
    btnMkdir->setToolTip(QStringLiteral("Nueva carpeta"));
    btnMkdir->setIcon(SvgIcons::icon(QStringLiteral("new_folder"), QColor(pal.text2), 15));
    connect(btnMkdir, &QPushButton::clicked, this, &ExplorerWindow::createNewFolder);

    auto* btnUp = new QPushButton(hdr);
    btnUp->setObjectName(QStringLiteral("IconBtn"));
    btnUp->setFixedSize(30, 30);
    btnUp->setToolTip(QStringLiteral("Subir archivos"));
    btnUp->setIcon(SvgIcons::icon(QStringLiteral("upload"), QColor(pal.text2), 15));
    connect(btnUp, &QPushButton::clicked, this, &ExplorerWindow::uploadFilesDialog);

    auto* btnDown = new QPushButton(hdr);
    btnDown->setObjectName(QStringLiteral("IconBtn"));
    btnDown->setFixedSize(30, 30);
    btnDown->setToolTip(QStringLiteral("Descargar selección a PC"));
    btnDown->setIcon(SvgIcons::icon(QStringLiteral("download"), QColor(pal.cyan), 15));
    connect(btnDown, &QPushButton::clicked, this, &ExplorerWindow::downloadSelectedFiles);

    lay->addWidget(btnRef);
    lay->addWidget(btnMkdir);
    lay->addWidget(btnUp);
    lay->addWidget(btnDown);
    root->addWidget(hdr);
}

void ExplorerWindow::buildNavBar(QVBoxLayout* root) {
    const auto& pal = app_->theme()->palette();
    auto* nav = new QFrame(this);
    nav->setObjectName(QStringLiteral("NavBar"));
    nav->setFixedHeight(46);

    auto* lay = new QHBoxLayout(nav);
    lay->setContentsMargins(12, 0, 12, 0);
    lay->setSpacing(6);

    backBtn_ = new QPushButton(nav);
    backBtn_->setObjectName(QStringLiteral("IconBtn"));
    backBtn_->setFixedSize(30, 30);
    backBtn_->setIcon(SvgIcons::icon(QStringLiteral("back"), QColor(pal.text2), 15));
    connect(backBtn_, &QPushButton::clicked, this, &ExplorerWindow::navigateBack);

    fwdBtn_ = new QPushButton(nav);
    fwdBtn_->setObjectName(QStringLiteral("IconBtn"));
    fwdBtn_->setFixedSize(30, 30);
    fwdBtn_->setIcon(SvgIcons::icon(QStringLiteral("forward"), QColor(pal.text2), 15));
    connect(fwdBtn_, &QPushButton::clicked, this, &ExplorerWindow::navigateForward);

    upBtn_ = new QPushButton(nav);
    upBtn_->setObjectName(QStringLiteral("IconBtn"));
    upBtn_->setFixedSize(30, 30);
    upBtn_->setIcon(SvgIcons::icon(QStringLiteral("up"), QColor(pal.text2), 15));
    connect(upBtn_, &QPushButton::clicked, this, &ExplorerWindow::navigateUp);

    auto* bcHost = new QWidget(nav);
    breadcrumbLay_ = new QHBoxLayout(bcHost);
    breadcrumbLay_->setContentsMargins(6, 0, 6, 0);
    breadcrumbLay_->setSpacing(2);

    searchEdit_ = new QLineEdit(nav);
    searchEdit_->setFixedWidth(210);
    searchEdit_->setPlaceholderText(QStringLiteral("Buscar en el teléfono"));
    connect(searchEdit_, &QLineEdit::textChanged, this, [this](const QString& txt) {
        proxyModel_->setSearchQuery(txt);
    });

    listViewBtn_ = new QPushButton(nav);
    listViewBtn_->setObjectName(QStringLiteral("IconBtn"));
    listViewBtn_->setFixedSize(28, 28);
    listViewBtn_->setToolTip(QStringLiteral("Vista de lista"));
    listViewBtn_->setIcon(SvgIcons::icon(QStringLiteral("list"), QColor(pal.cyan), 14));
    connect(listViewBtn_, &QPushButton::clicked, this, [this]() {
        viewStack_->setCurrentIndex(0);
    });

    gridViewBtn_ = new QPushButton(nav);
    gridViewBtn_->setObjectName(QStringLiteral("IconBtn"));
    gridViewBtn_->setFixedSize(28, 28);
    gridViewBtn_->setToolTip(QStringLiteral("Vista de cuadrícula"));
    gridViewBtn_->setIcon(SvgIcons::icon(QStringLiteral("grid"), QColor(pal.text3), 14));
    connect(gridViewBtn_, &QPushButton::clicked, this, [this]() {
        viewStack_->setCurrentIndex(1);
    });

    auto* clipBtn = new QPushButton(nav);
    clipBtn->setObjectName(QStringLiteral("IconBtn"));
    clipBtn->setFixedSize(30, 30);
    clipBtn->setToolTip(QStringLiteral("Portapapeles Móvil ↔ PC"));
    clipBtn->setIcon(SvgIcons::icon(QStringLiteral("clipboard"), QColor(pal.text2), 15));
    connect(clipBtn, &QPushButton::clicked, this, &ExplorerWindow::openClipboardDialog);

    auto* syncBtn = new QPushButton(nav);
    syncBtn->setObjectName(QStringLiteral("IconBtn"));
    syncBtn->setFixedSize(30, 30);
    syncBtn->setToolTip(QStringLiteral("Perfiles Sync"));
    syncBtn->setIcon(SvgIcons::icon(QStringLiteral("sync"), QColor(pal.text2), 15));
    connect(syncBtn, &QPushButton::clicked, this, &ExplorerWindow::runSyncProfileMenu);

    lay->addWidget(backBtn_);
    lay->addWidget(fwdBtn_);
    lay->addWidget(upBtn_);
    lay->addWidget(bcHost, 1);
    lay->addWidget(searchEdit_);
    lay->addWidget(listViewBtn_);
    lay->addWidget(gridViewBtn_);
    lay->addWidget(clipBtn);
    lay->addWidget(syncBtn);
    root->addWidget(nav);
}

void ExplorerWindow::buildBody(QVBoxLayout* root) {
    const auto& pal = app_->theme()->palette();
    auto* body = new QWidget(this);
    auto* bodyLay = new QHBoxLayout(body);
    bodyLay->setContentsMargins(0, 0, 0, 0);
    bodyLay->setSpacing(0);

    auto* sidebar = new QFrame(body);
    sidebar->setObjectName(QStringLiteral("Sidebar"));
    sidebar->setFixedWidth(248);

    auto* sbScroll = new QScrollArea(sidebar);
    sbScroll->setWidgetResizable(true);
    sbScroll->setFrameShape(QFrame::NoFrame);
    sbScroll->setStyleSheet(QStringLiteral("background: transparent;"));
    auto* sbLayOut = new QVBoxLayout(sidebar);
    sbLayOut->setContentsMargins(0, 0, 0, 0);
    sbLayOut->addWidget(sbScroll);

    auto* sbContent = new QWidget(sbScroll);
    auto* sbLay = new QVBoxLayout(sbContent);
    sbLay->setContentsMargins(10, 12, 10, 12);
    sbLay->setSpacing(14);

    auto* volSecTitle = new QLabel(QStringLiteral("VOLÚMENES"), sbContent);
    volSecTitle->setObjectName(QStringLiteral("DimText"));
    volSecTitle->setStyleSheet(QStringLiteral("font-size: 10px; font-weight: 700; letter-spacing: 0.8px; padding-left: 6px;"));
    volumesLay_ = new QVBoxLayout();
    volumesLay_->setSpacing(4);
    sbLay->addWidget(volSecTitle);
    sbLay->addLayout(volumesLay_);

    auto* quickTitle = new QLabel(QStringLiteral("ACCESOS RÁPIDOS"), sbContent);
    quickTitle->setObjectName(QStringLiteral("DimText"));
    quickTitle->setStyleSheet(QStringLiteral("font-size: 10px; font-weight: 700; letter-spacing: 0.8px; padding-left: 6px;"));
    sbLay->addWidget(quickTitle);

    struct QuickItem { QString label; QString icon; QString relPath; };
    const QList<QuickItem> quicks = {
        {QStringLiteral("Cámara (DCIM)"), QStringLiteral("folder"), QStringLiteral("/storage/emulated/0/DCIM/Camera")},
        {QStringLiteral("Imágenes"), QStringLiteral("image"), QStringLiteral("/storage/emulated/0/Pictures")},
        {QStringLiteral("Descargas"), QStringLiteral("download"), QStringLiteral("/storage/emulated/0/Download")},
        {QStringLiteral("Documentos"), QStringLiteral("doc"), QStringLiteral("/storage/emulated/0/Documents")},
        {QStringLiteral("Videos"), QStringLiteral("video"), QStringLiteral("/storage/emulated/0/Movies")},
        {QStringLiteral("Música"), QStringLiteral("audio"), QStringLiteral("/storage/emulated/0/Music")}
    };

    auto* quickBox = new QVBoxLayout();
    quickBox->setSpacing(2);
    for (const auto& q : quicks) {
        auto* btn = new QPushButton(q.label, sbContent);
        btn->setObjectName(QStringLiteral("QuickNavBtn"));
        btn->setIcon(SvgIcons::icon(q.icon, QColor(pal.text2), 14));
        btn->setProperty("remotePath", q.relPath);
        connect(btn, &QPushButton::clicked, this, [this, p = q.relPath]() {
            navigateToPath(p, true);
        });
        quickBtns_.append(btn);
        quickBox->addWidget(btn);
    }
    sbLay->addLayout(quickBox);

    auto* otherTitle = new QLabel(QStringLiteral("OTROS DISPOSITIVOS"), sbContent);
    otherTitle->setObjectName(QStringLiteral("DimText"));
    otherTitle->setStyleSheet(QStringLiteral("font-size: 10px; font-weight: 700; letter-spacing: 0.8px; padding-left: 6px;"));
    otherDevsLay_ = new QVBoxLayout();
    otherDevsLay_->setSpacing(4);
    sbLay->addWidget(otherTitle);
    sbLay->addLayout(otherDevsLay_);
    sbLay->addStretch();

    sbScroll->setWidget(sbContent);
    bodyLay->addWidget(sidebar);

    auto* filesArea = new QWidget(body);
    auto* filesLay = new QVBoxLayout(filesArea);
    filesLay->setContentsMargins(0, 0, 0, 0);

    fileModel_ = new ExplorerFileModel(app_->theme(), this);
    fileModel_->setDownloadForDragCallback([this](const std::vector<device::RemoteFileEntry>& entries) {
        return stageFilesForOutboundDrag(entries);
    });
    proxyModel_ = new ExplorerFilterProxy(this);
    proxyModel_->setSourceModel(fileModel_);

    viewStack_ = new QStackedWidget(filesArea);

    treeView_ = new QTreeView(viewStack_);
    treeView_->setModel(proxyModel_);
    treeView_->setRootIsDecorated(false);
    treeView_->setUniformRowHeights(true);
    treeView_->setSortingEnabled(true);
    treeView_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    treeView_->setDragEnabled(true);
    treeView_->setDragDropMode(QAbstractItemView::DragOnly);
    treeView_->setContextMenuPolicy(Qt::CustomContextMenu);
    treeView_->header()->setStretchLastSection(false);
    treeView_->header()->setSectionResizeMode(ExplorerFileModel::ColCheck, QHeaderView::Fixed);
    treeView_->header()->setSectionResizeMode(ExplorerFileModel::ColName, QHeaderView::Stretch);
    treeView_->header()->setSectionResizeMode(ExplorerFileModel::ColSize, QHeaderView::Fixed);
    treeView_->header()->setSectionResizeMode(ExplorerFileModel::ColModified, QHeaderView::Fixed);
    treeView_->header()->setSectionResizeMode(ExplorerFileModel::ColHash, QHeaderView::Fixed);
    treeView_->setColumnWidth(ExplorerFileModel::ColCheck, 36);
    treeView_->setColumnWidth(ExplorerFileModel::ColSize, 96);
    treeView_->setColumnWidth(ExplorerFileModel::ColModified, 146);
    treeView_->setColumnWidth(ExplorerFileModel::ColHash, 92);
    treeView_->sortByColumn(ExplorerFileModel::ColName, Qt::AscendingOrder);

    connect(treeView_, &QTreeView::clicked, this, [this](const QModelIndex& proxyIdx) {
        if (proxyIdx.column() == ExplorerFileModel::ColCheck) {
            const QModelIndex src = proxyModel_->mapToSource(proxyIdx);
            fileModel_->toggleCheck(src.row());
        }
    });
    connect(treeView_, &QTreeView::doubleClicked, this, [this](const QModelIndex& proxyIdx) {
        const QModelIndex src = proxyModel_->mapToSource(proxyIdx);
        if (const auto* entry = fileModel_->entryAt(src.row())) {
            if (entry->isDirectory) {
                const QString next = currentPath_.endsWith(QLatin1Char('/'))
                    ? currentPath_ + QString::fromStdString(entry->name)
                    : currentPath_ + QLatin1Char('/') + QString::fromStdString(entry->name);
                navigateToPath(next, true);
            }
        }
    });
    connect(treeView_, &QTreeView::customContextMenuRequested, this, &ExplorerWindow::showFileContextMenu);

    gridView_ = new QListView(viewStack_);
    gridView_->setModel(proxyModel_);
    gridView_->setModelColumn(ExplorerFileModel::ColName);
    gridView_->setViewMode(QListView::IconMode);
    gridView_->setResizeMode(QListView::Adjust);
    gridView_->setGridSize(QSize(132, 92));
    gridView_->setIconSize(QSize(36, 36));
    gridView_->setWordWrap(true);
    gridView_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    gridView_->setDragEnabled(true);
    gridView_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(gridView_, &QListView::doubleClicked, this, [this](const QModelIndex& proxyIdx) {
        const QModelIndex src = proxyModel_->mapToSource(proxyIdx);
        if (const auto* entry = fileModel_->entryAt(src.row())) {
            if (entry->isDirectory) {
                const QString next = currentPath_.endsWith(QLatin1Char('/'))
                    ? currentPath_ + QString::fromStdString(entry->name)
                    : currentPath_ + QLatin1Char('/') + QString::fromStdString(entry->name);
                navigateToPath(next, true);
            }
        }
    });
    connect(gridView_, &QListView::customContextMenuRequested, this, &ExplorerWindow::showFileContextMenu);

    viewStack_->addWidget(treeView_);
    viewStack_->addWidget(gridView_);
    filesLay->addWidget(viewStack_);

    dropOverlay_ = new QFrame(filesArea);
    dropOverlay_->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    dropOverlay_->setVisible(false);
    dropOverlay_->setStyleSheet(QStringLiteral(
        "background: rgba(0, 229, 255, 22); border: 2px dashed %1; border-radius: 12px;")
                                    .arg(pal.cyan));
    auto* ovLay = new QVBoxLayout(dropOverlay_);
    ovLay->setAlignment(Qt::AlignCenter);
    auto* ovTitle = new QLabel(QStringLiteral("<b>Suelta para copiar al teléfono</b>"), dropOverlay_);
    ovTitle->setAlignment(Qt::AlignCenter);
    ovTitle->setStyleSheet(QStringLiteral("font-size: 15px; border: none; background: transparent;"));
    auto* ovSub = new QLabel(QStringLiteral("Los archivos se copiarán a la carpeta actual"), dropOverlay_);
    ovSub->setAlignment(Qt::AlignCenter);
    ovSub->setObjectName(QStringLiteral("MutedText"));
    ovSub->setStyleSheet(QStringLiteral("border: none; background: transparent;"));
    ovLay->addWidget(ovTitle);
    ovLay->addWidget(ovSub);

    bodyLay->addWidget(filesArea, 1);
    root->addWidget(body, 1);
}

void ExplorerWindow::updateDeviceTelemetry(
    const device::DeviceEndpoint& ep,
    const std::vector<device::DeviceEndpoint>& allDevices) {
    endpoint_ = ep;
    allDevices_ = allDevices;

    setWindowTitleText(QStringLiteral("FluxCopy"), ep.displayName);
    devNameLbl_->setText(ep.displayName);

    if (ep.linkType == device::LinkType::UsbAdb) {
        linkBadge_->setBadge(BadgeLabel::Kind::Usb, QStringLiteral("USB ADB · %1").arg(ep.port), true);
    } else {
        linkBadge_->setBadge(BadgeLabel::Kind::Wifi, QStringLiteral("Wi-Fi · %1").arg(ep.host), true);
    }

    const QString lcText = (ep.lifecycle == device::LifecycleState::AutoLaunchedByPc || ep.startedByPc)
        ? QStringLiteral("Auto-lanzado por PC")
        : QStringLiteral("Iniciado manualmente");
    lifecycleBadge_->setBadge(BadgeLabel::Kind::Lifecycle, lcText, false);

    batteryLbl_->setText(ep.batteryPercent >= 0 ? QStringLiteral("%1%").arg(ep.batteryPercent) : QStringLiteral("—"));
    tempLbl_->setText(ep.batteryTempC > 0.1 ? QStringLiteral("%1°C").arg(ep.batteryTempC, 0, 'f', 1) : QStringLiteral("—"));
    freeLbl_->setText(formatGb(ep.freeStorageBytes));

    rebuildOtherDevices(allDevices);
}

void ExplorerWindow::rebuildVolumes(const std::vector<device::StorageVolume>& volumes) {
    while (QLayoutItem* item = volumesLay_->takeAt(0)) {
        if (item->widget()) item->widget()->deleteLater();
        delete item;
    }

    const auto& pal = app_->theme()->palette();
    for (const auto& v : volumes) {
        auto* card = new QFrame(this);
        card->setObjectName(QStringLiteral("CardBox"));
        card->setCursor(Qt::PointingHandCursor);

        auto* lay = new QVBoxLayout(card);
        lay->setContentsMargins(10, 8, 10, 8);
        lay->setSpacing(4);

        auto* title = new QLabel(QString::fromStdString(v.label), card);
        title->setStyleSheet(QStringLiteral("font-size: 11.5px; font-weight: 600;"));
        auto* bar = new GradientProgressBar(app_->theme(), 4, card);
        const double usedRatio = (v.totalBytes > 0)
            ? static_cast<double>(v.totalBytes - v.freeBytes) / static_cast<double>(v.totalBytes)
            : 0.0;
        bar->setProgress(usedRatio);
        auto* meta = new QLabel(QStringLiteral("%1 libres / %2").arg(formatGb(v.freeBytes), formatGb(v.totalBytes)), card);
        meta->setObjectName(QStringLiteral("DimText"));
        meta->setStyleSheet(QStringLiteral("font-family: 'Cascadia Code', monospace; font-size: 9.5px; color: %1;").arg(pal.text3));

        lay->addWidget(title);
        lay->addWidget(bar);
        lay->addWidget(meta);

        const QString vPath = QString::fromStdString(v.path);
        auto* hit = new QPushButton(card);
        hit->setFlat(true);
        hit->setStyleSheet(QStringLiteral("background: transparent; border: none;"));
        hit->setGeometry(0, 0, 224, 64);
        connect(hit, &QPushButton::clicked, this, [this, vPath]() { navigateToPath(vPath, true); });

        volumesLay_->addWidget(card);
    }
}

void ExplorerWindow::rebuildOtherDevices(const std::vector<device::DeviceEndpoint>& allDevices) {
    while (QLayoutItem* item = otherDevsLay_->takeAt(0)) {
        if (item->widget()) item->widget()->deleteLater();
        delete item;
    }

    const auto& pal = app_->theme()->palette();
    for (const auto& d : allDevices) {
        if (d.id == endpoint_.id) continue;
        auto* btn = new QPushButton(d.displayName, this);
        btn->setObjectName(QStringLiteral("QuickNavBtn"));
        btn->setIcon(SvgIcons::icon(QStringLiteral("phone"), QColor(d.hasFluxCopyApp ? pal.ok : pal.warn), 13));
        connect(btn, &QPushButton::clicked, this, [this, id = d.id]() {
            app_->openExplorerForDevice(id);
        });
        otherDevsLay_->addWidget(btn);
    }
}

void ExplorerWindow::navigateToPath(const QString& remotePath, bool pushHistory) {
    if (pushHistory && !currentPath_.isEmpty() && currentPath_ != remotePath) {
        backStack_.append(currentPath_);
        forwardStack_.clear();
    }
    currentPath_ = remotePath;
    for (auto* btn : quickBtns_) {
        const bool match = (btn->property("remotePath").toString() == currentPath_);
        btn->setProperty("active", match);
        btn->style()->unpolish(btn);
        btn->style()->polish(btn);
    }
    rebuildBreadcrumbs();
    refreshCurrentDirectory();
}

void ExplorerWindow::navigateBack() {
    if (backStack_.isEmpty()) return;
    forwardStack_.append(currentPath_);
    const QString prev = backStack_.takeLast();
    navigateToPath(prev, false);
}

void ExplorerWindow::navigateForward() {
    if (forwardStack_.isEmpty()) return;
    backStack_.append(currentPath_);
    const QString next = forwardStack_.takeLast();
    navigateToPath(next, false);
}

void ExplorerWindow::navigateUp() {
    if (currentPath_.isEmpty() || currentPath_ == QStringLiteral("/")) return;
    const int idx = currentPath_.lastIndexOf(QLatin1Char('/'));
    if (idx <= 0) return;
    const QString parent = currentPath_.left(idx);
    if (parent.startsWith(QStringLiteral("/storage/emulated/0")) || parent.startsWith(QStringLiteral("/storage"))) {
        navigateToPath(parent, true);
    }
}

void ExplorerWindow::rebuildBreadcrumbs() {
    while (QLayoutItem* item = breadcrumbLay_->takeAt(0)) {
        if (item->widget()) item->widget()->deleteLater();
        delete item;
    }

    const QStringList parts = currentPath_.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    QString accum;
    for (int i = 0; i < parts.size(); ++i) {
        accum += QLatin1Char('/') + parts[i];
        if (i > 0) {
            auto* sep = new QLabel(QStringLiteral("/"), this);
            sep->setObjectName(QStringLiteral("DimText"));
            breadcrumbLay_->addWidget(sep);
        }
        auto* btn = new QPushButton(parts[i], this);
        btn->setObjectName(QStringLiteral("GhostBtn"));
        btn->setStyleSheet(QStringLiteral("padding: 2px 6px; font-family: 'Cascadia Code', monospace; font-size: 11.5px;%1")
                               .arg(i == parts.size() - 1
                                        ? QStringLiteral(" color: %1; font-weight: 600;").arg(app_->theme()->palette().cyan)
                                        : QString()));
        const QString target = accum;
        connect(btn, &QPushButton::clicked, this, [this, target]() { navigateToPath(target, true); });
        breadcrumbLay_->addWidget(btn);
    }
    breadcrumbLay_->addStretch();
    backBtn_->setEnabled(!backStack_.isEmpty());
    fwdBtn_->setEnabled(!forwardStack_.isEmpty());
}

void ExplorerWindow::refreshCurrentDirectory() {
    const uint64_t myEpoch = scanEpoch_.fetch_add(1) + 1;
    const QString targetPath = currentPath_;
    const QString pin = !endpoint_.savedPin.isEmpty()
        ? endpoint_.savedPin
        : app_->config()->rememberedPin(endpoint_.id);

    uint8_t flags = protocol::ScanNonRecursive;
    if (!app_->config()->ignoreHiddenFiles()) flags |= protocol::ScanIncludeHidden;
    if (!app_->config()->ignoreJunkFiles()) flags |= protocol::ScanIncludeJunk;

    const QPointer<ExplorerWindow> self(this);
    const QString host = endpoint_.host;
    const uint16_t port = endpoint_.port;
    const QString hostName = QHostInfo::localHostName();

    QThreadPool::globalInstance()->start([self, myEpoch, targetPath, host, port, pin, hostName, flags]() {
        protocol::Flx1Client client;
        std::vector<device::RemoteFileEntry> entries;
        bool ok = false;
        if (client.connectAndHandshake(host, port, protocol::Role::Control, hostName, pin, 4000)) {
            ok = client.scanTree(targetPath.toStdString(), flags, entries);
        }
        if (!ok) return;

        if (auto* core = QCoreApplication::instance()) {
            QMetaObject::invokeMethod(core, [self, myEpoch, targetPath, entries = std::move(entries)]() mutable {
                if (!self || self->closed_.load()) return;
                if (self->scanEpoch_.load() != myEpoch || self->currentPath_ != targetPath) return;
                self->fileModel_->setEntries(targetPath, std::move(entries));
            }, Qt::QueuedConnection);
        }
    });
}

void ExplorerWindow::createNewFolder() {
    bool ok = false;
    const QString name = QInputDialog::getText(this, QStringLiteral("Nueva carpeta"),
                                               QStringLiteral("Nombre de la carpeta:"),
                                               QLineEdit::Normal, {}, &ok);
    if (!ok || name.trimmed().isEmpty()) return;

    const QString target = currentPath_ + QLatin1Char('/') + name.trimmed();
    const QString pin = !endpoint_.savedPin.isEmpty()
        ? endpoint_.savedPin
        : app_->config()->rememberedPin(endpoint_.id);
    protocol::Flx1Client client;
    if (client.connectAndHandshake(endpoint_.host, endpoint_.port, protocol::Role::Control,
                                   QHostInfo::localHostName(), pin, 4000)) {
        client.mkdir(target.toStdString());
        refreshCurrentDirectory();
    }
}

void ExplorerWindow::uploadFilesDialog() {
    const QStringList files = QFileDialog::getOpenFileNames(this, QStringLiteral("Subir archivos al teléfono"));
    if (!files.isEmpty()) enqueueUploadPaths(files);
}

void ExplorerWindow::downloadSelectedFiles() {
    auto checked = fileModel_->checkedEntries();
    if (checked.empty()) {
        const auto selection = treeView_->selectionModel()->selectedRows();
        for (const auto& proxyIdx : selection) {
            const QModelIndex src = proxyModel_->mapToSource(proxyIdx);
            if (const auto* e = fileModel_->entryAt(src.row())) checked.push_back(*e);
        }
    }
    if (checked.empty()) {
        QMessageBox::information(this, QStringLiteral("FluxCopy"), QStringLiteral("Selecciona al menos un archivo para descargar."));
        return;
    }
    const QString destDir = QFileDialog::getExistingDirectory(
        this, QStringLiteral("Guardar en carpeta de PC"), app_->config()->defaultReceiveFolder());
    if (!destDir.isEmpty()) {
        enqueueDownloadEntries(checked, destDir);
    }
}

void ExplorerWindow::showFileContextMenu(const QPoint& pos) {
    const auto* view = (viewStack_->currentIndex() == 0)
        ? static_cast<QAbstractItemView*>(treeView_)
        : static_cast<QAbstractItemView*>(gridView_);
    const QModelIndex proxyIdx = view->indexAt(pos);
    if (!proxyIdx.isValid()) return;
    const QModelIndex src = proxyModel_->mapToSource(proxyIdx);
    const auto* entry = fileModel_->entryAt(src.row());
    if (!entry) return;

    const QString itemName = QString::fromStdString(entry->name);
    const QString remotePath = currentPath_ + QLatin1Char('/') + itemName;

    QMenu menu(this);
    if (!entry->isDirectory) {
        menu.addAction(QStringLiteral("Descargar a PC"), this, &ExplorerWindow::downloadSelectedFiles);
    }
    menu.addAction(QStringLiteral("Renombrar"), this, [this, itemName, remotePath]() {
        bool ok = false;
        const QString nextName = QInputDialog::getText(this, QStringLiteral("Renombrar"),
                                                       QStringLiteral("Nuevo nombre:"),
                                                       QLineEdit::Normal, itemName, &ok);
        if (!ok || nextName.trimmed().isEmpty()) return;
        const QString pin = !endpoint_.savedPin.isEmpty()
            ? endpoint_.savedPin
            : app_->config()->rememberedPin(endpoint_.id);
        protocol::Flx1Client client;
        if (client.connectAndHandshake(endpoint_.host, endpoint_.port, protocol::Role::Control,
                                       QHostInfo::localHostName(), pin, 4000)) {
            client.renameMove(remotePath.toStdString(),
                              (currentPath_ + QLatin1Char('/') + nextName.trimmed()).toStdString(), false);
            refreshCurrentDirectory();
        }
    });
    menu.addAction(QStringLiteral("Eliminar"), this, [this, itemName, remotePath, isDir = entry->isDirectory]() {
        if (QMessageBox::question(this, QStringLiteral("Eliminar"),
                                  QStringLiteral("¿Eliminar '%1' del teléfono?").arg(itemName)) != QMessageBox::Yes) {
            return;
        }
        const QString pin = !endpoint_.savedPin.isEmpty()
            ? endpoint_.savedPin
            : app_->config()->rememberedPin(endpoint_.id);
        protocol::Flx1Client client;
        if (client.connectAndHandshake(endpoint_.host, endpoint_.port, protocol::Role::Control,
                                       QHostInfo::localHostName(), pin, 4000)) {
            client.remove(remotePath.toStdString(), isDir);
            refreshCurrentDirectory();
        }
    });
    menu.addSeparator();
    menu.addAction(QStringLiteral("Copiar ruta"), this, [remotePath]() {
        win::ClipboardBridge::setLocalClipboardText(remotePath);
    });
    menu.exec(view->viewport()->mapToGlobal(pos));
}

void ExplorerWindow::openClipboardDialog() {
    const QString pin = !endpoint_.savedPin.isEmpty()
        ? endpoint_.savedPin
        : app_->config()->rememberedPin(endpoint_.id);
    QString phoneText;
    QString err;
    win::ClipboardBridge::pullFromDevice(endpoint_, pin, phoneText, err);

    bool ok = false;
    const QString nextText = QInputDialog::getMultiLineText(
        this,
        QStringLiteral("Portapapeles · %1").arg(endpoint_.displayName),
        QStringLiteral("Texto actual del teléfono (edita y pulsa OK para enviar al teléfono):"),
        phoneText,
        &ok);
    if (ok) {
        win::ClipboardBridge::pushToDevice(endpoint_, pin, nextText, err);
    }
}

void ExplorerWindow::runSyncProfileMenu() {
    const auto profiles = app_->config()->syncProfiles();
    QMenu menu(this);
    for (const auto& p : profiles) {
        menu.addAction(QStringLiteral("Ejecutar: %1").arg(p.name), this, [this, p]() {
            const QString pin = !endpoint_.savedPin.isEmpty()
                ? endpoint_.savedPin
                : app_->config()->rememberedPin(endpoint_.id);
            QString err;
            auto plan = sync::SyncManager::planProfileSync(p, endpoint_.host, endpoint_.port, pin, endpoint_.id, err);
            if (!err.isEmpty()) {
                QMessageBox::warning(this, QStringLiteral("Perfiles Sync"), err);
                return;
            }
            if (plan.empty()) {
                QMessageBox::information(this, QStringLiteral("Perfiles Sync"), QStringLiteral("Todo está actualizado. 0 archivos pendientes."));
                return;
            }
            engine_.enqueueBatch(std::move(plan));
        });
    }
    menu.addSeparator();
    menu.addAction(QStringLiteral("Configurar perfiles Sync..."), this, [this]() {
        app_->openSettingsWindow(3);
    });
    menu.exec(QCursor::pos());
}

void ExplorerWindow::enqueueUploadPaths(const QStringList& localPaths) {
    if (localPaths.isEmpty()) return;
    const QString targetDir = currentPath_;
    const QString deviceId = endpoint_.id;
    const QPointer<ExplorerWindow> self(this);

    QThreadPool::globalInstance()->start([self, localPaths, targetDir, deviceId]() {
        std::vector<transfer::TransferEntry> tasks;
        const QString jobId = QUuid::createUuid().toString(QUuid::WithoutBraces);

        for (const QString& lp : localPaths) {
            const QFileInfo fi(lp);
            if (!fi.exists()) continue;
            if (fi.isFile()) {
                transfer::TransferEntry te;
                te.jobId = jobId.toStdString();
                te.deviceId = deviceId.toStdString();
                te.direction = transfer::Direction::PushToPhone;
                te.sourcePath = fi.absoluteFilePath().toStdString();
                te.destPath = (targetDir + QLatin1Char('/') + fi.fileName()).toStdString();
                te.sizeBytes = fi.size();
                te.mtimeMs = fi.lastModified().toMSecsSinceEpoch();
                tasks.push_back(std::move(te));
            } else if (fi.isDir()) {
                const QDir base(fi.absolutePath());
                QDirIterator it(fi.absoluteFilePath(), QDir::Files, QDirIterator::Subdirectories);
                while (it.hasNext()) {
                    it.next();
                    const QFileInfo sub = it.fileInfo();
                    const QString rel = base.relativeFilePath(sub.absoluteFilePath()).replace(QLatin1Char('\\'), QLatin1Char('/'));
                    transfer::TransferEntry te;
                    te.jobId = jobId.toStdString();
                    te.deviceId = deviceId.toStdString();
                    te.direction = transfer::Direction::PushToPhone;
                    te.sourcePath = sub.absoluteFilePath().toStdString();
                    te.destPath = (targetDir + QLatin1Char('/') + rel).toStdString();
                    te.sizeBytes = sub.size();
                    te.mtimeMs = sub.lastModified().toMSecsSinceEpoch();
                    tasks.push_back(std::move(te));
                }
            }
        }
        if (tasks.empty()) return;
        if (auto* core = QCoreApplication::instance()) {
            QMetaObject::invokeMethod(core, [self, tasks = std::move(tasks)]() mutable {
                if (!self || self->closed_.load()) return;
                self->engine_.enqueueBatch(std::move(tasks));
            }, Qt::QueuedConnection);
        }
    });
}

void ExplorerWindow::enqueueDownloadEntries(
    const std::vector<device::RemoteFileEntry>& entries,
    const QString& destFolder) {
    std::vector<transfer::TransferEntry> tasks;
    const QString jobId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString pin = !endpoint_.savedPin.isEmpty()
        ? endpoint_.savedPin
        : app_->config()->rememberedPin(endpoint_.id);

    for (const auto& e : entries) {
        const QString remotePath = currentPath_ + QLatin1Char('/') + QString::fromStdString(e.name);
        if (!e.isDirectory) {
            transfer::TransferEntry te;
            te.jobId = jobId.toStdString();
            te.deviceId = endpoint_.id.toStdString();
            te.direction = transfer::Direction::PullToPc;
            te.sourcePath = remotePath.toStdString();
            te.destPath = QDir(destFolder).filePath(QString::fromStdString(e.name)).toStdString();
            te.sizeBytes = e.sizeBytes;
            te.mtimeMs = e.mtimeMs;
            tasks.push_back(std::move(te));
        } else {
            protocol::Flx1Client client;
            if (client.connectAndHandshake(endpoint_.host, endpoint_.port, protocol::Role::Control,
                                           QHostInfo::localHostName(), pin, 5000)) {
                std::vector<device::RemoteFileEntry> tree;
                if (client.scanTree(remotePath.toStdString(), 0, tree)) {
                    for (const auto& sub : tree) {
                        if (sub.isDirectory) continue;
                        const QString rel = QString::fromStdString(sub.relativePath);
                        transfer::TransferEntry te;
                        te.jobId = jobId.toStdString();
                        te.deviceId = endpoint_.id.toStdString();
                        te.direction = transfer::Direction::PullToPc;
                        te.sourcePath = (remotePath + QLatin1Char('/') + rel).toStdString();
                        te.destPath = QDir(destFolder).filePath(QString::fromStdString(e.name) + QLatin1Char('/') + rel).toStdString();
                        te.sizeBytes = sub.sizeBytes;
                        te.mtimeMs = sub.mtimeMs;
                        tasks.push_back(std::move(te));
                    }
                }
            }
        }
    }
    if (!tasks.empty()) engine_.enqueueBatch(std::move(tasks));
}

QStringList ExplorerWindow::stageFilesForOutboundDrag(const std::vector<device::RemoteFileEntry>& entries) {
    QStringList staged;
    const QString stageDir = QStandardPaths::writableLocation(QStandardPaths::TempLocation) +
                             QStringLiteral("/FluxCopyDrag/") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    QDir().mkpath(stageDir);
    const QString pin = !endpoint_.savedPin.isEmpty()
        ? endpoint_.savedPin
        : app_->config()->rememberedPin(endpoint_.id);

    protocol::Flx1Client client;
    if (!client.connectAndHandshake(endpoint_.host, endpoint_.port, protocol::Role::DataWorker,
                                    QHostInfo::localHostName(), pin, 4000)) {
        return staged;
    }

    std::atomic<bool> neverCancel{false};
    for (const auto& e : entries) {
        if (e.isDirectory) continue;
        const QString remote = currentPath_ + QLatin1Char('/') + QString::fromStdString(e.name);
        const QString local = QDir(stageDir).filePath(QString::fromStdString(e.name));
        if (client.pullFile(remote.toStdString(), local, 0, -1, true, true, {}, neverCancel)) {
            staged.append(local);
        }
    }
    return staged;
}

void ExplorerWindow::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
        dropOverlay_->setGeometry(viewStack_->geometry().adjusted(8, 8, -8, -8));
        dropOverlay_->setVisible(true);
        dropOverlay_->raise();
    }
}

void ExplorerWindow::dragLeaveEvent(QDragLeaveEvent*) {
    dropOverlay_->setVisible(false);
}

void ExplorerWindow::dropEvent(QDropEvent* event) {
    dropOverlay_->setVisible(false);
    if (!event->mimeData()->hasUrls()) return;
    QStringList localPaths;
    for (const QUrl& u : event->mimeData()->urls()) {
        if (u.isLocalFile()) localPaths.append(u.toLocalFile());
    }
    if (!localPaths.isEmpty()) {
        enqueueUploadPaths(localPaths);
        event->acceptProposedAction();
    }
}

void ExplorerWindow::resizeEvent(QResizeEvent* event) {
    FramelessWindow::resizeEvent(event);
    if (dropOverlay_ && dropOverlay_->isVisible()) {
        dropOverlay_->setGeometry(viewStack_->geometry().adjusted(8, 8, -8, -8));
    }
}

void ExplorerWindow::closeEvent(QCloseEvent* event) {
    closed_.store(true);
    scanEpoch_.fetch_add(1);
    engine_.cancelAll();
    emit windowClosed(endpoint_.id);
    FramelessWindow::closeEvent(event);
}

void ExplorerWindow::refreshIconsForTheme() {
    const auto& pal = app_->theme()->palette();
    backBtn_->setIcon(SvgIcons::icon(QStringLiteral("back"), QColor(pal.text2), 15));
    fwdBtn_->setIcon(SvgIcons::icon(QStringLiteral("forward"), QColor(pal.text2), 15));
    upBtn_->setIcon(SvgIcons::icon(QStringLiteral("up"), QColor(pal.text2), 15));
    listViewBtn_->setIcon(SvgIcons::icon(QStringLiteral("list"), QColor(pal.cyan), 14));
    gridViewBtn_->setIcon(SvgIcons::icon(QStringLiteral("grid"), QColor(pal.text3), 14));
    rebuildBreadcrumbs();
}

} // namespace fluxcopy::ui
