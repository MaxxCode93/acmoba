#include "core/win/ClipboardBridge.h"

#include "core/protocol/Flx1Client.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QHostInfo>

namespace fluxcopy::win {

bool ClipboardBridge::pullFromDevice(
    const device::DeviceEndpoint& ep,
    const QString& pin,
    QString& outText,
    QString& outError) {
    protocol::Flx1Client client;
    if (!client.connectAndHandshake(ep.host, ep.port, protocol::Role::Control,
                                    QHostInfo::localHostName(), pin, 4000)) {
        outError = client.lastError();
        return false;
    }
    if (!client.clipboardGet(outText)) {
        outError = client.lastError().isEmpty()
            ? QStringLiteral("No se pudo leer el portapapeles del teléfono")
            : client.lastError();
        return false;
    }
    setLocalClipboardText(outText);
    return true;
}

bool ClipboardBridge::pushToDevice(
    const device::DeviceEndpoint& ep,
    const QString& pin,
    const QString& text,
    QString& outError) {
    protocol::Flx1Client client;
    if (!client.connectAndHandshake(ep.host, ep.port, protocol::Role::Control,
                                    QHostInfo::localHostName(), pin, 4000)) {
        outError = client.lastError();
        return false;
    }
    if (!client.clipboardSet(text)) {
        outError = client.lastError().isEmpty()
            ? QStringLiteral("No se pudo enviar al portapapeles del teléfono")
            : client.lastError();
        return false;
    }
    return true;
}

QString ClipboardBridge::localClipboardText() {
    if (auto* cb = QGuiApplication::clipboard()) {
        return cb->text();
    }
    return {};
}

void ClipboardBridge::setLocalClipboardText(const QString& text) {
    if (auto* cb = QGuiApplication::clipboard()) {
        cb->setText(text);
    }
}

} // namespace fluxcopy::win
