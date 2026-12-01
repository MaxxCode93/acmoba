#pragma once

#include "core/device/DeviceModels.h"
#include "core/transfer/TransferEngine.h"
#include "ui/widgets/FramelessWindow.h"

#include <QStringList>
#include <atomic>
#include <vector>

class QFrame;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QListView;
class QPushButton;
class QStackedWidget;
class QTreeView;
class QVBoxLayout;

namespace fluxcopy::app {
class FluxCopyApp;
}

namespace fluxcopy::ui {

class BadgeLabel;
class ExplorerFileModel;
class ExplorerFilterProxy;
class TurboQueuePanel;

class ExplorerWindow : public FramelessWindow {
    Q_OBJECT
public:
    ExplorerWindow(app::FluxCopyApp* app, const device::DeviceEndpoint& endpoint, QWidget* parent = nullptr);
    ~ExplorerWindow() override;

    QString deviceId() const { return endpoint_.id; }
    void updateDeviceTelemetry(const device::DeviceEndpoint& ep, const std::vector<device::DeviceEndpoint>& allDevices);

signals:
    void windowClosed(const QString& deviceId);

protected:
    void closeEvent(QCloseEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragLeaveEvent(QDragLeaveEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private slots:
    void navigateToPath(const QString& remotePath, bool pushHistory = true);
    void navigateBack();
    void navigateForward();
    void navigateUp();
    void refreshCurrentDirectory();
    void createNewFolder();
    void uploadFilesDialog();
    void downloadSelectedFiles();
    void showFileContextMenu(const QPoint& pos);
    void openClipboardDialog();
    void runSyncProfileMenu();
    void refreshIconsForTheme();

private:
    void buildDeviceHeader(QVBoxLayout* root);
    void buildNavBar(QVBoxLayout* root);
    void buildBody(QVBoxLayout* root);
    void rebuildBreadcrumbs();
    void rebuildVolumes(const std::vector<device::StorageVolume>& volumes);
    void rebuildOtherDevices(const std::vector<device::DeviceEndpoint>& allDevices);
    void enqueueUploadPaths(const QStringList& localPaths);
    void enqueueDownloadEntries(const std::vector<device::RemoteFileEntry>& entries, const QString& destFolder);
    QStringList stageFilesForOutboundDrag(const std::vector<device::RemoteFileEntry>& entries);

    app::FluxCopyApp* app_{nullptr};
    device::DeviceEndpoint endpoint_;
    transfer::TransferEngine engine_;

    QString currentPath_;
    QStringList backStack_;
    QStringList forwardStack_;
    std::vector<device::StorageVolume> volumes_;
    std::vector<device::DeviceEndpoint> allDevices_;

    QLabel* devNameLbl_{nullptr};
    BadgeLabel* linkBadge_{nullptr};
    BadgeLabel* lifecycleBadge_{nullptr};
    QLabel* batteryLbl_{nullptr};
    QLabel* tempLbl_{nullptr};
    QLabel* freeLbl_{nullptr};

    QPushButton* backBtn_{nullptr};
    QPushButton* fwdBtn_{nullptr};
    QPushButton* upBtn_{nullptr};
    QHBoxLayout* breadcrumbLay_{nullptr};
    QLineEdit* searchEdit_{nullptr};
    QPushButton* listViewBtn_{nullptr};
    QPushButton* gridViewBtn_{nullptr};

    QVBoxLayout* volumesLay_{nullptr};
    QVBoxLayout* otherDevsLay_{nullptr};
    QList<QPushButton*> quickBtns_;

    QStackedWidget* viewStack_{nullptr};
    QTreeView* treeView_{nullptr};
    QListView* gridView_{nullptr};
    ExplorerFileModel* fileModel_{nullptr};
    ExplorerFilterProxy* proxyModel_{nullptr};
    QFrame* dropOverlay_{nullptr};

    TurboQueuePanel* turboPanel_{nullptr};
    std::atomic<uint64_t> scanEpoch_{0};
    std::atomic<bool> closed_{false};
};

} // namespace fluxcopy::ui
