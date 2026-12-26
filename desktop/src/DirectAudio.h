#pragma once

#include <QStringList>

namespace clearphone::DirectAudio {

QStringList arguments(const QString &destination);
bool isFailure(const QString &line);
bool hasPlayback(quint64 processId);

} // namespace clearphone::DirectAudio
