#pragma once

#include "core/device/DeviceModels.h"
#include "ui/widgets/FramelessWindow.h"

#include <QList>

class QCheckBox;
class QLabel;
class QPushButton;

namespace fluxcopy::app {
class FluxCopyApp;
}

namespace fluxcopy::ui {

class OnboardingWizard : public FramelessWindow {
    Q_OBJECT
public:
    OnboardingWizard(app::FluxCopyApp* app, const device::DeviceEndpoint& endpoint, QWidget* parent = nullptr);

private slots:
    void onAutoInstallAdb();
    void onManualInstallFallback();
    void onRecheckDevice();
    void onPairAndOpen();

private:
    void pushPinDigit(const QString& d);
    void popPinDigit();
    void updatePinBoxes();
    void updateStepBadges(int activeStep);

    app::FluxCopyApp* app_{nullptr};
    device::DeviceEndpoint endpoint_;
    QString pinValue_;

    QLabel* step1Lbl_{nullptr};
    QLabel* step2Lbl_{nullptr};
    QLabel* step3Lbl_{nullptr};
    QLabel* statusLbl_{nullptr};
    QList<QLabel*> pinBoxes_;
    QCheckBox* rememberCheck_{nullptr};
    QPushButton* pairBtn_{nullptr};
};

} // namespace fluxcopy::ui
