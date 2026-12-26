#pragma once

#include <QObject>
#include <QElapsedTimer>
#include <QTimer>

class QAudioSink;
class QIODevice;
class QTcpSocket;
struct AVCodecContext;
struct AVFrame;
struct AVPacket;

namespace clearphone::native {

class Audio final : public QObject {
    Q_OBJECT
public:
    explicit Audio(QTcpSocket *socket);
    ~Audio() override;
    bool prepareOutput();
    void start();
signals:
    void failed();

private:
    bool open(const QByteArray &config);
    bool decode();
    void pump();
    void flush();
    QTcpSocket *stream;
    QAudioSink *sink = nullptr;
    QIODevice *output = nullptr;
    AVCodecContext *decoder = nullptr;
    AVFrame *frame = nullptr;
    AVPacket *packet = nullptr;
    QByteArray pcm;
    QTimer retry;
    QElapsedTimer stalled;
    bool header = false;
};

} // namespace clearphone::native
