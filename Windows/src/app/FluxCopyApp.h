#pragma once

#include "app/AppConfig.h"
#include "app/SingleInstanceIpc.h"
#include "core/device/DeviceManager.h"
#include "core/transfer/TransferQueueDb.h"
#include "ui/theme/ThemeManager.h"

#include <QMap>
#include <QObject>
#include <QPointer>
#include <QSystemTrayIcon>
#include <memory>

namespace fluxcopy::ui {
class TrayFlyoutWindow;
class ExplorerWindow;
class CompactTransferWindow;
class OnboardingWizard;
class SettingsWindow;
}

namespace fluxcopy::app {

class FluxCopyApp : public QObject {
    Q_OBJECT
public:
    explicit FluxCopyApp(QObject* parent = nullptr);
    ~FluxCopyApp() override;

    bool initialize(const QStringList& args);

    AppConfig* config() { return &config_; }
    ui::ThemeManager* theme() { return &theme_; }
    device::DeviceManager* deviceManager() { return &deviceManager_; }
    transfer::TransferQueueDb* queueDb() { return &queueDb_; }

public slots:
    void showTrayFlyout();
    void openExplorerForDevice(const QString& deviceId);
    void openOnboardingForDevice(const QString& deviceId);
    void openSettingsWindow(int initialSection = 0);
    void handleContextMenuSend(const QStringList& localPaths);
    void syncClipboardWithDevice(const QString& deviceId);
    void quitApplication();

private slots:
    void onTrayActivated(QSystemTrayIcon::ActivationReason reason);
    void onDevicesChanged(std::vector<fluxcopy::device::DeviceEndpoint> devices);
    void onExplorerClosed(const QString& deviceId);

private:
    void setupTrayIcon();
    bool isDeviceStillInUse(const QString& deviceId) const;

    AppConfig config_;
    SingleInstanceIpc ipc_;
    ui::ThemeManager theme_;
    transfer::TransferQueueDb queueDb_;
    device::DeviceManager deviceManager_;

    QSystemTrayIcon trayIcon_;
    std::unique_ptr<ui::TrayFlyoutWindow> flyout_;
    QPointer<ui::SettingsWindow> settingsWin_;
    QMap<QString, QPointer<ui::ExplorerWindow>> explorerWindows_;
    QMap<QString, QPointer<ui::OnboardingWizard>> wizardWindows_;
    QList<QPointer<ui::CompactTransferWindow>> compactWindows_;
};

} // namespace fluxcopy::app
