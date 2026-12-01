#include "ui/surfaces/TrayFlyoutWindow.h"

#include "app/FluxCopyApp.h"
#include "core/win/WindowsIntegration.h"
#include "ui/theme/SvgIcons.h"
#include "ui/theme/ThemeManager.h"
#include "ui/widgets/CustomControls.h"

#include <QApplication>
#include <QCursor>
#include <QEvent>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScreen>
#include <QShowEvent>
#include <QVBoxLayout>

namespace fluxcopy::ui {

namespace {

QString formatFreeGb(int64_t bytes) {
    if (bytes < 0) return QStringLiteral("—");
    const double gb = static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0);
    return QString::number(gb, 'f', gb >= 100.0 ? 0 : 1) + QStringLiteral(" GB libres");
}

} // namespace

TrayFlyoutWindow::TrayFlyoutWindow(app::FluxCopyApp* app, QWidget* parent)
    : QWidget(parent), app_(app) {
    setWindowFlags(Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setFixedWidth(400);

    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);

    auto* root = new QFrame(this);
    root->setObjectName(QStringLiteral("FlyoutRoot"));
    outer->addWidget(root);

    auto* mainLay = new QVBoxLayout(root);
    mainLay->setContentsMargins(0, 0, 0, 0);
    mainLay->setSpacing(0);

    auto* head = new QFrame(root);
    auto* headLay = new QHBoxLayout(head);
    headLay->setContentsMargins(16, 14, 14, 12);
    headLay->setSpacing(10);

    auto* logoBox = new QFrame(head);
    logoBox->setFixedSize(30, 30);
    logoBox->setStyleSheet(QStringLiteral(
        "background: qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 #0B1324, stop:1 #162035);"
        "border: 1px solid rgba(0, 229, 255, 95);"
        "border-radius: 8px;"));
    auto* logoLay = new QHBoxLayout(logoBox);
    logoLay->setContentsMargins(4, 4, 4, 4);
    auto* svgLogo = new QLabel(logoBox);
    svgLogo->setStyleSheet(QStringLiteral("background: transparent; border: none;"));
    svgLogo->setAlignment(Qt::AlignCenter);
    svgLogo->setPixmap(SvgIcons::renderResource(QStringLiteral(":/icons/fluxcopy_mark.svg"), 20));
    logoLay->addWidget(svgLogo);

    auto* titleCol = new QVBoxLayout();
    titleCol->setSpacing(1);
    auto* titleLbl = new QLabel(QStringLiteral("<b>FluxCopy</b>"), head);
    titleLbl->setStyleSheet(QStringLiteral("font-size: 13.5px;"));
    subLabel_ = new QLabel(QStringLiteral("0 dispositivos · v1.0.0"), head);
    subLabel_->setObjectName(QStringLiteral("DimText"));
    subLabel_->setStyleSheet(QStringLiteral("font-family: 'Cascadia Code', monospace; font-size: 10.5px;"));
    titleCol->addWidget(titleLbl);
    titleCol->addWidget(subLabel_);

    auto* refreshBtn = new QPushButton(head);
    refreshBtn->setObjectName(QStringLiteral("IconBtn"));
    refreshBtn->setFixedSize(30, 30);
    refreshBtn->setToolTip(QStringLiteral("Actualizar dispositivos"));
    refreshBtn->setIcon(SvgIcons::icon(QStringLiteral("refresh"), QColor(app_->theme()->palette().text2), 15));
    connect(refreshBtn, &QPushButton::clicked, this, [this]() {
        app_->deviceManager()->refreshNow();
    });

    auto* setBtn = new QPushButton(head);
    setBtn->setObjectName(QStringLiteral("IconBtn"));
    setBtn->setFixedSize(30, 30);
    setBtn->setToolTip(QStringLiteral("Ajustes"));
    setBtn->setIcon(SvgIcons::icon(QStringLiteral("settings"), QColor(app_->theme()->palette().text2), 15));
    connect(setBtn, &QPushButton::clicked, this, [this]() {
        hide();
        app_->openSettingsWindow(0);
    });

    headLay->addWidget(logoBox);
    headLay->addLayout(titleCol, 1);
    headLay->addWidget(refreshBtn);
    headLay->addWidget(setBtn);
    mainLay->addWidget(head);

    auto* sep1 = new QFrame(root);
    sep1->setFixedHeight(1);
    sep1->setStyleSheet(QStringLiteral("background: %1;").arg(app_->theme()->palette().border1));
    mainLay->addWidget(sep1);

    auto* sec = new QWidget(root);
    auto* secLay = new QVBoxLayout(sec);
    secLay->setContentsMargins(12, 10, 12, 10);
    secLay->setSpacing(6);

    auto* secHead = new QHBoxLayout();
    auto* secTitle = new QLabel(QStringLiteral("DISPOSITIVOS CONECTADOS"), sec);
    secTitle->setObjectName(QStringLiteral("DimText"));
    secTitle->setStyleSheet(QStringLiteral("font-size: 10px; font-weight: 700; letter-spacing: 0.7px;"));
    countBadge_ = new QLabel(QStringLiteral("0"), sec);
    countBadge_->setStyleSheet(QStringLiteral(
        "background: %1; color: %2; font-family: 'Cascadia Code', monospace;"
        "font-size: 10px; font-weight: 700; padding: 1px 7px; border-radius: 8px;")
                                   .arg(app_->theme()->palette().bg4, app_->theme()->palette().cyan));
    secHead->addWidget(secTitle);
    secHead->addStretch();
    secHead->addWidget(countBadge_);
    secLay->addLayout(secHead);

    cardsLayout_ = new QVBoxLayout();
    cardsLayout_->setSpacing(4);
    secLay->addLayout(cardsLayout_);
    mainLay->addWidget(sec);

    auto* sep2 = new QFrame(root);
    sep2->setFixedHeight(1);
    sep2->setStyleSheet(QStringLiteral("background: %1;").arg(app_->theme()->palette().border1));
    mainLay->addWidget(sep2);

    auto* togglesBox = new QWidget(root);
    auto* tLay = new QVBoxLayout(togglesBox);
    tLay->setContentsMargins(16, 6, 16, 6);
    tLay->setSpacing(4);

    auto makeToggleRow = [this, togglesBox](const QString& title, const QString& desc, bool initVal, ToggleSwitch** outSw) {
        auto* row = new QWidget(togglesBox);
        auto* rLay = new QHBoxLayout(row);
        rLay->setContentsMargins(0, 6, 0, 6);
        auto* textCol = new QVBoxLayout();
        textCol->setSpacing(1);
        auto* t = new QLabel(title, row);
        t->setStyleSheet(QStringLiteral("font-size: 12px; font-weight: 500;"));
        auto* d = new QLabel(desc, row);
        d->setObjectName(QStringLiteral("DimText"));
        d->setStyleSheet(QStringLiteral("font-size: 10px;"));
        textCol->addWidget(t);
        textCol->addWidget(d);
        *outSw = new ToggleSwitch(app_->theme(), initVal, row);
        rLay->addLayout(textCol, 1);
        rLay->addWidget(*outSw);
        return row;
    };

    tLay->addWidget(makeToggleRow(
        QStringLiteral("Iniciar con Windows"),
        QStringLiteral("Arranque automático al iniciar sesión"),
        win::WindowsIntegration::isAutostartEnabled(),
        &autostartSwitch_));

    tLay->addWidget(makeToggleRow(
        QStringLiteral("Menú contextual"),
        QStringLiteral("\"Enviar con FluxCopy\" en el Explorador"),
        win::WindowsIntegration::isContextMenuEnabled(),
        &contextMenuSwitch_));

    connect(autostartSwitch_, &ToggleSwitch::toggled, this, [](bool on) {
        win::WindowsIntegration::setAutostartEnabled(on);
    });
    connect(contextMenuSwitch_, &ToggleSwitch::toggled, this, [](bool on) {
        win::WindowsIntegration::setContextMenuEnabled(on);
    });
    mainLay->addWidget(togglesBox);

    auto* foot = new QFrame(root);
    foot->setObjectName(QStringLiteral("FooterBar"));
    auto* footLay = new QHBoxLayout(foot);
    footLay->setContentsMargins(10, 9, 10, 9);
    footLay->setSpacing(6);

    auto* btnSettings = new QPushButton(QStringLiteral("Ajustes"), foot);
    btnSettings->setObjectName(QStringLiteral("GhostBtn"));
    btnSettings->setIcon(SvgIcons::icon(QStringLiteral("settings"), QColor(app_->theme()->palette().text2), 14));
    connect(btnSettings, &QPushButton::clicked, this, [this]() {
        hide();
        app_->openSettingsWindow(0);
    });

    auto* btnQuit = new QPushButton(QStringLiteral("Salir"), foot);
    btnQuit->setObjectName(QStringLiteral("GhostBtn"));
    btnQuit->setIcon(SvgIcons::icon(QStringLiteral("exit"), QColor(app_->theme()->palette().text2), 14));
    connect(btnQuit, &QPushButton::clicked, app_, &app::FluxCopyApp::quitApplication);

    footLay->addWidget(btnSettings, 1);
    footLay->addWidget(btnQuit, 1);
    mainLay->addWidget(foot);

    connect(app_->theme(), &ThemeManager::paletteUpdated, this, &TrayFlyoutWindow::refreshThemeAssets);
}

