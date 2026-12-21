#pragma once

#include <QByteArray>
#include <QImage>
#include <QObject>

struct AVCodecContext;
struct AVFrame;
struct AVPacket;
struct SwsContext;

namespace clearphone {

class VideoDecoder : public QObject {
    Q_OBJECT

public:
    explicit VideoDecoder(QObject *parent = nullptr);
    ~VideoDecoder() override;

public slots:
    void resetCodec();
    void decodePacket(const QByteArray &payload, qint64 pts, quint32 epoch, bool keyframe);

signals:
    void frameDecoded(const QImage &image, quint32 epoch, qint64 pts);
    void decoderError(const QString &message, quint32 epoch);

private:
    bool ensureDecoder();
    void drainFrames(quint32 epoch);
    void release();

    AVCodecContext *m_context = nullptr;
    AVFrame *m_frame = nullptr;
    AVPacket *m_packet = nullptr;
    SwsContext *m_sws = nullptr;
    int m_swsWidth = 0;
    int m_swsHeight = 0;
    int m_swsFormat = -1;
};

} // namespace clearphone

