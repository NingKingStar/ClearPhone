#pragma once

#include <QJsonObject>
#include <QObject>
#include <QVariantList>
#include <QVariantMap>

namespace clearphone {

class DeviceStore {
public:
    explicit DeviceStore(const QString &filePath = {});

    QString identify(const QString &mode, const QString &hardware,
                     const QString &guid, const QString &androidId) const;
    QVariantList list() const;
    QVariantMap find(const QString &id) const;
    bool remember(const QVariantMap &record);
    bool update(const QString &id, const QVariantMap &changes);
    bool forget(const QString &id);

private:
    QByteArray randomSalt() const;
    bool save(const QList<QVariantMap> &records);

    QString m_filePath;
    QByteArray m_salt;
    QList<QVariantMap> m_records;
};

} // namespace clearphone

