#pragma once

#include "Protocol.h"
#include <QFile>
#include <QFileInfo>
#include <QUuid>
#include <chrono>

namespace pc {

inline QByteArray hostPacket(char type, const QByteArray &payload) {
    QByteArray frame;
    clearphone::appendU32(frame, payload.size() + 1);
    frame.append(type);
    frame.append(payload);
    return frame;
}

// One PC-to-phone file at a time. The phone's separate upload messages do not
// acknowledge this transfer. A new attempt always gets a fresh ID.
class FileSender {
public:
    static constexpr int limit = 16 * 1024 * 1024;
    enum class Phase { Idle, Invalid, Sending, Legacy, Queued, Received, Saved, Busy,
                       Cancelled, Failed, TimedOut, Interrupted };
    using Clock = std::chrono::steady_clock;

    Phase phase() const { return state; }
    bool pending() const {
        return state == Phase::Sending || state == Phase::Queued || state == Phase::Received;
    }

    // Several reconnect attempts can follow a disconnect. Forget the old
    // transfer ID immediately but keep its warning until the next send.
    void resetSession() {
        closeSource();
        id.clear();
        if (pending())
            state = Phase::Interrupted;
        else if (state != Phase::Interrupted && state != Phase::TimedOut)
            state = Phase::Idle;
    }

    // A transport failure requires closing the session: binary chunks have
    // no ID and the receiver may already be expecting part of this file.
    bool begin(const QString &path, const QJsonObject &hello, QIODevice &out, Clock::time_point now = Clock::now()) {
        if (pending())
            return true;
        source.setFileName(path);
        remaining = source.open(QIODevice::ReadOnly) ? source.size() : 0;
        if (remaining <= 0 || remaining > limit) {
            closeSource();
            state = Phase::Invalid;
            return true;
        }
        QJsonObject header{{"op", "file"}, {"name", QFileInfo(path).fileName()}, {"size", int(remaining)}};
        if (hello["fileReceipt"].toBool()) {
            id = QUuid::createUuid().toString(QUuid::Id128);
            header["id"] = id;
        }
        state = Phase::Sending;
        deadline = now + std::chrono::seconds(30);
        const auto packet = hostPacket('J', clearphone::jsonLine(header));
        return out.write(packet) == packet.size();
    }

    bool tick(QIODevice &out, bool writable, Clock::time_point now = Clock::now()) {
        if (!pending())
            return true;
        if (now >= deadline) {
            if (state == Phase::Sending)
                return false;
            id.clear();
            state = Phase::TimedOut;
            return true;
        }
        if (state != Phase::Sending || !writable)
            return true;
        const auto block = source.read(qMin<qint64>(remaining, 65536));
        if (block.isEmpty())
            return false;
        const auto packet = hostPacket('F', block);
        if (out.write(packet) != packet.size())
            return false;
        remaining -= block.size();
        deadline = now + std::chrono::seconds(30);
        if (!remaining) {
            closeSource();
            state = id.isEmpty() ? Phase::Legacy : Phase::Queued;
        }
        return true;
    }

    void feedback(const QJsonObject &message, Clock::time_point now = Clock::now()) {
        if ((state != Phase::Queued && state != Phase::Received) || message["op"] != "fileStatus" ||
            id.isEmpty() || message["id"].toString() != id || now >= deadline)
            return;
        const auto value = message["state"].toString();
        if (state == Phase::Queued && value == "received") {
            state = Phase::Received;
            deadline = now + std::chrono::minutes(5);
            return;
        }
        if (state == Phase::Queued && value == "busy")
            state = Phase::Busy;
        else if (state == Phase::Received && value == "saved")
            state = Phase::Saved;
        else if (state == Phase::Received && value == "cancelled")
            state = Phase::Cancelled;
        else if (value == "failed")
            state = Phase::Failed;
        else
            return;
        id.clear();
    }

private:
    void closeSource() {
        source.close();
        source.setFileName({});
        remaining = 0;
    }
    QFile source;
    qint64 remaining = 0;
    QString id;
    Phase state = Phase::Idle;
    Clock::time_point deadline;
};

} // namespace pc
