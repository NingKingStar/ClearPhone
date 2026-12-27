#pragma once

#include <QByteArray>
#include <QPointer>
#include <QSaveFile>
#include <QSslSocket>
#include <utility>

namespace pc {

// One complete phone upload awaiting a local save decision.
class PendingFile {
public:
    enum class Result { Unchanged, Failed, Saved };

    bool isEmpty() const { return bytes.isEmpty(); }
    qsizetype size() const { return bytes.size(); }

    void set(QString suggestedName, QByteArray contents) {
        ++receipt;
        name = std::move(suggestedName);
        bytes = std::move(contents);
    }
    void clear() {
        name.clear();
        bytes.clear();
    }

    // The native picker pumps events. The stream may restart, the phone may
    // reconnect or another receipt may replace this one while it is open.
    template<class AuthorizedPeer, class ChoosePath>
    Result save(AuthorizedPeer authorizedPeer, ChoosePath choosePath) {
        const QPointer<QSslSocket> sender = authorizedPeer();
        if (!sender || isEmpty())
            return Result::Unchanged;
        const auto ticket = receipt;
        const QString suggested = name;
        const auto path = choosePath(suggested);
        if (path.isEmpty() || !sender || sender != authorizedPeer() || ticket != receipt || isEmpty())
            return Result::Unchanged;
        QSaveFile out(path);
        if (!out.open(QIODevice::WriteOnly) || out.write(bytes) != bytes.size() || !out.commit())
            return Result::Failed;
        clear();
        return Result::Saved;
    }

private:
    quint64 receipt = 0;
    QString name;
    QByteArray bytes;
};

} // namespace pc
