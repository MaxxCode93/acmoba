#pragma once

#include "core/device/DeviceModels.h"

#include <QRect>
#include <QWidget>
#include <vector>

class QLabel;
class QVBoxLayout;

namespace fluxcopy::app {
class FluxCopyApp;
}

namespace fluxcopy::ui {

class ToggleSwitch;

class TrayFlyoutWindow : public QWidget {
    Q_OBJECT
public:
    explicit TrayFlyoutWindow(app::FluxCopyApp* app, QWidget* parent = nullptr);

    void updateDevices(const std::vector<device::DeviceEndpoint>& devices);
    void popupNearTray(const QRect& trayGeometry);

protected:
    void showEvent(QShowEvent* event) override;
    bool event(QEvent* event) override;

private slots:
    void refreshThemeAssets();

private:
    QWidget* buildDeviceCard(const device::DeviceEndpoint& ep);

    app::FluxCopyApp* app_{nullptr};
    QLabel* subLabel_{nullptr};
    QLabel* countBadge_{nullptr};
    QVBoxLayout* cardsLayout_{nullptr};
    ToggleSwitch* autostartSwitch_{nullptr};
    ToggleSwitch* contextMenuSwitch_{nullptr};
};

} // namespace fluxcopy::ui
