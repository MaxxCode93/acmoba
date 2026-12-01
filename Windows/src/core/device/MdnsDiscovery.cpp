#include "core/device/MdnsDiscovery.h"

#include <QDateTime>
#include <QNetworkInterface>
#include <QtEndian>

namespace fluxcopy::device {

namespace {

constexpr char kMdnsGroup[] = "224.0.0.251";
constexpr uint16_t kMdnsPort = 5353;
constexpr char kServiceSuffix[] = "_fluxcopy._tcp.local";

QByteArray encodeDnsName(const QString& name) {
    QByteArray out;
    const QStringList parts = name.split(QLatin1Char('.'), Qt::SkipEmptyParts);
    for (const QString& p : parts) {
        const QByteArray utf = p.toUtf8();
        out.append(static_cast<char>(utf.size()));
        out.append(utf);
    }
    out.append('\0');
    return out;
}

} // namespace

MdnsDiscovery::MdnsDiscovery(QObject* parent) : QObject(parent) {
    connect(&socket_, &QUdpSocket::readyRead, this, &MdnsDiscovery::onReadyRead);
    connect(&queryTimer_, &QTimer::timeout, this, &MdnsDiscovery::sendQuery);
    connect(&pruneTimer_, &QTimer::timeout, this, &MdnsDiscovery::pruneExpired);
}

MdnsDiscovery::~MdnsDiscovery() {
    stop();
}

void MdnsDiscovery::start() {
    if (active_) return;
    if (socket_.bind(QHostAddress::AnyIPv4, kMdnsPort, QAbstractSocket::ShareAddress | QAbstractSocket::ReuseAddressHint)) {
        const QHostAddress group(QString::fromLatin1(kMdnsGroup));
        bool joinedAny = false;
        for (const auto& iface : QNetworkInterface::allInterfaces()) {
            if (!(iface.flags() & QNetworkInterface::IsUp) ||
                !(iface.flags() & QNetworkInterface::IsRunning) ||
                (iface.flags() & QNetworkInterface::IsLoopBack) ||
                !(iface.flags() & QNetworkInterface::CanMulticast)) {
                continue;
            }
            if (socket_.joinMulticastGroup(group, iface)) {
                joinedAny = true;
            }
        }
        if (!joinedAny) {
            socket_.joinMulticastGroup(group);
        }
    }
    active_ = true;
    sendQuery();
    queryTimer_.start(6000);
    pruneTimer_.start(8000);
}

void MdnsDiscovery::stop() {
    if (!active_) return;
    active_ = false;
    queryTimer_.stop();
    pruneTimer_.stop();
    socket_.leaveMulticastGroup(QHostAddress(QString::fromLatin1(kMdnsGroup)));
    socket_.close();
}

void MdnsDiscovery::sendQuery() {
    if (!active_) return;
    QByteArray pkt(12, '\0');
    pkt.append(encodeDnsName(QString::fromLatin1(kServiceSuffix)));
    const char tail[4] = {0x00, 0x0C, 0x00, 0x01};
    pkt.append(tail, 4);
    socket_.writeDatagram(pkt, QHostAddress(QString::fromLatin1(kMdnsGroup)), kMdnsPort);
}

std::vector<MdnsServiceEntry> MdnsDiscovery::currentServices() const {
    std::vector<MdnsServiceEntry> out;
    out.reserve(static_cast<size_t>(services_.size()));
    for (const auto& s : services_) {
        if (!s.ipAddress.isEmpty()) out.push_back(s);
    }
    return out;
}

void MdnsDiscovery::onReadyRead() {
    while (socket_.hasPendingDatagrams()) {
        QByteArray datagram;
        datagram.resize(static_cast<int>(socket_.pendingDatagramSize()));
        QHostAddress sender;
        socket_.readDatagram(datagram.data(), datagram.size(), &sender);
        parseDnsPacket(datagram, sender);
    }
}

void MdnsDiscovery::pruneExpired() {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    bool changed = false;
    for (auto it = services_.begin(); it != services_.end();) {
        if (now - it->lastSeenMs > 25000) {
            it = services_.erase(it);
            changed = true;
        } else {
            ++it;
        }
    }
    if (changed) {
        emit servicesUpdated(currentServices());
    }
}

QString MdnsDiscovery::readDnsName(const QByteArray& pkt, int& offset, int depth) {
    if (depth > 8 || offset < 0 || offset >= pkt.size()) return {};
    QStringList labels;
    int pos = offset;
    bool jumped = false;

    while (pos < pkt.size()) {
        const auto len = static_cast<uint8_t>(pkt[pos]);
        if (len == 0) {
            if (!jumped) offset = pos + 1;
            break;
        }
        if ((len & 0xC0) == 0xC0) {
            if (pos + 1 >= pkt.size()) break;
            const int ptr = ((len & 0x3F) << 8) | static_cast<uint8_t>(pkt[pos + 1]);
            if (!jumped) offset = pos + 2;
            jumped = true;
            pos = ptr;
            if (pos >= pkt.size()) break;
            continue;
        }
        ++pos;
        if (pos + len > pkt.size()) break;
        labels.append(QString::fromUtf8(pkt.constData() + pos, len));
        pos += len;
        if (!jumped) offset = pos;
    }
    return labels.join(QLatin1Char('.'));
}

void MdnsDiscovery::parseDnsPacket(const QByteArray& pkt, const QHostAddress& sender) {
    if (pkt.size() < 12) return;
    const auto* raw = reinterpret_cast<const uint8_t*>(pkt.constData());
    const uint16_t flags = qFromBigEndian<uint16_t>(raw + 2);
    if ((flags & 0x8000U) == 0) return;

    const uint16_t qdCount = qFromBigEndian<uint16_t>(raw + 4);
    const uint16_t anCount = qFromBigEndian<uint16_t>(raw + 6);
    const uint16_t nsCount = qFromBigEndian<uint16_t>(raw + 8);
    const uint16_t arCount = qFromBigEndian<uint16_t>(raw + 10);

    int offset = 12;
    for (uint16_t i = 0; i < qdCount && offset < pkt.size(); ++i) {
        readDnsName(pkt, offset);
        offset += 4;
    }

    QMap<QString, QString> hostToIp;
    QString touchedKey;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const int totalRr = anCount + nsCount + arCount;

    for (int i = 0; i < totalRr && offset + 10 <= pkt.size(); ++i) {
        const QString rrName = readDnsName(pkt, offset);
        if (offset + 10 > pkt.size()) break;
        const uint16_t rrType = qFromBigEndian<uint16_t>(raw + offset);
        const uint16_t rdLen = qFromBigEndian<uint16_t>(raw + offset + 8);
        offset += 10;
        if (offset + rdLen > pkt.size()) break;

        if (rrType == 12 && rrName.contains(QString::fromLatin1(kServiceSuffix), Qt::CaseInsensitive)) {
            int p = offset;
            const QString instance = readDnsName(pkt, p);
            if (!instance.isEmpty()) {
                auto& entry = services_[instance];
                entry.instanceName = instance.section(QLatin1Char('.'), 0, 0);
                entry.lastSeenMs = now;
                if (entry.ipAddress.isEmpty() && sender.protocol() == QAbstractSocket::IPv4Protocol) {
                    entry.ipAddress = sender.toString();
                }
                touchedKey = instance;
            }
        } else if (rrType == 33 && rrName.contains(QString::fromLatin1(kServiceSuffix), Qt::CaseInsensitive) && rdLen >= 6) {
            const uint16_t port = qFromBigEndian<uint16_t>(raw + offset + 4);
            int p = offset + 6;
            const QString target = readDnsName(pkt, p);
            auto& entry = services_[rrName];
            entry.instanceName = rrName.section(QLatin1Char('.'), 0, 0);
            entry.port = port;
            entry.hostName = target;
            entry.lastSeenMs = now;
            if (entry.ipAddress.isEmpty() && sender.protocol() == QAbstractSocket::IPv4Protocol) {
                entry.ipAddress = sender.toString();
            }
            touchedKey = rrName;
        } else if (rrType == 1 && rdLen == 4) {
            const QHostAddress addr(qFromBigEndian<quint32>(raw + offset));
            hostToIp[rrName] = addr.toString();
        }
        offset += rdLen;
    }

    if (!hostToIp.isEmpty()) {
        for (auto& entry : services_) {
            if (!entry.hostName.isEmpty() && hostToIp.contains(entry.hostName)) {
                entry.ipAddress = hostToIp.value(entry.hostName);
            }
        }
    }

    if (!touchedKey.isEmpty()) {
        emit servicesUpdated(currentServices());
    }
}

} // namespace fluxcopy::device
