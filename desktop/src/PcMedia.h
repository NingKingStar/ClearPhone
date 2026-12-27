#pragma once
#include <QAudioFormat>
#include <QRect>
#include <QStringList>
#include <functional>
#include <thread>

namespace pc {
struct Display {
    QString name;
    QRect rect;
    int adapter, output;
    bool operator==(const Display &) const = default;
};
QList<Display> displays();
struct Profile {
    int height = 1080, fps = 60, mbps = 16;
    QSize fit(QSize source) const;
};
// V and A payloads already start with the source time in big-endian milliseconds.
using Send = std::function<bool(char, QByteArray)>;
void video(std::stop_token stop, Display screen, Profile quality, Send send);
class LoopbackTime;
void audio(std::stop_token stop, bool mute, Send send, LoopbackTime &timeline);
QByteArray microphonePcm(const QByteArray &mono, const QAudioFormat &output);
bool unlocked();
} // namespace pc
