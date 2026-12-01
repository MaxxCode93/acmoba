#pragma once

#include "core/transfer/TransferModels.h"

#include <QMetaType>
#include <QString>
#include <vector>

namespace fluxcopy::device {
class DeviceManager;
}

namespace fluxcopy::sync {

enum class SyncDirection : int {
    PhoneToPc = 0,
    PcToPhone = 1
};

struct SyncProfile {
    QString id;
    QString name;
    QString remotePath;
    QString localPath;
    SyncDirection direction{SyncDirection::PhoneToPc};
    bool organizeByYearMonth{false};
    bool excludeJunk{true};
    bool excludeHidden{true};
    bool skipIdentical{true};
};

class SyncManager {
public:
    static std::vector<transfer::TransferEntry> planProfileSync(
        const SyncProfile& profile,
        const QString& host,
        uint16_t port,
        const QString& pin,
        const QString& deviceId,
        QString& outError);
};

} // namespace fluxcopy::sync

Q_DECLARE_METATYPE(fluxcopy::sync::SyncProfile)
