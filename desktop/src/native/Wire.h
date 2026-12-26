#pragma once

#include <QDataStream>
#include <QIODevice>
#include <QRect>
#include <QtEndian>

namespace clearphone::native {

// scrcpy 5.1, after the four-byte stream codec id. Session records have
// no payload. Config records must be prepended to the next H.264 access unit.
struct Header {
    bool session, config, key;
    quint32 width, height, length;
    qint64 pts;

    static constexpr int MaxPacket = 16 * 1024 * 1024;
    static Header parse(const char *data)
    {
        const auto flags = qFromBigEndian<quint64>(data);
        const auto last = qFromBigEndian<quint32>(data + 8);
        if (flags >> 63)
            return {true, false, false, quint32(flags), last, 0, 0};
        return {false, bool(flags & (1ULL << 62)), bool(flags & (1ULL << 61)),
                0, 0, last, qint64(flags & ((1ULL << 61) - 1))};
    }
    bool valid() const
    {
        return session ? width && height && width <= 16384 && height <= 16384
                       : length && length <= MaxPacket;
    }
};

inline QRect viewport(QSize area, QSize frame)
{
    const auto size = frame.scaled(area, Qt::KeepAspectRatio);
    return QRect((area.width() - size.width()) / 2, (area.height() - size.height()) / 2,
                 size.width(), size.height());
}

inline QByteArray pointerMessage(QSize frame, QSize area, QPoint point, int action,
                                 int wheel = 0, bool horizontal = false)
{
    if (frame.isEmpty() || area.isEmpty())
        return {};
    const auto rect = viewport(area, frame);
    if (rect.isEmpty() || ((!action || wheel) && !rect.contains(point)))
        return {};
    point -= rect.topLeft();
    QByteArray data;
    QDataStream stream(&data, QIODevice::WriteOnly);
    if (wheel)
        stream << quint8(3);
    else
        stream << quint8(2) << quint8(action) << qint64(-2);
    stream << qint32(qBound(0, point.x() * frame.width() / rect.width(), frame.width() - 1))
           << qint32(qBound(0, point.y() * frame.height() / rect.height(), frame.height() - 1))
           << quint16(frame.width()) << quint16(frame.height());
    if (wheel) {
        const auto delta = qBound(-32768, wheel * 2048 / 120, 32767);
        stream << qint16(horizontal ? delta : 0) << qint16(horizontal ? 0 : delta) << quint32(0);
    } else {
        stream << quint16(action == 1 ? 0 : 65535) << quint32(0) << quint32(0);
    }
    return data;
}

} // namespace clearphone::native
