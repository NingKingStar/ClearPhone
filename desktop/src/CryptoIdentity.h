#pragma once

#include <QByteArray>
#include <QString>
#include <QSslCertificate>
#include <QSslKey>

namespace clearphone {

struct CryptoIdentity {
    CryptoIdentity() = default;

    QByteArray certificateDer;
    QByteArray privateKeyDer;
    QString pin;
    QSslCertificate certificate;
    QSslKey privateKey;

    bool isValid() const;
};

CryptoIdentity generateCryptoIdentity();

struct ComputerProof {
    QByteArray publicKey;
    QByteArray signature;
};
ComputerProof signComputerOffer(const QString &keyFile, const QByteArray &pin, const QString &id);
QString verifyNearbyIdentity(const QString &identityBase64,
                             const QString &signatureBase64,
                             const QByteArray &pin,
                             const QString &id);
bool verifyEcdsaP256(const QByteArray &spkiDer,
                     const QByteArray &message,
                     const QByteArray &derSignature);

QByteArray base64DecodeStrict(const QString &text);

} // namespace clearphone

