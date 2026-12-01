#pragma once

#include <QMetaType>
#include <QString>
#include <cstdint>
#include <string>
#include <vector>

namespace fluxcopy::device {

enum class LinkType : uint8_t {
    UsbAdb = 0,
    WifiMdns = 1,
    UsbTethering = 2
};

enum class LifecycleState : uint8_t {
    Unknown = 0,
    AutoLaunchedByPc = 1,
    StartedManually = 2,
    NotRunning = 3
};

struct StorageVolume {
    std::string id;
    std::string label;
    std::string path;
    int64_t totalBytes{0};
    int64_t freeBytes{0};
    bool isRemovable{false};
};

struct RemoteFileEntry {
    std::string name;
    std::string relativePath;
    int64_t sizeBytes{0};
    int64_t mtimeMs{0};
    bool isDirectory{false};
    bool isHidden{false};
    bool isReadOnly{false};
};

struct DeviceEndpoint {
    QString id;
    QString adbSerial;
    QString displayName;
    QString modelCode;
    LinkType linkType{LinkType::UsbAdb};
    QString host{QStringLiteral("127.0.0.1")};
    uint16_t port{39876};
    uint16_t remotePort{39876};
    bool hasFluxCopyApp{true};
    bool appInstalled{true};
    bool engineOnline{false};
    bool startedByPc{false};
    LifecycleState lifecycle{LifecycleState::Unknown};
    bool adbAuthorized{true};
    int batteryPercent{-1};
    double batteryTempC{0.0};
    int64_t freeStorageBytes{-1};
    int64_t totalStorageBytes{-1};
    QString savedPin;
};

} // namespace fluxcopy::device

Q_DECLARE_METATYPE(fluxcopy::device::DeviceEndpoint)