void TrayFlyoutWindow::updateDevices(const std::vector<device::DeviceEndpoint>& devices) {
    while (QLayoutItem* item = cardsLayout_->takeAt(0)) {
        if (item->widget()) item->widget()->deleteLater();
        delete item;
    }

    const int n = static_cast<int>(devices.size());
    subLabel_->setText(QStringLiteral("%1 dispositivo%2 · v1.0.0").arg(n).arg(n == 1 ? QString() : QStringLiteral("s")));
    countBadge_->setText(QString::number(n));

    if (devices.empty()) {
        auto* empty = new QFrame(this);
        empty->setStyleSheet(QStringLiteral("border: 1px dashed %1; border-radius: 10px; padding: 14px;")
                                 .arg(app_->theme()->palette().border2));
        auto* eLay = new QVBoxLayout(empty);
        eLay->setAlignment(Qt::AlignCenter);
        auto* icon = new QLabel(empty);
        icon->setAlignment(Qt::AlignCenter);
        icon->setPixmap(SvgIcons::pixmap(QStringLiteral("phone"), QColor(app_->theme()->palette().text4), 22));
        auto* msg = new QLabel(QStringLiteral("Conecta un Android por USB (ADB) o abre FluxCopy en Wi-Fi"), empty);
        msg->setWordWrap(true);
        msg->setAlignment(Qt::AlignCenter);
        msg->setObjectName(QStringLiteral("DimText"));
        msg->setStyleSheet(QStringLiteral("font-size: 11px;"));
        eLay->addWidget(icon);
        eLay->addWidget(msg);
        cardsLayout_->addWidget(empty);
    } else {
        for (const auto& ep : devices) {
            cardsLayout_->addWidget(buildDeviceCard(ep));
        }
    }
    adjustSize();
}

