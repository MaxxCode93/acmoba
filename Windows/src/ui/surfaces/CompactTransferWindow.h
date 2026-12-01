#pragma once

#include "core/device/DeviceModels.h"
#include "core/transfer/TransferEngine.h"

#include <QStringList>
#include <QWidget>
#include <condition_variable>
#include <mutex>

class QCheckBox;
class QFrame;
class QLabel;
class QPushButton;

namespace fluxcopy::app {
class FluxCopyApp;
}

namespace fluxcopy::ui {

class GradientProgressBar;
class SparklineWidget;

class CompactTransferWindow : public QWidget {
    Q_OBJECT
public:
    CompactTransferWindow(
        app::FluxCopyApp* app,
        const device::DeviceEndpoint& endpoint,
        const QStringList& localPaths,
        QWidget* parent = nullptr);
    ~CompactTransferWindow() override;

    QString deviceId() const { return endpoint_.id; }

signals:
    void finishedForDevice(const QString& deviceId);

protected:
    void showEvent(QShowEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private slots:
    void onSnapshot(const fluxcopy::transfer::QueueSnapshot& snap);
    void onConflictPrompt(const fluxcopy::transfer::ConflictPrompt& prompt);
    void onTransferFinished(bool ok);

private:
    void submitConflictChoice(transfer::ConflictAction action);
    void startSend(const QStringList& localPaths);

    app::FluxCopyApp* app_{nullptr};
    device::DeviceEndpoint endpoint_;
    transfer::TransferEngine engine_;

    QLabel* speedNumLbl_{nullptr};
    QLabel* pctLbl_{nullptr};
    QLabel* filesEtaLbl_{nullptr};
    QLabel* bytesLbl_{nullptr};
    GradientProgressBar* progressBar_{nullptr};
    SparklineWidget* sparkline_{nullptr};

    QFrame* conflictBox_{nullptr};
    QLabel* conflictDescLbl_{nullptr};
    QCheckBox* applyAllCheck_{nullptr};
    QLabel* lifecycleLbl_{nullptr};

    std::mutex conflictWaitMutex_;
    std::condition_variable conflictWaitCv_;
    bool conflictResolved_{false};
    transfer::ConflictResolution pendingChoice_;
};

} // namespace fluxcopy::ui
