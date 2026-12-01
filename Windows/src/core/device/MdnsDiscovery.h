#pragma once

#include <QHostAddress>
#include <QMap>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QUdpSocket>
#include <cstdint>
#include <vector>

namespace fluxcopy::device {

struct MdnsServiceEntry {
    QString instanceName;
    QString hostName;
    QString ipAddress;
    uint16_t port{39876};
    qint64 lastSeenMs{0};
};

class MdnsDiscovery : public QObject {
    Q_OBJECT
public:
    explicit MdnsDiscovery(QObject* parent = nullptr);
    ~MdnsDiscovery() override;

    void start();
    void stop();
    void sendQuery();
    std::vector<MdnsServiceEntry> currentServices() const;

signals:
    void servicesUpdated(std::vector<fluxcopy::device::MdnsServiceEntry> services);

private slots:
    void onReadyRead();
    void pruneExpired();

private:
    void parseDnsPacket(const QByteArray& packet, const QHostAddress& sender);
    static QString readDnsName(const QByteArray& pkt, int& offset, int depth = 0);

    QUdpSocket socket_;
    QTimer queryTimer_;
    QTimer pruneTimer_;
    QMap<QString, MdnsServiceEntry> services_;
    bool active_{false};
};

} // namespace fluxcopy::device
