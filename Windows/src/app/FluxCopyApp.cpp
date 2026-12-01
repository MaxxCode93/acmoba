#include "app/FluxCopyApp.h"

#include "core/win/ClipboardBridge.h"
#include "core/win/WindowsIntegration.h"
#include "ui/surfaces/CompactTransferWindow.h"
#include "ui/surfaces/ExplorerWindow.h"
#include "ui/surfaces/OnboardingWizard.h"
#include "ui/surfaces/SettingsWindow.h"
#include "ui/surfaces/TrayFlyoutWindow.h"

#include <QApplication>
#include <QIcon>
#include <QMenu>
#include <QMessageBox>
#include <QTimer>

namespace fluxcopy::app {

FluxCopyApp::FluxCopyApp(QObject* parent)
    : QObject(parent),
      config_(this),
      ipc_(this),
      theme_(&config_, this),
      deviceManager_(&config_, this),
      trayIcon_(this) {
    connect(&ipc_, &SingleInstanceIpc::showTrayFlyoutRequested, this, &FluxCopyApp::showTrayFlyout);
    connect(&ipc_, &SingleInstanceIpc::sendFilesRequested, this, &FluxCopyApp::handleContextMenuSend);
    connect(&deviceManager_, &device::DeviceManager::devicesChanged, this, &FluxCopyApp::onDevicesChanged);
}

FluxCopyApp::~FluxCopyApp() {
    for (auto it = explorerWindows_.begin(); it != explorerWindows_.end(); ++it) {
        if (it.value()) it.value()->close();
    }
    deviceManager_.stop();
    queueDb_.close();
}

bool FluxCopyApp::initialize(const QStringList& args) {
    if (ipc_.trySendArgsToPrimary(args)) {
        return false;
    }

    ipc_.startServer();
    queueDb_.open(config_.databasePath());
    theme_.apply();
    setupTrayIcon();
    deviceManager_.start();

    QStringList initialSend;
    bool sendMode = false;
    bool trayOnly = false;
    for (int i = 1; i < args.size(); ++i) {
        if (args[i] == QStringLiteral("--tray")) {
            trayOnly = true;
        } else if (args[i] == QStringLiteral("--send") && i + 1 < args.size()) {
            sendMode = true;
            initialSend.append(args[++i]);
        } else if (sendMode && !args[i].startsWith(QStringLiteral("--"))) {
            initialSend.append(args[i]);
        }
    }

    if (!initialSend.isEmpty()) {
        QTimer::singleShot(350, this, [this, initialSend]() {
            handleContextMenuSend(initialSend);
        });
    } else if (!trayOnly) {
        QTimer::singleShot(120, this, &FluxCopyApp::showTrayFlyout);
    }
    return true;
}

void FluxCopyApp::setupTrayIcon() {
    trayIcon_.setIcon(QIcon(QStringLiteral(":/icons/fluxcopy_app.svg")));
    trayIcon_.setToolTip(QStringLiteral("FluxCopy · Transferencia ultrarrápida Móvil ↔ PC"));

    auto* menu = new QMenu();
    menu->addAction(QStringLiteral("Mostrar dispositivos"), this, &FluxCopyApp::showTrayFlyout);
    menu->addAction(QStringLiteral("Ajustes"), this, [this]() { openSettingsWindow(0); });
    menu->addSeparator();
    menu->addAction(QStringLiteral("Salir"), this, &FluxCopyApp::quitApplication);
    trayIcon_.setContextMenu(menu);

    connect(&trayIcon_, &QSystemTrayIcon::activated, this, &FluxCopyApp::onTrayActivated);
    trayIcon_.show();
}

void FluxCopyApp::onTrayActivated(QSystemTrayIcon::ActivationReason reason) {
    if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) {
        showTrayFlyout();
    }
}

void FluxCopyApp::showTrayFlyout() {
    if (!flyout_) {
        flyout_ = std::make_unique<ui::TrayFlyoutWindow>(this);
    }
    flyout_->updateDevices(deviceManager_.devices());
    flyout_->popupNearTray(trayIcon_.geometry());
}

void FluxCopyApp::openExplorerForDevice(const QString& deviceId) {
    device::DeviceEndpoint ep;
    if (!deviceManager_.findDevice(deviceId, ep)) return;

    if (!ep.hasFluxCopyApp) {
        openOnboardingForDevice(deviceId);
        return;
    }

    if (auto existing = explorerWindows_.value(deviceId)) {
        existing->showNormal();
        existing->raise();
        existing->activateWindow();
        return;
    }

    QString err;
    if (!deviceManager_.ensureEngineReady(deviceId, true, err)) {
        if (err.contains(QStringLiteral("PIN"), Qt::CaseInsensitive) ||
            err.contains(QStringLiteral("Auth"), Qt::CaseInsensitive) ||
            ep.linkType == device::LinkType::WifiMdns) {
            openOnboardingForDevice(deviceId);
            return;
        }
        QMessageBox::warning(nullptr, QStringLiteral("FluxCopy"), err);
        return;
    }

    deviceManager_.findDevice(deviceId, ep);
    auto* win = new ui::ExplorerWindow(this, ep);
    explorerWindows_.insert(deviceId, win);
    connect(win, &ui::ExplorerWindow::windowClosed, this, &FluxCopyApp::onExplorerClosed);
    win->show();
    win->raise();
    win->activateWindow();
}

