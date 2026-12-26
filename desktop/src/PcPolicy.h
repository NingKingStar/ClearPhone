#pragma once
#include "CryptoIdentity.h"
#include <QCryptographicHash>
#include <QJsonObject>
#include <optional>

namespace pc {
// A saved viewing grant can never authorize input. A request for a new
// permission needs fresh approval even when both keys are recognized.
inline bool mayResume(std::optional<bool> grant, bool knownHost, bool control, bool administrator = false) {
    return !administrator && knownHost && grant.has_value() && (!control || *grant);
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

inline int nextRate(int current, int ceiling, bool adaptive, int high, int low) {
    if (!adaptive)
        return ceiling;
    if (high >= 4)
        return qMax(ceiling / 2, current - ceiling / 4);
    if (low >= 30)
        return qMin(ceiling, current + ceiling / 4);
    return current;
}

struct StreamTarget {
    int screen = 0;
    int rate = 0;

    // Zero rate marks an inactive session. A new session must never inherit held input.
    bool onlyRateChanges(StreamTarget next) const {
        return rate > 0 && next.rate > 0 && screen == next.screen && rate != next.rate;
    }
};
} // namespace pc
