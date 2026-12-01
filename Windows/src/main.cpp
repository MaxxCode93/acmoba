#include "app/FluxCopyApp.h"
#include "core/device/DeviceModels.h"
#include "core/sync/SyncManager.h"
#include "core/transfer/TransferModels.h"

#include <QApplication>
#include <QIcon>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("FluxCopy"));
    app.setOrganizationName(QStringLiteral("Maxwell"));
    app.setApplicationVersion(QStringLiteral("1.0.0"));
    app.setWindowIcon(QIcon(QStringLiteral(":/icons/fluxcopy_app.svg")));
    app.setQuitOnLastWindowClosed(false);

    qRegisterMetaType<fluxcopy::device::DeviceEndpoint>();
    qRegisterMetaType<std::vector<fluxcopy::device::DeviceEndpoint>>();
    qRegisterMetaType<std::vector<fluxcopy::device::AdbDeviceRecord>>();
    qRegisterMetaType<std::vector<fluxcopy::device::MdnsServiceEntry>>();
    qRegisterMetaType<fluxcopy::transfer::QueueSnapshot>();
    qRegisterMetaType<fluxcopy::transfer::ConflictPrompt>();
    qRegisterMetaType<fluxcopy::sync::SyncProfile>();

    fluxcopy::app::FluxCopyApp controller;
    if (!controller.initialize(app.arguments())) {
        return 0;
    }
    return app.exec();
}
