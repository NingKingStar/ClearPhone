#pragma once
#include "CryptoIdentity.h"
#include <QCryptographicHash>
#include <QJsonObject>
#include <QSettings>
#include <optional>

namespace pc {
// Keep the existing standard-mode records. Neither side can use them
// to recognize a new administrator-mode pairing.
inline QString grantFile(bool administrator) {
    return administrator ? QStringLiteral("admin-phones.ini") : QStringLiteral("phones.ini");
}
inline QString identityFile(bool administrator) {
    return administrator ? QStringLiteral("admin-host.dpapi") : QStringLiteral("host.dpapi");
}
inline std::optional<bool> savedGrant(const QSettings &file, const QString &id) {
    const auto value = file.value(id + "/control").toString();
    if (file.status() != QSettings::NoError || id.isEmpty() || (value != "true" && value != "false"))
        return {};
    return value == "true";
}
inline bool updateGrant(QSettings &file, const QString &id, const QString &name, std::optional<bool> permission) {
    if (id.isEmpty())
        return false;
    if (permission.has_value()) {
        file.setValue(id + "/control", *permission);
        file.setValue(id + "/name", name);
    } else {
        file.remove(id);
    }
    file.sync();
    return file.status() == QSettings::NoError;
}
// A saved viewing grant cannot authorize input.
inline bool mayResume(std::optional<bool> grant, bool knownHost, bool control, bool askBeforeConnect) {
    return !askBeforeConnect && knownHost && grant.has_value() && (!control || *grant);
}

inline QString verifyPhone(const QJsonObject &hello, const QByteArray &pin, const QByteArray &nonce) {
    const auto key = clearphone::base64DecodeStrict(hello["key"].toString());
    const auto sig = clearphone::base64DecodeStrict(hello["sig"].toString());
    if (pin.size() != 64 || nonce.size() != 32 || sig.size() < 8 || sig.size() > 72 ||
        quint8(sig[0]) != 0x30 || quint8(sig[1]) != sig.size() - 2)
        return {};
    int offset = 2;
    for (int i = 0; i < 2; i++) {
        if (offset + 2 > sig.size() || sig[offset++] != 2)
            return {};
        int n = quint8(sig[offset++]);
        if (n < 1 || n > 33 || offset + n > sig.size())
            return {};
        offset += n;
    }
    if (offset != sig.size() || !clearphone::verifyEcdsaP256(key, "CPPC1|" + pin + "|" + nonce, sig))
        return {};
    return QString::fromLatin1(QCryptographicHash::hash(key, QCryptographicHash::Sha256).toHex());
}

inline int recoveryScore(int score, int mbps, qint64 bytes) {
    // A single 60 FPS frame can exceed 16 ms of data. Penalize brief bursts
    // without discarding every earlier sample of an otherwise clear queue.
    if (bytes > mbps * 15000)
        return 0;
    return bytes < mbps * 2000 ? qMin(30, score + 1) : qMax(0, score - 1);
}

inline int nextRate(int current, int ceiling, bool adaptive, int high, int low) {
    if (!adaptive)
        return ceiling;
    if (high >= 4)
        return qMax(ceiling / 2, current - ceiling / 4);
    if (low >= 30)
        return qMin(ceiling, current + ceiling / 4);
    return current;
}

enum class ScreenDecision { Unchanged, Private, Unavailable, Switch };

struct StreamTarget {
    int screen = 0;
    int rate = 0;

    // Zero rate marks an inactive session. A new session must never inherit held input.
    bool onlyRateChanges(StreamTarget next) const {
        return rate > 0 && next.rate > 0 && screen == next.screen && rate != next.rate;
    }

    // The same rule applies to viewers and controllers. In particular a
    // protected stream must not even probe or start a replacement display.
    ScreenDecision screenRequest(int requested, qsizetype count, bool privacy, const auto &available) const {
        if (requested < 0 || requested >= count)
            return ScreenDecision::Unavailable;
        if (requested == screen)
            return ScreenDecision::Unchanged;
        if (privacy)
            return ScreenDecision::Private;
        return available(requested) ? ScreenDecision::Switch : ScreenDecision::Unavailable;
    }
};
} // namespace pc
