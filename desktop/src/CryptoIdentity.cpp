#include "CryptoIdentity.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QSaveFile>
#include <QMessageAuthenticationCode>

#include <algorithm>
#include <vector>

#ifdef Q_OS_WIN
#include <windows.h>
#include <bcrypt.h>
#include <dpapi.h>
#endif

namespace clearphone {

namespace {

const QByteArray kP256SpkiPrefix = QByteArray::fromHex(
    "3059301306072a8648ce3d020106082a8648ce3d03010703420004");

QByteArray derLength(qsizetype length)
{
    QByteArray out;
    if (length < 128) {
        out.append(char(length));
        return out;
    }
    QByteArray bytes;
    qsizetype remaining = length;
    while (remaining > 0) {
        bytes.prepend(char(remaining & 0xff));
        remaining >>= 8;
    }
    out.append(char(0x80 | bytes.size()));
    out.append(bytes);
    return out;
}

QByteArray der(quint8 tag, const QByteArray &content)
{
    QByteArray out;
    out.append(static_cast<char>(tag));
    out.append(derLength(content.size()));
    out.append(content);
    return out;
}

QByteArray derSequence(const std::initializer_list<QByteArray> &items)
{
    QByteArray content;
    for (const QByteArray &item : items)
        content.append(item);
    return der(0x30, content);
}

QByteArray derOid(const std::vector<quint32> &arcs)
{
    QByteArray content;
    if (arcs.size() < 2)
        return {};
    content.append(char(arcs[0] * 40 + arcs[1]));
    for (std::size_t index = 2; index < arcs.size(); ++index) {
        quint32 value = arcs[index];
        char encoded[5];
        int count = 0;
        encoded[count++] = char(value & 0x7f);
        value >>= 7;
        while (value > 0) {
            encoded[count++] = char((value & 0x7f) | 0x80);
            value >>= 7;
        }
        while (count > 0)
            content.append(encoded[--count]);
    }
    return der(0x06, content);
}

QByteArray derUnsignedInteger(const QByteArray &bytes)
{
    QByteArray value = bytes;
    while (value.size() > 1 && value.front() == 0)
        value.removeFirst();
    if (value.isEmpty())
        value.append('\0');
    if (static_cast<unsigned char>(value.front()) & 0x80)
        value.prepend('\0');
    return der(0x02, value);
}

QByteArray derSmallInteger(quint32 value)
{
    QByteArray bytes;
    do {
        bytes.prepend(char(value & 0xff));
        value >>= 8;
    } while (value > 0);
    return derUnsignedInteger(bytes);
}

QByteArray encodeOid(const std::vector<quint32> &arcs)
{
    return derOid(arcs);
}

QByteArray encodeUtcTime(const QDateTime &dateTime)
{
    return der(0x17, dateTime.toUTC().toString(QStringLiteral("yyMMddHHmmss'Z'")).toLatin1());
}

QByteArray sha256(const QByteArray &data)
{
    return QCryptographicHash::hash(data, QCryptographicHash::Sha256);
}

QByteArray rawEcdsaFromDer(const QByteArray &signature)
{
    if (signature.size() < 8 || static_cast<quint8>(signature.at(0)) != 0x30)
        return {};
    int offset = 1;
    int seqLength = static_cast<quint8>(signature.at(offset++));
    if (seqLength & 0x80) {
        const int lengthBytes = seqLength & 0x7f;
        if (offset + lengthBytes > signature.size())
            return {};
        seqLength = 0;
        for (int i = 0; i < lengthBytes; ++i)
            seqLength = (seqLength << 8) | static_cast<quint8>(signature.at(offset++));
    }
    if (offset + seqLength > signature.size())
        return {};

    auto readInteger = [&](QByteArray &value) -> bool {
        if (offset >= signature.size() || static_cast<quint8>(signature.at(offset++)) != 0x02)
            return false;
        if (offset >= signature.size())
            return false;
        int length = static_cast<quint8>(signature.at(offset++));
        if (length & 0x80) {
            const int lengthBytes = length & 0x7f;
            if (lengthBytes == 0 || offset + lengthBytes > signature.size())
                return false;
            length = 0;
            for (int i = 0; i < lengthBytes; ++i)
                length = (length << 8) | static_cast<quint8>(signature.at(offset++));
        }
        if (length <= 0 || offset + length > signature.size())
            return false;
        value = signature.mid(offset, length);
        offset += length;
        while (value.size() > 32 && value.front() == 0)
            value.removeFirst();
        if (value.size() > 32)
            return false;
        if (value.size() < 32)
            value.prepend(QByteArray(32 - value.size(), '\0'));
        return true;
    };

    QByteArray r;
    QByteArray s;
    if (!readInteger(r) || !readInteger(s))
        return {};
    return r + s;
}

QByteArray derEcdsaFromRaw(const QByteArray &signature)
{
    if (signature.size() != 64)
        return {};
    return derSequence({
        derUnsignedInteger(signature.left(32)),
        derUnsignedInteger(signature.mid(32, 32)),
    });
}

#ifdef Q_OS_WIN

class AlgorithmHandle {
public:
    ~AlgorithmHandle()
    {
        if (handle)
            BCryptCloseAlgorithmProvider(handle, 0);
    }
    BCRYPT_ALG_HANDLE handle = nullptr;
};

class KeyHandle {
public:
    ~KeyHandle()
    {
        if (handle)
            BCryptDestroyKey(handle);
    }
    BCRYPT_KEY_HANDLE handle = nullptr;
};

bool openAlgorithm(AlgorithmHandle &algorithm)
{
    return BCryptOpenAlgorithmProvider(&algorithm.handle, BCRYPT_ECDSA_P256_ALGORITHM,
                                       MS_PRIMITIVE_PROVIDER, 0) >= 0;
}

bool openRsaAlgorithm(AlgorithmHandle &algorithm)
{
    return BCryptOpenAlgorithmProvider(&algorithm.handle, BCRYPT_RSA_ALGORITHM,
                                       MS_PRIMITIVE_PROVIDER, 0) >= 0;
}

QByteArray exportKey(BCRYPT_KEY_HANDLE key, LPCWSTR type)
{
    ULONG size = 0;
    BCryptExportKey(key, nullptr, type, nullptr, 0, &size, 0);
    if (size == 0)
        return {};
    QByteArray blob(static_cast<qsizetype>(size), Qt::Uninitialized);
    if (BCryptExportKey(key, nullptr, type, reinterpret_cast<PUCHAR>(blob.data()),
                        size, &size, 0) < 0) {
        return {};
    }
    blob.resize(static_cast<qsizetype>(size));
    return blob;
}

QByteArray rsaAlgorithmIdentifier()
{
    return derSequence({
        derOid({1, 2, 840, 113549, 1, 1, 1}),
        der(0x05, {}),
    });
}

QByteArray rsaInteger(const QByteArray &blob, qsizetype &offset, ULONG size)
{
    if (size == 0 || offset + static_cast<qsizetype>(size) > blob.size())
        return {};
    QByteArray value = blob.mid(offset, static_cast<qsizetype>(size));
    offset += static_cast<qsizetype>(size);
    return derUnsignedInteger(value);
}

QByteArray rsaPrivateKeyDer(const QByteArray &blob)
{
    if (blob.size() < static_cast<qsizetype>(sizeof(BCRYPT_RSAKEY_BLOB)))
        return {};
    const auto *header = reinterpret_cast<const BCRYPT_RSAKEY_BLOB *>(blob.constData());
    const qsizetype expectedSize =
        static_cast<qsizetype>(sizeof(BCRYPT_RSAKEY_BLOB))
        + header->cbPublicExp + header->cbModulus
        + header->cbPrime1 * 2 + header->cbPrime2 * 2
        + header->cbPrime1 + header->cbModulus;
    if (header->Magic != BCRYPT_RSAFULLPRIVATE_MAGIC
        || header->BitLength != 2048 || blob.size() != expectedSize) {
        return {};
    }

    qsizetype offset = sizeof(BCRYPT_RSAKEY_BLOB);
    const QByteArray publicExponent = rsaInteger(blob, offset, header->cbPublicExp);
    const QByteArray modulus = rsaInteger(blob, offset, header->cbModulus);
    const QByteArray prime1 = rsaInteger(blob, offset, header->cbPrime1);
    const QByteArray prime2 = rsaInteger(blob, offset, header->cbPrime2);
    const QByteArray exponent1 = rsaInteger(blob, offset, header->cbPrime1);
    const QByteArray exponent2 = rsaInteger(blob, offset, header->cbPrime2);
    const QByteArray coefficient = rsaInteger(blob, offset, header->cbPrime1);
    const QByteArray privateExponent = rsaInteger(blob, offset, header->cbModulus);
    if (offset != blob.size() || modulus.isEmpty() || publicExponent.isEmpty()
        || prime1.isEmpty() || prime2.isEmpty() || exponent1.isEmpty()
        || exponent2.isEmpty() || coefficient.isEmpty() || privateExponent.isEmpty()) {
        return {};
    }
    return derSequence({
        derSmallInteger(0),
        modulus,
        publicExponent,
        privateExponent,
        prime1,
        prime2,
        exponent1,
        exponent2,
        coefficient,
    });
}

QByteArray rsaSubjectPublicKeyInfo(const QByteArray &blob)
{
    if (blob.size() < static_cast<qsizetype>(sizeof(BCRYPT_RSAKEY_BLOB)))
        return {};
    const auto *header = reinterpret_cast<const BCRYPT_RSAKEY_BLOB *>(blob.constData());
    const qsizetype expectedSize =
        static_cast<qsizetype>(sizeof(BCRYPT_RSAKEY_BLOB))
        + header->cbPublicExp + header->cbModulus;
    if (header->Magic != BCRYPT_RSAPUBLIC_MAGIC || header->BitLength != 2048
        || blob.size() != expectedSize) {
        return {};
    }

    qsizetype offset = sizeof(BCRYPT_RSAKEY_BLOB);
    const QByteArray publicExponent = rsaInteger(blob, offset, header->cbPublicExp);
    const QByteArray modulus = rsaInteger(blob, offset, header->cbModulus);
    if (offset != blob.size() || modulus.isEmpty() || publicExponent.isEmpty())
        return {};
    const QByteArray publicKey = derSequence({modulus, publicExponent});
    return derSequence({
        rsaAlgorithmIdentifier(),
        der(0x03, QByteArray(1, '\0') + publicKey),
    });
}

QByteArray signRsaSha256(BCRYPT_KEY_HANDLE key, const QByteArray &digest)
{
    BCRYPT_PKCS1_PADDING_INFO padding{BCRYPT_SHA256_ALGORITHM};
    ULONG size = 0;
    if (BCryptSignHash(key, &padding,
                       const_cast<PUCHAR>(reinterpret_cast<const UCHAR *>(digest.constData())),
                       static_cast<ULONG>(digest.size()), nullptr, 0, &size,
                       BCRYPT_PAD_PKCS1) < 0
        && size == 0) {
        return {};
    }
    QByteArray signature(static_cast<qsizetype>(size), Qt::Uninitialized);
    if (BCryptSignHash(key, &padding,
                       const_cast<PUCHAR>(reinterpret_cast<const UCHAR *>(digest.constData())),
                       static_cast<ULONG>(digest.size()),
                       reinterpret_cast<PUCHAR>(signature.data()), size, &size,
                       BCRYPT_PAD_PKCS1) < 0) {
        return {};
    }
    signature.resize(static_cast<qsizetype>(size));
    return signature;
}

QByteArray signP256(BCRYPT_KEY_HANDLE key, const QByteArray &digest)
{
    ULONG size = 0;
    if (BCryptSignHash(key, nullptr, const_cast<PUCHAR>(reinterpret_cast<const UCHAR *>(digest.constData())),
                       static_cast<ULONG>(digest.size()), nullptr, 0, &size, 0) < 0
        && size == 0) {
        return {};
    }
    QByteArray raw(static_cast<qsizetype>(size), Qt::Uninitialized);
    if (BCryptSignHash(key, nullptr, const_cast<PUCHAR>(reinterpret_cast<const UCHAR *>(digest.constData())),
                       static_cast<ULONG>(digest.size()), reinterpret_cast<PUCHAR>(raw.data()),
                       size, &size, 0) < 0) {
        return {};
    }
    raw.resize(static_cast<qsizetype>(size));
    return derEcdsaFromRaw(raw);
}

#endif

} // namespace

bool CryptoIdentity::isValid() const
{
    return !certificateDer.isEmpty() && !privateKeyDer.isEmpty()
        && !pin.isEmpty() && !certificate.isNull() && !privateKey.isNull();
}

QByteArray base64DecodeStrict(const QString &text)
{
    if (text.isEmpty() || text.size() > 16384)
        return {};
    const QByteArray::FromBase64Result result =
        QByteArray::fromBase64Encoding(text.toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
    return result.decoded;
}

CryptoIdentity generateCryptoIdentity()
{
    CryptoIdentity identity;
#ifdef Q_OS_WIN
    AlgorithmHandle algorithm;
    if (!openRsaAlgorithm(algorithm))
        return identity;

    KeyHandle key;
    if (BCryptGenerateKeyPair(algorithm.handle, &key.handle, 2048, 0) < 0
        || BCryptFinalizeKeyPair(key.handle, 0) < 0) {
        return identity;
    }

    const QByteArray privateBlob = exportKey(key.handle, BCRYPT_RSAFULLPRIVATE_BLOB);
    const QByteArray publicBlob = exportKey(key.handle, BCRYPT_RSAPUBLIC_BLOB);
    const QByteArray rsaPrivateKey = rsaPrivateKeyDer(privateBlob);
    const QByteArray subjectPublicKeyInfo = rsaSubjectPublicKeyInfo(publicBlob);
    if (rsaPrivateKey.isEmpty() || subjectPublicKeyInfo.isEmpty())
        return identity;

    identity.privateKeyDer = derSequence({
        derSmallInteger(0),
        rsaAlgorithmIdentifier(),
        der(0x04, rsaPrivateKey),
    });

    QByteArray serial(16, Qt::Uninitialized);
    if (BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(serial.data()),
                        static_cast<ULONG>(serial.size()), BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0) {
        return {};
    }
    serial[0] = char((static_cast<unsigned char>(serial[0]) & 0x7f) | 1);

    const QByteArray name = der(0x30, der(0x31, derSequence({
        derOid({2, 5, 4, 3}),
        der(0x0c, QByteArrayLiteral("ClearPhone local")),
    })));
    const QByteArray signatureAlgorithm = derSequence({
        derOid({1, 2, 840, 113549, 1, 1, 11}),
        der(0x05, {}),
    });
    const QByteArray keyUsage = derSequence({
        derOid({2, 5, 29, 15}),
        der(0x01, QByteArray(1, static_cast<char>(0xff))),
        der(0x04, der(0x03, QByteArray::fromHex("05a0"))),
    });
    const QByteArray extendedKeyUsage = derSequence({
        derOid({2, 5, 29, 37}),
        der(0x04, derSequence({derOid({1, 3, 6, 1, 5, 5, 7, 3, 1})})),
    });
    const QByteArray extensions = der(0xA3, derSequence({keyUsage, extendedKeyUsage}));
    const QDateTime now = QDateTime::currentDateTimeUtc();
    const QByteArray tbs = derSequence({
        der(0xA0, derSmallInteger(2)),
        derUnsignedInteger(serial),
        signatureAlgorithm,
        name,
        derSequence({
            encodeUtcTime(now.addDays(-1)),
            encodeUtcTime(now.addDays(1)),
        }),
        name,
        subjectPublicKeyInfo,
        extensions,
    });
    const QByteArray signature = signRsaSha256(key.handle, sha256(tbs));
    if (signature.isEmpty())
        return {};
    identity.certificateDer = derSequence({
        tbs,
        signatureAlgorithm,
        der(0x03, QByteArray(1, '\0') + signature),
    });
#else
    return identity;
#endif

    identity.pin = QString::fromLatin1(sha256(identity.certificateDer).toHex());
    identity.certificate = QSslCertificate(identity.certificateDer, QSsl::Der);
    identity.privateKey = QSslKey(identity.privateKeyDer, QSsl::Rsa, QSsl::Der,
                                  QSsl::PrivateKey, QByteArray());
    return identity;
}

// Bind a persistent computer identity to this temporary TLS certificate
// and this phone challenge. The private key stays under user-scoped DPAPI.
ComputerProof signComputerOffer(const QString &keyFile, const QByteArray &pin, const QString &id)
{
#ifdef Q_OS_WIN
    AlgorithmHandle algorithm;
    KeyHandle key;
    if (keyFile.isEmpty() || pin.size() != 64 || id.size() != 32 || !openAlgorithm(algorithm))
        return {};
    QFile file(keyFile);
    if (file.exists()) {
        if (!file.open(QIODevice::ReadOnly) || file.size() <= 0 || file.size() > 4096)
            return {};
        auto blob = file.readAll();
        DATA_BLOB encrypted{DWORD(blob.size()), reinterpret_cast<BYTE *>(blob.data())}, plain{};
        if (!CryptUnprotectData(&encrypted, nullptr, nullptr, nullptr, nullptr,
                                CRYPTPROTECT_UI_FORBIDDEN, &plain))
            return {};
        const auto result = BCryptImportKeyPair(algorithm.handle, nullptr, BCRYPT_ECCPRIVATE_BLOB,
                                                &key.handle, plain.pbData, plain.cbData, 0);
        SecureZeroMemory(plain.pbData, plain.cbData);
        LocalFree(plain.pbData);
        if (result < 0)
            return {};
    } else {
        if (BCryptGenerateKeyPair(algorithm.handle, &key.handle, 256, 0) < 0
            || BCryptFinalizeKeyPair(key.handle, 0) < 0)
            return {};
        auto blob = exportKey(key.handle, BCRYPT_ECCPRIVATE_BLOB);
        if (blob.isEmpty())
            return {};
        DATA_BLOB plain{DWORD(blob.size()), reinterpret_cast<BYTE *>(blob.data())}, encrypted{};
        const bool ok = CryptProtectData(&plain, nullptr, nullptr, nullptr, nullptr,
                                         CRYPTPROTECT_UI_FORBIDDEN, &encrypted);
        SecureZeroMemory(plain.pbData, plain.cbData);
        if (!ok)
            return {};
        QSaveFile output(keyFile);
        const bool saved = output.open(QIODevice::WriteOnly)
            && output.write(reinterpret_cast<const char *>(encrypted.pbData), encrypted.cbData) == encrypted.cbData
            && output.commit();
        LocalFree(encrypted.pbData);
        if (!saved)
            return {};
    }
    const auto publicBlob = exportKey(key.handle, BCRYPT_ECCPUBLIC_BLOB);
    if (publicBlob.size() != sizeof(BCRYPT_ECCKEY_BLOB) + 64)
        return {};
    const auto message = QByteArrayLiteral("ClearPhone-computer-v1|") + pin + '|' + id.toLatin1();
    return {kP256SpkiPrefix + publicBlob.right(64), signP256(key.handle, sha256(message))};
#else
    return {};
#endif
}

bool verifyEcdsaP256(const QByteArray &spkiDer,
                     const QByteArray &message,
                     const QByteArray &derSignature)
{
#ifdef Q_OS_WIN
    if (spkiDer.size() != 91 || !spkiDer.startsWith(kP256SpkiPrefix))
        return false;
    const QByteArray rawSignature = rawEcdsaFromDer(derSignature);
    if (rawSignature.size() != 64)
        return false;

    AlgorithmHandle algorithm;
    if (!openAlgorithm(algorithm))
        return false;

    QByteArray publicBlob(sizeof(BCRYPT_ECCKEY_BLOB) + 64, Qt::Uninitialized);
    auto *header = reinterpret_cast<BCRYPT_ECCKEY_BLOB *>(publicBlob.data());
    header->dwMagic = BCRYPT_ECDSA_PUBLIC_P256_MAGIC;
    header->cbKey = 32;
    publicBlob.replace(sizeof(BCRYPT_ECCKEY_BLOB), 64, spkiDer.right(64));

    KeyHandle key;
    if (BCryptImportKeyPair(algorithm.handle, nullptr, BCRYPT_ECCPUBLIC_BLOB,
                            &key.handle, reinterpret_cast<PUCHAR>(publicBlob.data()),
                            static_cast<ULONG>(publicBlob.size()), 0) < 0) {
        return false;
    }
    const QByteArray digest = sha256(message);
    return BCryptVerifySignature(
               key.handle, nullptr,
               const_cast<PUCHAR>(reinterpret_cast<const UCHAR *>(digest.constData())),
               static_cast<ULONG>(digest.size()),
               reinterpret_cast<PUCHAR>(const_cast<char *>(rawSignature.constData())),
               static_cast<ULONG>(rawSignature.size()), 0) >= 0;
#else
    Q_UNUSED(spkiDer);
    Q_UNUSED(message);
    Q_UNUSED(derSignature);
    return false;
#endif
}

QString verifyNearbyIdentity(const QString &identityBase64,
                             const QString &signatureBase64,
                             const QByteArray &pin,
                             const QString &id)
{
    const QByteArray spki = base64DecodeStrict(identityBase64);
    const QByteArray signature = base64DecodeStrict(signatureBase64);
    if (spki.size() != 91 || signature.isEmpty())
        return {};
    const QByteArray message = QByteArrayLiteral("ClearPhone-nearby-v1|")
        + pin + '|' + id.toLatin1();
    if (!verifyEcdsaP256(spki, message, signature))
        return {};
    return QString::fromLatin1(sha256(spki).toHex());
}

} // namespace clearphone

