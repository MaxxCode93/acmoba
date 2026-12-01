#pragma once

#include "core/transfer/TransferModels.h"

#include <QFrame>
#include <vector>

class QLabel;
class QPushButton;
class QVBoxLayout;
class QWidget;

namespace fluxcopy::ui {

class GradientProgressBar;
class SparklineWidget;
class ThemeManager;

class TurboQueuePanel : public QFrame {
    Q_OBJECT
public:
    explicit TurboQueuePanel(ThemeManager* theme, QWidget* parent = nullptr);

    void updateSnapshot(const transfer::QueueSnapshot& snap, const std::vector<double>& sparkSamples);
    void setCollapsed(bool collapsed);

signals:
    void pauseResumeRequested();
    void cancelRequested();

private slots:
    void refreshTabStyles();

private:
    void rebuildRows();

    ThemeManager* theme_{nullptr};
    bool collapsed_{false};
    int activeTab_{0};
    int lastRenderedTab_{-1};
    size_t lastHistoryCount_{0};
    size_t lastFailedCount_{0};
    int64_t lastTopHistoryId_{-1};
    int64_t lastTopFailedId_{-1};

    QLabel* speedLbl_{nullptr};
    QLabel* filesLbl_{nullptr};
    QLabel* etaLbl_{nullptr};
    GradientProgressBar* totalProgress_{nullptr};
    QPushButton* pauseBtn_{nullptr};
    QPushButton* cancelBtn_{nullptr};
    QPushButton* collapseBtn_{nullptr};

    QPushButton* tabActive_{nullptr};
    QPushButton* tabHistory_{nullptr};
    QPushButton* tabFailed_{nullptr};

    QWidget* bodyContainer_{nullptr};
    SparklineWidget* sparkline_{nullptr};
    QVBoxLayout* rowsLayout_{nullptr};

    transfer::QueueSnapshot lastSnapshot_;
};

} // namespace fluxcopy::ui
