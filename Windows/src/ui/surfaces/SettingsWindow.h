#pragma once

#include "ui/widgets/FramelessWindow.h"

#include <QList>

class QLabel;
class QLineEdit;
class QPushButton;
class QSlider;
class QStackedWidget;
class QVBoxLayout;

namespace fluxcopy::app {
class FluxCopyApp;
}

namespace fluxcopy::ui {

class SegmentedControl;
class ToggleSwitch;

class SettingsWindow : public FramelessWindow {
    Q_OBJECT
public:
    explicit SettingsWindow(app::FluxCopyApp* app, QWidget* parent = nullptr);

    void selectSection(int index);

private slots:
    void saveAndApply();
    void resetAllDefaults();

private:
    QWidget* buildPerformancePage();
    QWidget* buildRulesPage();
    QWidget* buildWindowsSystemPage();
    QWidget* buildSyncProfilesPage();
    QWidget* buildAdvancedPage();
    QWidget* makeSettingRow(const QString& title, const QString& desc, QWidget* control);
    void reloadSyncList();

    app::FluxCopyApp* app_{nullptr};
    QList<QPushButton*> navButtons_;
    QStackedWidget* stack_{nullptr};

    SegmentedControl* workersSeg_{nullptr};
    SegmentedControl* burstSeg_{nullptr};
    QSlider* ioBufferSlider_{nullptr};
    QLabel* ioBufferValLbl_{nullptr};
    ToggleSwitch* xxHashSwitch_{nullptr};
    ToggleSwitch* mtimeSwitch_{nullptr};
    ToggleSwitch* speedLimitSwitch_{nullptr};
    QLineEdit* speedLimitEdit_{nullptr};

    ToggleSwitch* junkSwitch_{nullptr};
    ToggleSwitch* hiddenSwitch_{nullptr};
    ToggleSwitch* autoOrgSwitch_{nullptr};
    QLineEdit* exclusionsEdit_{nullptr};

    SegmentedControl* themeSeg_{nullptr};
    ToggleSwitch* micaSwitch_{nullptr};
    ToggleSwitch* autostartSwitch_{nullptr};
    ToggleSwitch* contextMenuSwitch_{nullptr};
    QLineEdit* adbPathEdit_{nullptr};
    QLineEdit* apkPathEdit_{nullptr};

    QVBoxLayout* syncListLay_{nullptr};

    QLineEdit* portEdit_{nullptr};
    ToggleSwitch* mdnsSwitch_{nullptr};
    ToggleSwitch* autoLaunchSwitch_{nullptr};
    ToggleSwitch* autoStopSwitch_{nullptr};
};

} // namespace fluxcopy::ui
