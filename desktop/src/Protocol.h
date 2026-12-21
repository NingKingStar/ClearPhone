#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <cstdint>
#include <optional>
#include <vector>

namespace clearphone {

struct PairCode {
    QString ip;
    quint16 port = 0;
    QByteArray pin;
    QByteArray token;
};

std::optional<PairCode> parsePhonePairCode(const QString &raw, QString *error = nullptr);
std::optional<PairCode> parseReversePairCode(const QString &raw, QString *error = nullptr);
QString stageMessage(const QString &stage);

struct Packet {
    quint8 kind = 0;
    quint32 epoch = 0;
    quint64 pts = 0;
    QByteArray payload;
};

class PacketParser {
public:
    std::vector<Packet> feed(const QByteArray &chunk);
    void clear();
    qsizetype bufferedBytes() const;

private:
    QByteArray m_buffer;
};

QByteArray framePacket(const Packet &packet);
QByteArray packetFromRaw(quint8 kind, quint32 epoch, quint64 pts, const QByteArray &payload);
quint32 readU32(const QByteArray &data, qsizetype offset = 0);
quint64 readU64(const QByteArray &data, qsizetype offset = 0);
void appendU32(QByteArray &out, quint32 value);
void appendU64(QByteArray &out, quint64 value);

bool isPrivateIpv4(const QString &address);
quint32 ipv4ToUint(const QString &address, bool *ok = nullptr);
QString uintToIpv4(quint32 value);
bool isPrivateIpv4(quint32 value);
bool sameSubnet(quint32 first, quint32 second, quint32 mask);
bool safeSerial(const QString &serial);
bool constantTimeEquals(const QByteArray &left, const QByteArray &right);
QString nearbyCheck(const QByteArray &pin, const QString &id);
QString cleanDeviceName(const QString &name);

QJsonObject parseJsonObject(const QByteArray &payload, bool *ok = nullptr);
QByteArray jsonLine(const QJsonObject &object);

} // namespace clearphone

