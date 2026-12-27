#pragma once
#include "PcMedia.h"
#include <QByteArray>
#include <QtEndian>
#include <cstring>
#include <deque>
#include <optional>

namespace pc {

// DXGI reports raw QPC ticks. WASAPI already converts the same counter to 100 ns.
qint64 counter100ns(qint64 ticks, qint64 frequency);

inline QByteArray mediaPayload(qint64 first100ns, const char *data, qsizetype bytes) {
    QByteArray payload(8 + bytes, Qt::Uninitialized);
    qToBigEndian<quint64>(first100ns / 10000, payload.data());
    if (data)
        memcpy(payload.data() + 8, data, bytes);
    else
        memset(payload.data() + 8, 0, bytes);
    return payload;
}

inline bool recentCapture(qint64 stamp, qint64 now) {
    return stamp > 0 && stamp <= now && now - stamp <= 10'000'000;
}

class DesktopTime {
    qint64 previous = 0;

public:
    qint64 capture(qint64 presentTicks, qint64 mouseTicks, qint64 acquiredTicks, qint64 frequency) {
        const auto now = counter100ns(acquiredTicks, frequency);
        const auto stamp = counter100ns(presentTicks ? presentTicks : mouseTicks, frequency);
        // Pointer-only updates may have no desktop presentation time.
        previous = recentCapture(stamp, now) && stamp > previous ? stamp : now;
        return previous;
    }
};

// Keep the encoder's nominal time base and use its PTS as the source frame ID.
// Each encoder instance owns its pending set, including across bitrate changes.
class EncoderTimes {
    struct Entry {
        qint64 id, captured;
    };
    std::deque<Entry> pending;
    qint64 next = 0;

public:
    std::optional<qint64> submit(qint64 captured) {
        if (captured <= 0 || pending.size() >= 64)
            return std::nullopt;
        pending.push_back({next++, captured});
        return pending.back().id;
    }

    std::optional<qint64> take(qint64 pts, qint64 dts) {
        if (pending.empty())
            return std::nullopt;
        // B frames are disabled. If the codec strips both IDs, use input order.
        const qint64 id = pts >= 0 ? pts : (dts >= 0 ? dts : pending.front().id);
        for (auto it = pending.begin(); it != pending.end(); ++it) {
            if (it->id == id) {
                const auto stamp = it->captured;
                pending.erase(it);
                return stamp;
            }
        }
        return std::nullopt;
    }
};

class LoopbackTime {
    qint64 next = 0;
    bool estimated = false;
    bool predict = false;
    quint32 skipped = 0;

public:
    static qint64 span(quint32 frames) { return qint64(frames) * 10'000'000 / 48000; }
    quint32 skippedFrames() const { return skipped; }
    void restart() { predict = false; }

    qint64 capture(quint64 first, quint32 frames, qint64 read, bool invalid, bool discontinuity) {
        skipped = 0;
        if (discontinuity)
            restart();
        if (!frames || read <= 0)
            return 0;
        const auto duration = span(frames);
        const bool measured = !invalid && first <= quint64(read) && recentCapture(qint64(first), read);
        // A discontinuity invalidates extrapolation, not the end of PCM already sent.
        const bool adjacent = predict && next >= read - 2'000'000 && next <= read + 2'000'000;
        const auto start = measured ? qint64(first) : (adjacent ? next : read - duration);
        if (start <= 0)
            return 0;

        // An estimate made while draining a backlog can lead the real clock.
        // Never advance the output boundary on a covered packet. Once the
        // measured stream crosses it, send only the new samples at their own PTS.
        if (start < next) {
            if (start + duration <= next)
                return 0;
            const auto overlap = next - start;
            // Continuous measured packets can jitter by a fraction of a sample.
            if (estimated || !measured || !predict || overlap > span(1)) {
                skipped = quint32((overlap * 48000 + 9'999'999) / 10'000'000);
                if (skipped >= frames)
                    return 0;
            }
        }
        next = start + duration;
        estimated = !measured;
        predict = true;
        return start + span(skipped);
    }
};

bool sendPcm(qint64 first100ns, const QByteArray &pcm, quint32 frames, const Send &send,
             quint32 skip = 0);
} // namespace pc