QWidget* TrayFlyoutWindow::buildDeviceCard(const device::DeviceEndpoint& ep) {
    const auto& pal = app_->theme()->palette();
    auto* card = new QFrame(this);
    card->setObjectName(QStringLiteral("CardBox"));
    card->setCursor(Qt::PointingHandCursor);

    auto* lay = new QHBoxLayout(card);
    lay->setContentsMargins(10, 9, 10, 9);
    lay->setSpacing(10);

    const bool unauthorized = (ep.linkType == device::LinkType::UsbAdb && !ep.adbAuthorized);
    const bool missingApp = !unauthorized && !ep.hasFluxCopyApp;
    const QColor iconTint = (unauthorized || missingApp) ? QColor(pal.warn) : QColor(pal.cyan);

    auto* iconBox = new QFrame(card);
    iconBox->setFixedSize(36, 36);
    iconBox->setStyleSheet(QStringLiteral("background: rgba(%1,%2,%3,28); border: 1px solid rgba(%1,%2,%3,85); border-radius: 9px;")
                               .arg(iconTint.red()).arg(iconTint.green()).arg(iconTint.blue()));
    auto* iconLay = new QHBoxLayout(iconBox);
    iconLay->setContentsMargins(0, 0, 0, 0);
    auto* iconLbl = new QLabel(iconBox);
    iconLbl->setAlignment(Qt::AlignCenter);
    iconLbl->setPixmap(SvgIcons::pixmap(QStringLiteral("phone"), iconTint, 17));
    iconLay->addWidget(iconLbl);

    auto* infoCol = new QVBoxLayout();
    infoCol->setSpacing(2);

    auto* nameRow = new QHBoxLayout();
    nameRow->setSpacing(6);
    auto* nameLbl = new QLabel(ep.displayName, card);
    nameLbl->setStyleSheet(QStringLiteral("font-size: 12.5px; font-weight: 600;"));
    nameRow->addWidget(nameLbl);
    if (unauthorized) {
        nameRow->addWidget(new BadgeLabel(app_->theme(), BadgeLabel::Kind::Warn, QStringLiteral("Sin autorizar"), false, card));
    } else if (missingApp) {
        nameRow->addWidget(new BadgeLabel(app_->theme(), BadgeLabel::Kind::Warn, QStringLiteral("Sin app"), false, card));
    } else if (ep.linkType == device::LinkType::WifiMdns) {
        nameRow->addWidget(new BadgeLabel(app_->theme(), BadgeLabel::Kind::Wifi, QStringLiteral("Wi-Fi"), false, card));
    } else if (ep.engineOnline) {
        nameRow->addWidget(new BadgeLabel(app_->theme(), BadgeLabel::Kind::Usb, QStringLiteral("Activo"), false, card));
    }
    nameRow->addStretch();

    QString metaText;
    if (unauthorized) {
        metaText = QStringLiteral("Acepta Depuración USB en el teléfono");
    } else if (missingApp) {
        metaText = QStringLiteral("USB detectado · Instalar FluxCopy");
    } else if (ep.linkType == device::LinkType::UsbAdb) {
        metaText = ep.engineOnline
            ? QStringLiteral("USB ADB · %1 · %2").arg(ep.port).arg(formatFreeGb(ep.freeStorageBytes))
            : QStringLiteral("USB ADB · Listo (auto-inicio)");
    } else {
        metaText = QStringLiteral("%1 · %2 · %3").arg(ep.host).arg(ep.port).arg(formatFreeGb(ep.freeStorageBytes));
    }
    auto* metaLbl = new QLabel(metaText, card);
    metaLbl->setObjectName(QStringLiteral("DimText"));
    metaLbl->setStyleSheet(QStringLiteral("font-family: 'Cascadia Code', monospace; font-size: 10.5px;"));

    infoCol->addLayout(nameRow);
    infoCol->addWidget(metaLbl);

    lay->addWidget(iconBox);
    lay->addLayout(infoCol, 1);

    if (unauthorized) {
        auto* btnRetry = new QPushButton(card);
        btnRetry->setObjectName(QStringLiteral("IconBtn"));
        btnRetry->setFixedSize(28, 28);
        btnRetry->setToolTip(QStringLiteral("Reintentar detección ADB"));
        btnRetry->setIcon(SvgIcons::icon(QStringLiteral("refresh"), QColor(pal.warn), 14));
        connect(btnRetry, &QPushButton::clicked, this, [this]() {
            app_->deviceManager()->refreshNow();
        });
        lay->addWidget(btnRetry);
    } else if (missingApp) {
        auto* btnInstall = new QPushButton(card);
        btnInstall->setObjectName(QStringLiteral("IconBtn"));
        btnInstall->setFixedSize(28, 28);
        btnInstall->setToolTip(QStringLiteral("Instalar FluxCopy"));
        btnInstall->setIcon(SvgIcons::icon(QStringLiteral("download"), QColor(pal.warn), 14));
        connect(btnInstall, &QPushButton::clicked, this, [this, id = ep.id]() {
            hide();
            app_->openOnboardingForDevice(id);
        });
        lay->addWidget(btnInstall);
    } else {
        auto* btnOpen = new QPushButton(card);
        btnOpen->setObjectName(QStringLiteral("IconBtn"));
        btnOpen->setFixedSize(28, 28);
        btnOpen->setToolTip(QStringLiteral("Abrir explorador"));
        btnOpen->setIcon(SvgIcons::icon(QStringLiteral("folder"), QColor(pal.text2), 14));
        connect(btnOpen, &QPushButton::clicked, this, [this, id = ep.id]() {
            hide();
            app_->openExplorerForDevice(id);
        });

        auto* btnClip = new QPushButton(card);
        btnClip->setObjectName(QStringLiteral("IconBtn"));
        btnClip->setFixedSize(28, 28);
        btnClip->setToolTip(QStringLiteral("Portapapeles"));
        btnClip->setIcon(SvgIcons::icon(QStringLiteral("clipboard"), QColor(pal.text2), 14));
        connect(btnClip, &QPushButton::clicked, this, [this, id = ep.id]() {
            hide();
            app_->syncClipboardWithDevice(id);
        });

        lay->addWidget(btnOpen);
        lay->addWidget(btnClip);
    }

    return card;
}

