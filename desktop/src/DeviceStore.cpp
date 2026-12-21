#include "DeviceStore.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMessageAuthenticationCode>
#include <QRandomGenerator>
#include <QSaveFile>

namespace clearphone {

namespace {

QString jsonArrayString(const QStringList &values)
{
    QJsonArray array;
    for (const QString &value : values)
        array.append(value);
    return QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact));
}

} // namespace

DeviceStore::DeviceStore(const QString &filePath)
    : m_filePath(filePath)
{
    if (!m_filePath.isEmpty() && QFile::exists(m_filePath)) {
        QFile file(m_filePath);
        if (file.open(QIODevice::ReadOnly)) {
            const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
            const QJsonObject root = document.object();
            const QByteArray salt = root.value(QStringLiteral("salt")).toString().toLatin1();
            if (salt.size() == 64) {
                m_salt = salt;
                const QJsonArray records = root.value(QStringLiteral("records")).toArray();
                for (const QJsonValue &value : records) {
                    const QVariantMap record = value.toObject().toVariantMap();
                    const QString id = record.value(QStringLiteral("id")).toString();
                    const QString mode = record.value(QStringLiteral("mode")).toString();
                    const QString name = record.value(QStringLiteral("name")).toString();
                    if (id.size() == 64 && (mode == QStringLiteral("usb")
                                            || mode == QStringLiteral("wireless")
                                            || mode == QStringLiteral("lan"))
                        && !name.isEmpty() && m_records.size() < 20) {
                        m_records.append(record);
                    }
                }
                return;
            }
        }
    }
    m_salt = randomSalt();
}

QByteArray DeviceStore::randomSalt() const
{
    QByteArray salt(32, Qt::Uninitialized);
    QRandomGenerator::system()->fillRange(reinterpret_cast<quint32 *>(salt.data()), salt.size() / 4);
    return salt.toHex();
}

QString DeviceStore::identify(const QString &mode, const QString &hardware,
                              const QString &guid, const QString &androidId) const
{
    if (hardware.isEmpty() && guid.isEmpty() && androidId.isEmpty())
        return {};
    const QByteArray message = jsonArrayString({mode, hardware, guid, androidId}).toUtf8();
    QMessageAuthenticationCode hmac(QCryptographicHash::Sha256, m_salt);
    hmac.addData(message);
    return QString::fromLatin1(hmac.result().toHex());
}

QVariantList DeviceStore::list() const
{
    QVariantList result;
    for (const QVariantMap &record : m_records)
        result.append(record);
    return result;
}

QVariantMap DeviceStore::find(const QString &id) const
{
    for (const QVariantMap &record : m_records) {
        if (record.value(QStringLiteral("id")).toString() == id)
            return record;
    }
    return {};
}

bool DeviceStore::remember(const QVariantMap &record)
{
    const QString id = record.value(QStringLiteral("id")).toString();
    const QString mode = record.value(QStringLiteral("mode")).toString();
    if (id.size() != 64 || (!mode.isEmpty() && mode != QStringLiteral("usb")
                            && mode != QStringLiteral("wireless")
                            && mode != QStringLiteral("lan"))) {
        return false;
    }
    QList<QVariantMap> next;
    next.append(record);
    for (const QVariantMap &existing : m_records) {
        if (existing.value(QStringLiteral("id")).toString() == id)
            continue;
        QVariantMap copy = existing;
        if (record.value(QStringLiteral("auto")).toBool())
            copy.insert(QStringLiteral("auto"), false);
        next.append(copy);
        if (next.size() >= 20)
            break;
    }
    return save(next);
}

bool DeviceStore::update(const QString &id, const QVariantMap &changes)
{
    if (m_filePath.isEmpty())
        return false;
    QList<QVariantMap> next = m_records;
    bool found = false;
    for (QVariantMap &record : next) {
        if (record.value(QStringLiteral("id")).toString() != id)
            continue;
        for (auto it = changes.cbegin(); it != changes.cend(); ++it)
            record.insert(it.key(), it.value());
        found = true;
        break;
    }
    if (!found)
        return false;
    if (changes.value(QStringLiteral("auto")).toBool()) {
        for (QVariantMap &record : next) {
            if (record.value(QStringLiteral("id")).toString() != id)
                record.insert(QStringLiteral("auto"), false);
        }
    }
    return save(next);
}

bool DeviceStore::forget(const QString &id)
{
    QList<QVariantMap> next;
    bool removed = false;
    for (const QVariantMap &record : m_records) {
        if (record.value(QStringLiteral("id")).toString() == id) {
            removed = true;
            continue;
        }
        next.append(record);
    }
    return removed && save(next);
}

bool DeviceStore::save(const QList<QVariantMap> &records)
{
    m_records = records;
    if (m_filePath.isEmpty())
        return true;
    QDir().mkpath(QFileInfo(m_filePath).absolutePath());
    QJsonArray array;
    for (const QVariantMap &record : records)
        array.append(QJsonObject::fromVariantMap(record));
    QJsonObject root{
        {QStringLiteral("salt"), QString::fromLatin1(m_salt)},
        {QStringLiteral("records"), array},
    };
    QSaveFile file(m_filePath);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    return file.commit();
}

} // namespace clearphone

