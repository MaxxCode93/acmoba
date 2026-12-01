#include "ui/surfaces/SettingsWindow.h"

#include "app/FluxCopyApp.h"
#include "core/device/AdbBridge.h"
#include "core/win/WindowsIntegration.h"
#include "ui/theme/SvgIcons.h"
#include "ui/theme/ThemeManager.h"
#include "ui/widgets/CustomControls.h"

#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QStackedWidget>
#include <QStyle>
#include <QUuid>
#include <QVBoxLayout>
#include <algorithm>

namespace fluxcopy::ui {

SettingsWindow::SettingsWindow(app::FluxCopyApp* app, QWidget* parent)
    : FramelessWindow(app->theme(), false, parent), app_(app) {
    resize(880, 640);
    setMinimumSize(760, 540);
    setWindowTitleText(QStringLiteral("Ajustes"), QStringLiteral("FluxCopy"));

    const auto& pal = app_->theme()->palette();
    auto* body = new QWidget(this);
    auto* bLay = new QHBoxLayout(body);
    bLay->setContentsMargins(0, 0, 0, 0);
    bLay->setSpacing(0);

    auto* nav = new QFrame(body);
    nav->setObjectName(QStringLiteral("Sidebar"));
    nav->setFixedWidth(205);
    auto* nLay = new QVBoxLayout(nav);
    nLay->setContentsMargins(8, 12, 8, 12);
    nLay->setSpacing(2);

    struct NavSpec { QString label; QString icon; };
    const QList<NavSpec> navs = {
        {QStringLiteral("Rendimiento"), QStringLiteral("bolt")},
        {QStringLiteral("Reglas y exclusiones"), QStringLiteral("list")},
        {QStringLiteral("Sistema Windows"), QStringLiteral("storage")},
        {QStringLiteral("Perfiles Sync"), QStringLiteral("sync")},
        {QStringLiteral("Avanzado"), QStringLiteral("settings")}
    };

    for (int i = 0; i < navs.size(); ++i) {
        auto* btn = new QPushButton(navs[i].label, nav);
        btn->setObjectName(QStringLiteral("QuickNavBtn"));
        btn->setIcon(SvgIcons::icon(navs[i].icon, QColor(pal.text2), 14));
        connect(btn, &QPushButton::clicked, this, [this, i]() { selectSection(i); });
        navButtons_.append(btn);
        nLay->addWidget(btn);
    }
    nLay->addStretch();
    bLay->addWidget(nav);

    stack_ = new QStackedWidget(body);
    stack_->addWidget(buildPerformancePage());
    stack_->addWidget(buildRulesPage());
    stack_->addWidget(buildWindowsSystemPage());
    stack_->addWidget(buildSyncProfilesPage());
    stack_->addWidget(buildAdvancedPage());
    bLay->addWidget(stack_, 1);

    contentLayout()->addWidget(body, 1);

    auto* foot = new QFrame(this);
    foot->setObjectName(QStringLiteral("FooterBar"));
    auto* fLay = new QHBoxLayout(foot);
    fLay->setContentsMargins(20, 12, 20, 12);
    auto* verLbl = new QLabel(QStringLiteral("FluxCopy v1.0.0 · FLX1 rev 4 · Qt %1").arg(QString::fromLatin1(qVersion())), foot);
    verLbl->setObjectName(QStringLiteral("DimText"));
    verLbl->setStyleSheet(QStringLiteral("font-family: 'Cascadia Code', monospace; font-size: 10.5px;"));

    auto* resetBtn = new QPushButton(QStringLiteral("Restablecer"), foot);
    resetBtn->setObjectName(QStringLiteral("GhostBtn"));
    connect(resetBtn, &QPushButton::clicked, this, &SettingsWindow::resetAllDefaults);

    auto* saveBtn = new QPushButton(QStringLiteral("Guardar cambios"), foot);
    saveBtn->setObjectName(QStringLiteral("PrimaryBtn"));
    connect(saveBtn, &QPushButton::clicked, this, &SettingsWindow::saveAndApply);

    fLay->addWidget(verLbl);
    fLay->addStretch();
    fLay->addWidget(resetBtn);
    fLay->addWidget(saveBtn);
    contentLayout()->addWidget(foot);

    selectSection(0);
}

QWidget* SettingsWindow::makeSettingRow(const QString& title, const QString& desc, QWidget* control) {
    auto* row = new QFrame(this);
    row->setObjectName(QStringLiteral("SettingRow"));
    auto* lay = new QHBoxLayout(row);
    lay->setContentsMargins(14, 11, 14, 11);
    lay->setSpacing(14);

    auto* col = new QVBoxLayout();
    col->setSpacing(2);
    auto* t = new QLabel(title, row);
    t->setStyleSheet(QStringLiteral("font-size: 12.5px; font-weight: 500;"));
    auto* d = new QLabel(desc, row);
    d->setWordWrap(true);
    d->setObjectName(QStringLiteral("DimText"));
    d->setStyleSheet(QStringLiteral("font-size: 10.5px;"));
    col->addWidget(t);
    col->addWidget(d);

    lay->addLayout(col, 1);
    lay->addWidget(control);
    return row;
}

static QWidget* wrapScrollPage(QWidget* content) {
    auto* scroll = new QScrollArea();
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setStyleSheet(QStringLiteral("background: transparent;"));
    scroll->setWidget(content);
    return scroll;
}

QWidget* SettingsWindow::buildPerformancePage() {
    auto* page = new QWidget();
    auto* lay = new QVBoxLayout(page);
    lay->setContentsMargins(24, 20, 24, 20);
    lay->setSpacing(8);

    auto* cfg = app_->config();

    workersSeg_ = new SegmentedControl(app_->theme(), {QStringLiteral("1"), QStringLiteral("2"), QStringLiteral("4"), QStringLiteral("8"), QStringLiteral("12"), QStringLiteral("16")}, page);
    const QList<int> workerChoices = {1, 2, 4, 8, 12, 16};
    const int curW = cfg->parallelWorkers();
    int wIdx = 3;
    for (int i = 0; i < workerChoices.size(); ++i) {
        if (workerChoices[i] == curW) wIdx = i;
    }
    workersSeg_->setCurrentIndex(wIdx);
    lay->addWidget(makeSettingRow(
        QStringLiteral("Workers paralelos"),
        QStringLiteral("Conexiones DATA_WORKER simultáneas (1–16)"),
        workersSeg_));

    burstSeg_ = new SegmentedControl(app_->theme(), {QStringLiteral("512K"), QStringLiteral("2MB"), QStringLiteral("4MB")}, page);
    const int64_t bt = cfg->burstThresholdBytes();
    burstSeg_->setCurrentIndex(bt <= 512 * 1024 ? 0 : (bt >= 4 * 1024 * 1024 ? 2 : 1));
    lay->addWidget(makeSettingRow(
        QStringLiteral("Umbral Modo Ráfaga"),
        QStringLiteral("Archivos menores a este tamaño se agrupan en PULL_BATCH / PUSH_BATCH"),
        burstSeg_));

    auto* bufWrap = new QWidget(page);
    auto* bufLay = new QHBoxLayout(bufWrap);
    bufLay->setContentsMargins(0, 0, 0, 0);
    ioBufferSlider_ = new QSlider(Qt::Horizontal, bufWrap);
    ioBufferSlider_->setFixedWidth(130);
    ioBufferSlider_->setRange(1, 16);
    ioBufferSlider_->setValue(std::clamp(cfg->ioBufferBytes() / 262144, 1, 16));
    ioBufferValLbl_ = new QLabel(QStringLiteral("%1 KB").arg(ioBufferSlider_->value() * 256), bufWrap);
    ioBufferValLbl_->setObjectName(QStringLiteral("AccentText"));
    ioBufferValLbl_->setStyleSheet(QStringLiteral("font-family: 'Cascadia Code', monospace; min-width: 60px;"));
    connect(ioBufferSlider_, &QSlider::valueChanged, this, [this](int val) {
        const int kb = val * 256;
        ioBufferValLbl_->setText(kb >= 1024 ? QStringLiteral("%1 MB").arg(kb / 1024.0, 0, 'f', 2) : QStringLiteral("%1 KB").arg(kb));
    });
    bufLay->addWidget(ioBufferValLbl_);
    bufLay->addWidget(ioBufferSlider_);
    lay->addWidget(makeSettingRow(
        QStringLiteral("Tamaño de buffer I/O"),
        QStringLiteral("Bloque de lectura/escritura por worker"),
        bufWrap));

    xxHashSwitch_ = new ToggleSwitch(app_->theme(), cfg->verifyXxHash64(), page);
    lay->addWidget(makeSettingRow(
        QStringLiteral("Verificación xxHash64 al vuelo"),
        QStringLiteral("Calcula el hash durante el streaming sin doble lectura"),
        xxHashSwitch_));

    mtimeSwitch_ = new ToggleSwitch(app_->theme(), cfg->preserveMtime(), page);
    lay->addWidget(makeSettingRow(
        QStringLiteral("Preservar mtime"),
        QStringLiteral("Mantiene la fecha real de modificación del archivo original"),
        mtimeSwitch_));

    auto* limWrap = new QWidget(page);
    auto* limLay = new QHBoxLayout(limWrap);
    limLay->setContentsMargins(0, 0, 0, 0);
    speedLimitEdit_ = new QLineEdit(limWrap);
    speedLimitEdit_->setFixedWidth(72);
    speedLimitEdit_->setText(QString::number(cfg->speedLimitMbps()));
    speedLimitSwitch_ = new ToggleSwitch(app_->theme(), cfg->speedLimitMbps() > 0, limWrap);
    limLay->addWidget(speedLimitEdit_);
    limLay->addWidget(new QLabel(QStringLiteral("MB/s"), limWrap));
    limLay->addWidget(speedLimitSwitch_);
    lay->addWidget(makeSettingRow(
        QStringLiteral("Límite de velocidad"),
        QStringLiteral("Útil en Wi-Fi para no saturar la red (0 = ilimitado)"),
        limWrap));

    lay->addStretch();
    return wrapScrollPage(page);
}

QWidget* SettingsWindow::buildRulesPage() {
    auto* page = new QWidget();
    auto* lay = new QVBoxLayout(page);
    lay->setContentsMargins(24, 20, 24, 20);
    lay->setSpacing(8);
    auto* cfg = app_->config();

    junkSwitch_ = new ToggleSwitch(app_->theme(), cfg->ignoreJunkFiles(), page);
    lay->addWidget(makeSettingRow(
        QStringLiteral("Ignorar .thumbnails y .trashed-*"),
        QStringLiteral("Excluye cachés de galería y archivos en papelera"),
        junkSwitch_));

    hiddenSwitch_ = new ToggleSwitch(app_->theme(), cfg->ignoreHiddenFiles(), page);
    lay->addWidget(makeSettingRow(
        QStringLiteral("Ignorar archivos ocultos"),
        QStringLiteral("Excluye entradas que comiencen por punto (.)"),
        hiddenSwitch_));

    autoOrgSwitch_ = new ToggleSwitch(app_->theme(), cfg->autoOrganizePhotos(), page);
    lay->addWidget(makeSettingRow(
        QStringLiteral("Auto-organizar fotos/videos"),
        QStringLiteral("Estructura destino YYYY/MM al importar desde cámara"),
        autoOrgSwitch_));

    exclusionsEdit_ = new QLineEdit(cfg->customExclusions().join(QStringLiteral(", ")), page);
    exclusionsEdit_->setFixedWidth(240);
    lay->addWidget(makeSettingRow(
        QStringLiteral("Patrones excluidos"),
        QStringLiteral("Lista separada por comas (ej. *.tmp, Thumbs.db)"),
        exclusionsEdit_));

    lay->addStretch();
    return wrapScrollPage(page);
}

QWidget* SettingsWindow::buildWindowsSystemPage() {
    auto* page = new QWidget();
    auto* lay = new QVBoxLayout(page);
    lay->setContentsMargins(24, 20, 24, 20);
    lay->setSpacing(8);
    auto* cfg = app_->config();

    themeSeg_ = new SegmentedControl(app_->theme(), {QStringLiteral("Sistema"), QStringLiteral("Claro"), QStringLiteral("Oscuro")}, page);
    themeSeg_->setCurrentIndex(static_cast<int>(cfg->themeMode()));
    connect(themeSeg_, &SegmentedControl::currentIndexChanged, this, [this](int idx) {
        app_->config()->setThemeMode(static_cast<app::ThemeMode>(idx));
    });
    lay->addWidget(makeSettingRow(
        QStringLiteral("Tema de la aplicación"),
        QStringLiteral("Elige tema del sistema Windows, claro u oscuro"),
        themeSeg_));

    micaSwitch_ = new ToggleSwitch(app_->theme(), cfg->enableMica(), page);
    lay->addWidget(makeSettingRow(
        QStringLiteral("Efecto Mica en Windows 11"),
        QStringLiteral("Aplica backdrop nativo vía DwmSetWindowAttribute"),
        micaSwitch_));

    autostartSwitch_ = new ToggleSwitch(app_->theme(), win::WindowsIntegration::isAutostartEnabled(), page);
    lay->addWidget(makeSettingRow(
        QStringLiteral("Iniciar con Windows"),
        QStringLiteral("Arranque automático en bandeja al iniciar sesión (HKCU\\Run)"),
        autostartSwitch_));

    contextMenuSwitch_ = new ToggleSwitch(app_->theme(), win::WindowsIntegration::isContextMenuEnabled(), page);
    lay->addWidget(makeSettingRow(
        QStringLiteral("Menú contextual \"Enviar con FluxCopy\""),
        QStringLiteral("Registra sin requerir Administrador (HKCU\\Software\\Classes)"),
        contextMenuSwitch_));

    auto* adbWrap = new QWidget(page);
    auto* adbLay = new QHBoxLayout(adbWrap);
    adbLay->setContentsMargins(0, 0, 0, 0);
    adbPathEdit_ = new QLineEdit(cfg->adbExecutablePath(), adbWrap);
    adbPathEdit_->setPlaceholderText(device::AdbBridge::autoDetectAdbExecutable());
    adbPathEdit_->setFixedWidth(210);
    auto* adbBrowse = new QPushButton(QStringLiteral("Examinar"), adbWrap);
    connect(adbBrowse, &QPushButton::clicked, this, [this]() {
        const QString p = QFileDialog::getOpenFileName(this, QStringLiteral("Seleccionar adb.exe"), adbPathEdit_->text(), QStringLiteral("adb.exe (adb.exe);;Todos (*.*)"));
        if (!p.isEmpty()) adbPathEdit_->setText(p);
    });
    adbLay->addWidget(adbPathEdit_);
    adbLay->addWidget(adbBrowse);
    lay->addWidget(makeSettingRow(
        QStringLiteral("Ruta de adb.exe"),
        QStringLiteral("Autodetección o ruta manual al Android Platform Tools"),
        adbWrap));

    auto* apkWrap = new QWidget(page);
    auto* apkLay = new QHBoxLayout(apkWrap);
    apkLay->setContentsMargins(0, 0, 0, 0);
    apkPathEdit_ = new QLineEdit(cfg->apkBundlePath(), apkWrap);
    apkPathEdit_->setFixedWidth(210);
    auto* apkBrowse = new QPushButton(QStringLiteral("Examinar"), apkWrap);
    connect(apkBrowse, &QPushButton::clicked, this, [this]() {
        const QString p = QFileDialog::getOpenFileName(this, QStringLiteral("Seleccionar APK FluxCopy"), apkPathEdit_->text(), QStringLiteral("APK (*.apk)"));
        if (!p.isEmpty()) apkPathEdit_->setText(p);
    });
    apkLay->addWidget(apkPathEdit_);
    apkLay->addWidget(apkBrowse);
    lay->addWidget(makeSettingRow(
        QStringLiteral("APK de FluxCopy"),
        QStringLiteral("Paquete usado para instalación automática vía ADB"),
        apkWrap));

    lay->addStretch();
    return wrapScrollPage(page);
}

QWidget* SettingsWindow::buildSyncProfilesPage() {
    auto* page = new QWidget();
    auto* lay = new QVBoxLayout(page);
    lay->setContentsMargins(24, 20, 24, 20);
    lay->setSpacing(10);

    auto* addBtn = new QPushButton(QStringLiteral("Nuevo perfil de sincronización"), page);
    addBtn->setObjectName(QStringLiteral("PrimaryBtn"));
    connect(addBtn, &QPushButton::clicked, this, [this]() {
        bool ok = false;
        const QString name = QInputDialog::getText(this, QStringLiteral("Nuevo perfil Sync"), QStringLiteral("Nombre del perfil:"), QLineEdit::Normal, QStringLiteral("Respaldo Documentos"), &ok);
        if (!ok || name.trimmed().isEmpty()) return;
        const QString remote = QInputDialog::getText(this, QStringLiteral("Ruta remota Android"), QStringLiteral("Carpeta en Android:"), QLineEdit::Normal, QStringLiteral("/storage/emulated/0/Documents"), &ok);
        if (!ok || remote.trimmed().isEmpty()) return;
        const QString local = QFileDialog::getExistingDirectory(this, QStringLiteral("Carpeta local en PC"), app_->config()->defaultReceiveFolder());
        if (local.isEmpty()) return;

        auto list = app_->config()->syncProfiles();
        sync::SyncProfile p;
        p.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        p.name = name.trimmed();
        p.remotePath = remote.trimmed();
        p.localPath = local;
        list.push_back(std::move(p));
        app_->config()->setSyncProfiles(list);
        reloadSyncList();
    });

    syncListLay_ = new QVBoxLayout();
    syncListLay_->setSpacing(6);
    lay->addWidget(addBtn, 0, Qt::AlignLeft);
    lay->addLayout(syncListLay_);
    lay->addStretch();
    reloadSyncList();
    return wrapScrollPage(page);
}

void SettingsWindow::reloadSyncList() {
    while (QLayoutItem* item = syncListLay_->takeAt(0)) {
        if (item->widget()) item->widget()->deleteLater();
        delete item;
    }
    const auto profiles = app_->config()->syncProfiles();
    for (size_t i = 0; i < profiles.size(); ++i) {
        const auto& p = profiles[i];
        auto* delBtn = new QPushButton(QStringLiteral("Eliminar"), this);
        connect(delBtn, &QPushButton::clicked, this, [this, id = p.id]() {
            auto list = app_->config()->syncProfiles();
            list.erase(std::remove_if(list.begin(), list.end(), [&id](const auto& x) { return x.id == id; }), list.end());
            app_->config()->setSyncProfiles(list);
            reloadSyncList();
        });
        syncListLay_->addWidget(makeSettingRow(
            p.name,
            QStringLiteral("%1 → %2%3").arg(p.remotePath, p.localPath, p.organizeByYearMonth ? QStringLiteral(" · YYYY/MM") : QString()),
            delBtn));
    }
}

QWidget* SettingsWindow::buildAdvancedPage() {
    auto* page = new QWidget();
    auto* lay = new QVBoxLayout(page);
    lay->setContentsMargins(24, 20, 24, 20);
    lay->setSpacing(8);
    auto* cfg = app_->config();

    portEdit_ = new QLineEdit(QString::number(cfg->defaultPort()), page);
    portEdit_->setFixedWidth(96);
    lay->addWidget(makeSettingRow(
        QStringLiteral("Puerto TCP FLX1 por defecto"),
        QStringLiteral("Debe coincidir con el puerto configurado en Android (39876)"),
        portEdit_));

    mdnsSwitch_ = new ToggleSwitch(app_->theme(), cfg->enableMdns(), page);
    lay->addWidget(makeSettingRow(
        QStringLiteral("Descubrimiento Wi-Fi mDNS (_fluxcopy._tcp.)"),
        QStringLiteral("Detecta teléfonos automáticamente en la red local"),
        mdnsSwitch_));

    autoLaunchSwitch_ = new ToggleSwitch(app_->theme(), cfg->autoLaunchAndroid(), page);
    lay->addWidget(makeSettingRow(
        QStringLiteral("Auto-lanzar app Android vía ADB"),
        QStringLiteral("Arranca el servidor FLX1 en segundo plano si no está corriendo"),
        autoLaunchSwitch_));

    autoStopSwitch_ = new ToggleSwitch(app_->theme(), cfg->autoStopAndroid(), page);
    lay->addWidget(makeSettingRow(
        QStringLiteral("Auto-detener app Android al finalizar"),
        QStringLiteral("Solo se detiene si Windows la inició (respeta sesiones manuales)"),
        autoStopSwitch_));

    auto* clearBtn = new QPushButton(QStringLiteral("Limpiar historial"), page);
    connect(clearBtn, &QPushButton::clicked, this, [this]() {
        app_->queueDb()->clearHistory();
        QMessageBox::information(this, QStringLiteral("FluxCopy"), QStringLiteral("Historial SQLite limpiado."));
    });
    lay->addWidget(makeSettingRow(
        QStringLiteral("Base de datos de cola SQLite"),
        QStringLiteral("Elimina registros completados y fallidos antiguos"),
        clearBtn));

    lay->addStretch();
    return wrapScrollPage(page);
}

void SettingsWindow::selectSection(int index) {
    if (index < 0 || index >= stack_->count()) return;
    stack_->setCurrentIndex(index);
    for (int i = 0; i < navButtons_.size(); ++i) {
        navButtons_[i]->setProperty("active", i == index);
        navButtons_[i]->style()->unpolish(navButtons_[i]);
        navButtons_[i]->style()->polish(navButtons_[i]);
    }
}

void SettingsWindow::saveAndApply() {
    auto* cfg = app_->config();

    const int workerChoices[] = {1, 2, 4, 8, 12, 16};
    cfg->setParallelWorkers(workerChoices[workersSeg_->currentIndex()]);

    const int64_t burstChoices[] = {512LL * 1024LL, 2LL * 1024LL * 1024LL, 4LL * 1024LL * 1024LL};
    cfg->setBurstThresholdBytes(burstChoices[burstSeg_->currentIndex()]);

    cfg->setIoBufferBytes(ioBufferSlider_->value() * 262144);
    cfg->setVerifyXxHash64(xxHashSwitch_->isChecked());
    cfg->setPreserveMtime(mtimeSwitch_->isChecked());
    cfg->setSpeedLimitMbps(speedLimitSwitch_->isChecked() ? speedLimitEdit_->text().toInt() : 0);

    cfg->setIgnoreJunkFiles(junkSwitch_->isChecked());
    cfg->setIgnoreHiddenFiles(hiddenSwitch_->isChecked());
    cfg->setAutoOrganizePhotos(autoOrgSwitch_->isChecked());

    QStringList ex;
    for (const QString& part : exclusionsEdit_->text().split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        ex.append(part.trimmed());
    }
    cfg->setCustomExclusions(ex);

    cfg->setThemeMode(static_cast<app::ThemeMode>(themeSeg_->currentIndex()));
    cfg->setEnableMica(micaSwitch_->isChecked());
    win::WindowsIntegration::setAutostartEnabled(autostartSwitch_->isChecked());
    win::WindowsIntegration::setContextMenuEnabled(contextMenuSwitch_->isChecked());
    cfg->setAdbExecutablePath(adbPathEdit_->text());
    cfg->setApkBundlePath(apkPathEdit_->text());

    bool okPort = false;
    const int p = portEdit_->text().toInt(&okPort);
    if (okPort && p >= 1024 && p <= 65535) {
        cfg->setDefaultPort(static_cast<uint16_t>(p));
    }
    cfg->setEnableMdns(mdnsSwitch_->isChecked());
    cfg->setAutoLaunchAndroid(autoLaunchSwitch_->isChecked());
    cfg->setAutoStopAndroid(autoStopSwitch_->isChecked());

    app_->deviceManager()->refreshNow();
    close();
}

void SettingsWindow::resetAllDefaults() {
    if (QMessageBox::question(this, QStringLiteral("Restablecer"), QStringLiteral("¿Restaurar todos los valores por defecto?")) == QMessageBox::Yes) {
        app_->config()->resetDefaults();
        close();
    }
}

} // namespace fluxcopy::ui