void TrayFlyoutWindow::popupNearTray(const QRect& trayGeometry) {
    autostartSwitch_->setChecked(win::WindowsIntegration::isAutostartEnabled());
    contextMenuSwitch_->setChecked(win::WindowsIntegration::isContextMenuEnabled());
    adjustSize();

    const QPoint anchor = trayGeometry.isValid() ? trayGeometry.center() : QCursor::pos();
    QScreen* screen = QGuiApplication::screenAt(anchor);
    if (!screen) screen = QGuiApplication::primaryScreen();
    const QRect avail = screen ? screen->availableGeometry() : QRect(0, 0, 1920, 1040);

    const int x = qBound(avail.left() + 12, avail.right() - width() - 14, avail.right() - width() - 12);
    const int y = avail.bottom() - height() - 12;
    move(x, y);
    show();
    raise();
    activateWindow();
}

void TrayFlyoutWindow::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    app_->theme()->applyToWindow(this);
}

bool TrayFlyoutWindow::event(QEvent* event) {
    if (event->type() == QEvent::WindowDeactivate) {
        hide();
    }
    return QWidget::event(event);
}

void TrayFlyoutWindow::refreshThemeAssets() {
    updateDevices(app_->deviceManager()->devices());
}

} // namespace fluxcopy::ui