void FluxCopyApp::openOnboardingForDevice(const QString& deviceId) {
    device::DeviceEndpoint ep;
    if (!deviceManager_.findDevice(deviceId, ep)) return;

    if (auto existing = wizardWindows_.value(deviceId)) {
        existing->showNormal();
        existing->raise();
        existing->activateWindow();
        return;
    }

    auto* wiz = new ui::OnboardingWizard(this, ep);
    wizardWindows_.insert(deviceId, wiz);
    wiz->show();
    wiz->raise();
    wiz->activateWindow();
}

void FluxCopyApp::openSettingsWindow(int initialSection) {
    if (!settingsWin_) {
        settingsWin_ = new ui::SettingsWindow(this);
    }
    settingsWin_->selectSection(initialSection);
    settingsWin_->showNormal();
    settingsWin_->raise();
    settingsWin_->activateWindow();
}

void FluxCopyApp::handleContextMenuSend(const QStringList& localPaths) {
    if (localPaths.isEmpty()) return;
    const auto devs = deviceManager_.devices();
    if (devs.empty()) {
        trayIcon_.showMessage(QStringLiteral("FluxCopy"),
                              QStringLiteral("No hay dispositivos Android conectados para enviar archivos."));
        showTrayFlyout();
        return;
    }

    device::DeviceEndpoint chosen = devs.front();
    for (const auto& d : devs) {
        if (d.hasFluxCopyApp && d.linkType == device::LinkType::UsbAdb) {
            chosen = d;
            break;
        }
    }
    if (!chosen.hasFluxCopyApp) {
        openOnboardingForDevice(chosen.id);
        return;
    }

    QString err;
    if (!deviceManager_.ensureEngineReady(chosen.id, true, err)) {
        QMessageBox::warning(nullptr, QStringLiteral("FluxCopy"), err);
        return;
    }
    deviceManager_.findDevice(chosen.id, chosen);

    auto* card = new ui::CompactTransferWindow(this, chosen, localPaths);
    compactWindows_.append(card);
    connect(card, &ui::CompactTransferWindow::finishedForDevice, this, [this](const QString& devId) {
        if (!isDeviceStillInUse(devId)) {
            deviceManager_.shutdownIfAutoLaunched(devId);
        }
    });
    card->show();
    card->raise();
    card->activateWindow();
}

void FluxCopyApp::syncClipboardWithDevice(const QString& deviceId) {
    device::DeviceEndpoint ep;
    if (!deviceManager_.findDevice(deviceId, ep)) return;
    QString err;
    if (!deviceManager_.ensureEngineReady(deviceId, true, err)) {
        trayIcon_.showMessage(QStringLiteral("FluxCopy · Portapapeles"), err, QSystemTrayIcon::Warning);
        return;
    }
    deviceManager_.findDevice(deviceId, ep);
    const QString pin = !ep.savedPin.isEmpty() ? ep.savedPin : config_.rememberedPin(deviceId);
    QString phoneText;
    if (win::ClipboardBridge::pullFromDevice(ep, pin, phoneText, err)) {
        trayIcon_.showMessage(QStringLiteral("Portapapeles copiado desde %1").arg(ep.displayName),
                              phoneText.left(140));
    } else {
        trayIcon_.showMessage(QStringLiteral("FluxCopy · Portapapeles"), err, QSystemTrayIcon::Warning);
    }
}

void FluxCopyApp::onDevicesChanged(std::vector<device::DeviceEndpoint> devices) {
    if (flyout_ && flyout_->isVisible()) {
        flyout_->updateDevices(devices);
    }
    for (const auto& ep : devices) {
        if (auto win = explorerWindows_.value(ep.id)) {
            win->updateDeviceTelemetry(ep, devices);
        }
    }
}

void FluxCopyApp::onExplorerClosed(const QString& deviceId) {
    explorerWindows_.remove(deviceId);
    if (!isDeviceStillInUse(deviceId)) {
        deviceManager_.shutdownIfAutoLaunched(deviceId);
    }
}

bool FluxCopyApp::isDeviceStillInUse(const QString& deviceId) const {
    if (auto win = explorerWindows_.value(deviceId)) {
        if (win && win->isVisible()) return true;
    }
    for (const auto& card : compactWindows_) {
        if (card && card->isVisible() && card->deviceId() == deviceId) return true;
    }
    return false;
}

void FluxCopyApp::quitApplication() {
    for (auto it = explorerWindows_.begin(); it != explorerWindows_.end(); ++it) {
        if (it.value()) it.value()->close();
    }
    QApplication::quit();
}

} // namespace fluxcopy::app
