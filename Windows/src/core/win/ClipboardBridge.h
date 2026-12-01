#pragma once

#include "core/device/DeviceModels.h"

#include <QString>

namespace fluxcopy::win {

class ClipboardBridge {
public:
    static bool pullFromDevice(const device::DeviceEndpoint& ep, const QString& pin, QString& outText, QString& outError);
    static bool pushToDevice(const device::DeviceEndpoint& ep, const QString& pin, const QString& text, QString& outError);
    static QString localClipboardText();
    static void setLocalClipboardText(const QString& text);
};

} // namespace fluxcopy::win
