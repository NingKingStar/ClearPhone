#include "Protocol.h"

#include <QCryptographicHash>
#include <QHash>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QRegularExpression>
#include <QStringList>

#include <algorithm>
#include <limits>

namespace clearphone {

namespace {

constexpr qsizetype kMaxPacket = 8 * 1024 * 1024;
constexpr qsizetype kHeaderSize = 4;
constexpr qsizetype kPacketHeader = 13;

QString pairError(const QString &message, QString *error)
{
    if (error)
        *error = message;
    return {};
}

bool validPort(const QString &value)
{
    bool ok = false;
    const int port = value.toInt(&ok);
    return ok && port >= 1024 && port <= 65535;
}

} // namespace

QString stageMessage(const QString &stage)
{
    static const QHash<QString, QString> messages{
        {QStringLiteral("CP-TCP-START"), QStringLiteral("正在联系手机端口。")},
        {QStringLiteral("CP-TCP-OK"), QStringLiteral("已连上手机端口。")},
        {QStringLiteral("CP-TCP-REFUSED"), QStringLiteral("手机端口拒绝了连接。")},
        {QStringLiteral("CP-TCP-TIMEOUT"), QStringLiteral("未能在时限内连上手机端口。")},
        {QStringLiteral("CP-TCP-UNREACHABLE"), QStringLiteral("无法连上手机端口。")},
        {QStringLiteral("CP-TLS-TIMEOUT"), QStringLiteral("已连上手机，但安全握手超时。")},
        {QStringLiteral("CP-TLS-CLOSED"), QStringLiteral("安全握手完成前连接被关闭。")},
        {QStringLiteral("CP-TLS-HANDSHAKE"), QStringLiteral("安全握手未通过。")},
        {QStringLiteral("CP-PIN-MISMATCH"), QStringLiteral("手机证书指纹不匹配，没有发送配对凭据。")},
        {QStringLiteral("CP-TLS-VERIFIED"), QStringLiteral("TLS 和手机证书指纹均已通过。")},
        {QStringLiteral("CP-PAIR-TIMEOUT"), QStringLiteral("手机没有在时限内确认配对。")},
        {QStringLiteral("CP-PAIR-DENIED"), QStringLiteral("手机未接受这次配对。")},
        {QStringLiteral("CP-PAIR-REPLY"), QStringLiteral("手机的配对回复格式异常。")},
        {QStringLiteral("CP-PAIR-OK"), QStringLiteral("手机已确认配对。")},
    };
    return messages.value(stage, stage);
}

std::optional<PairCode> parsePhonePairCode(const QString &raw, QString *error)
{
    if (raw.size() > 230) {
        pairError(QStringLiteral("配对码格式不正确。"), error);
        return std::nullopt;
    }
    const QStringList parts = raw.trimmed().split(QLatin1Char('|'));
    if (parts.size() == 5 && parts.at(0) == QStringLiteral("CP01")) {
        pairError(QStringLiteral("这是 0.1 版配对码。请让手机生成新码。"), error);
        return std::nullopt;
    }
    static const QRegularExpression pinPattern(QStringLiteral("^[a-fA-F0-9]{64}$"));
    static const QRegularExpression tokenPattern(QStringLiteral("^[a-fA-F0-9]{40}$"));
    if (parts.size() != 5 || parts.at(0) != QStringLiteral("CP02") || !isPrivateIpv4(parts.at(1))
        || !validPort(parts.at(2)) || !pinPattern.match(parts.at(3)).hasMatch()
        || !tokenPattern.match(parts.at(4)).hasMatch()) {
        pairError(QStringLiteral("请粘贴手机上的「轻投屏」显示的完整 CP02 配对码。"), error);
        return std::nullopt;
    }
    PairCode parsed;
    parsed.ip = parts.at(1);
    parsed.port = static_cast<quint16>(parts.at(2).toUInt());
    parsed.pin = parts.at(3).toLower().toLatin1();
    parsed.token = parts.at(4).toLower().toLatin1();
    return parsed;
}

std::optional<PairCode> parseReversePairCode(const QString &raw, QString *error)
{
    if (raw.size() > 230) {
        pairError(QStringLiteral("电脑配对码格式不正确。"), error);
        return std::nullopt;
    }
    const QStringList parts = raw.trimmed().split(QLatin1Char('|'));
    static const QRegularExpression pinPattern(QStringLiteral("^[a-fA-F0-9]{64}$"));
    static const QRegularExpression tokenPattern(QStringLiteral("^[a-fA-F0-9]{40}$"));
    if (parts.size() != 5 || parts.at(0) != QStringLiteral("CP03R") || !isPrivateIpv4(parts.at(1))
        || !validPort(parts.at(2)) || !pinPattern.match(parts.at(3)).hasMatch()
        || !tokenPattern.match(parts.at(4)).hasMatch()) {
        pairError(QStringLiteral("电脑正在生成的配对码无效。"), error);
        return std::nullopt;
    }
    PairCode parsed;
    parsed.ip = parts.at(1);
    parsed.port = static_cast<quint16>(parts.at(2).toUInt());
    parsed.pin = parts.at(3).toLower().toLatin1();
    parsed.token = parts.at(4).toLower().toLatin1();
    return parsed;
}

std::vector<Packet> PacketParser::feed(const QByteArray &chunk)
{
    m_buffer.append(chunk);
    std::vector<Packet> packets;
    qsizetype offset = 0;
    while (m_buffer.size() - offset >= kHeaderSize) {
        const quint32 length = readU32(m_buffer, offset);
        if (length < kPacketHeader || length > kMaxPacket) {
            m_buffer.clear();
            throw std::runtime_error("Invalid ClearPhone packet length");
        }
        if (m_buffer.size() - offset < kHeaderSize + static_cast<qsizetype>(length))
            break;
        Packet packet;
        packet.kind = static_cast<quint8>(m_buffer.at(offset + kHeaderSize));
        packet.epoch = readU32(m_buffer, offset + kHeaderSize + 1);
        packet.pts = readU64(m_buffer, offset + kHeaderSize + 5);
        packet.payload = m_buffer.mid(offset + kHeaderSize + kPacketHeader,
                                      static_cast<qsizetype>(length) - kPacketHeader);
        packets.push_back(std::move(packet));
        offset += kHeaderSize + length;
    }
    if (offset > 0)
        m_buffer.remove(0, offset);
    return packets;
}

void PacketParser::clear()
{
    m_buffer.clear();
}

qsizetype PacketParser::bufferedBytes() const
{
    return m_buffer.size();
}

QByteArray packetFromRaw(quint8 kind, quint32 epoch, quint64 pts, const QByteArray &payload)
{
    QByteArray packet;
    packet.reserve(13 + payload.size());
    packet.append(static_cast<char>(kind));
    appendU32(packet, epoch);
    appendU64(packet, pts);
    packet.append(payload);
    return packet;
}

QByteArray framePacket(const Packet &packet)
{
    const QByteArray body = packetFromRaw(packet.kind, packet.epoch, packet.pts, packet.payload);
    QByteArray framed;
    framed.reserve(4 + body.size());
    appendU32(framed, static_cast<quint32>(body.size()));
    framed.append(body);
    return framed;
}

quint32 readU32(const QByteArray &data, qsizetype offset)
{
    if (offset < 0 || offset + 4 > data.size())
        return 0;
    const auto *p = reinterpret_cast<const uchar *>(data.constData() + offset);
    return (quint32(p[0]) << 24) | (quint32(p[1]) << 16) | (quint32(p[2]) << 8) | quint32(p[3]);
}

quint64 readU64(const QByteArray &data, qsizetype offset)
{
    if (offset < 0 || offset + 8 > data.size())
        return 0;
    const auto *p = reinterpret_cast<const uchar *>(data.constData() + offset);
    quint64 value = 0;
    for (int i = 0; i < 8; ++i)
        value = (value << 8) | p[i];
    return value;
}

void appendU32(QByteArray &out, quint32 value)
{
    out.append(char((value >> 24) & 0xff));
    out.append(char((value >> 16) & 0xff));
    out.append(char((value >> 8) & 0xff));
    out.append(char(value & 0xff));
}

void appendU64(QByteArray &out, quint64 value)
{
    for (int shift = 56; shift >= 0; shift -= 8)
        out.append(char((value >> shift) & 0xff));
}

quint32 ipv4ToUint(const QString &address, bool *ok)
{
    const QStringList parts = address.split(QLatin1Char('.'));
    bool valid = parts.size() == 4;
    quint32 value = 0;
    if (valid) {
        for (const QString &part : parts) {
            bool partOk = false;
            const int number = part.toInt(&partOk);
            if (!partOk || number < 0 || number > 255 || QString::number(number) != part) {
                valid = false;
                break;
            }
            value = (value << 8) | quint32(number);
        }
    }
    if (ok)
        *ok = valid;
    return valid ? value : 0;
}

QString uintToIpv4(quint32 value)
{
    return QStringLiteral("%1.%2.%3.%4")
        .arg((value >> 24) & 0xff)
        .arg((value >> 16) & 0xff)
        .arg((value >> 8) & 0xff)
        .arg(value & 0xff);
}

bool isPrivateIpv4(quint32 value)
{
    return ((value >> 24) == 10) || ((value >> 20) == 0xac1) || ((value >> 16) == 0xc0a8);
}

bool isPrivateIpv4(const QString &address)
{
    bool ok = false;
    const quint32 value = ipv4ToUint(address, &ok);
    return ok && isPrivateIpv4(value) && address != QStringLiteral("0.0.0.0");
}

bool sameSubnet(quint32 first, quint32 second, quint32 mask)
{
    return (first & mask) == (second & mask);
}

bool safeSerial(const QString &serial)
{
    static const QRegularExpression pattern(QStringLiteral("^[a-zA-Z0-9][a-zA-Z0-9_.:\\-\\[\\]]{0,181}$"));
    return pattern.match(serial).hasMatch();
}

bool constantTimeEquals(const QByteArray &left, const QByteArray &right)
{
    if (left.size() != right.size())
        return false;
    unsigned char difference = 0;
    for (qsizetype i = 0; i < left.size(); ++i)
        difference |= static_cast<unsigned char>(left.at(i) ^ right.at(i));
    return difference == 0;
}

QString nearbyCheck(const QByteArray &pin, const QString &id)
{
    const QByteArray hash = QCryptographicHash::hash(pin + ':' + id.toLatin1(), QCryptographicHash::Sha256);
    const QString prefix = hash.toHex().left(12).toUpper();
    return QStringList{prefix.mid(0, 4), prefix.mid(4, 4), prefix.mid(8, 4)}.join(QLatin1Char(' '));
}

QString cleanDeviceName(const QString &name)
{
    QString clean;
    clean.reserve(std::min<qsizetype>(name.size(), 64));
    for (const QChar ch : name) {
        if (ch.category() != QChar::Other_Control && ch.category() != QChar::Other_Format) {
            clean.append(ch);
            if (clean.size() >= 64)
                break;
        }
    }
    clean = clean.trimmed();
    return clean.isEmpty() ? QStringLiteral("ClearPhone") : clean;
}

QJsonObject parseJsonObject(const QByteArray &payload, bool *ok)
{
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(payload, &error);
    const bool valid = error.error == QJsonParseError::NoError && document.isObject();
    if (ok)
        *ok = valid;
    return valid ? document.object() : QJsonObject{};
}

QByteArray jsonLine(const QJsonObject &object)
{
    QByteArray line = QJsonDocument(object).toJson(QJsonDocument::Compact);
    line.append('\n');
    return line;
}

} // namespace clearphone

