#include "VideoDecoder.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>
}

#include <cstring>

namespace clearphone {

VideoDecoder::VideoDecoder(QObject *parent)
    : QObject(parent)
{
}

VideoDecoder::~VideoDecoder()
{
    release();
    if (m_frame)
        av_frame_free(&m_frame);
    if (m_packet)
        av_packet_free(&m_packet);
}

void VideoDecoder::resetCodec()
{
    if (m_context) {
        avcodec_free_context(&m_context);
        m_context = nullptr;
    }
}

bool VideoDecoder::ensureDecoder()
{
    if (m_context)
        return true;
    const AVCodec *codec = avcodec_find_decoder(AV_CODEC_ID_H264);
    if (!codec)
        return false;
    m_context = avcodec_alloc_context3(codec);
    if (!m_context)
        return false;
    m_context->thread_count = 0;
    m_context->flags |= AV_CODEC_FLAG_LOW_DELAY;
    m_context->flags2 |= AV_CODEC_FLAG2_FAST;
    if (avcodec_open2(m_context, codec, nullptr) < 0) {
        avcodec_free_context(&m_context);
        return false;
    }
    if (!m_frame)
        m_frame = av_frame_alloc();
    if (!m_packet)
        m_packet = av_packet_alloc();
    return m_frame && m_packet;
}

void VideoDecoder::decodePacket(const QByteArray &payload, qint64 pts, quint32 epoch, bool keyframe)
{
    if (payload.isEmpty() || payload.size() > 8 * 1024 * 1024)
        return;
    if (!ensureDecoder()) {
        emit decoderError(QStringLiteral("找不到可用的 H.264 解码器。"), epoch);
        return;
    }
    if (av_new_packet(m_packet, payload.size()) < 0)
        return;
    std::memcpy(m_packet->data, payload.constData(), static_cast<std::size_t>(payload.size()));
    m_packet->pts = pts;
    m_packet->dts = pts;
    m_packet->flags = keyframe ? AV_PKT_FLAG_KEY : 0;

    int result = avcodec_send_packet(m_context, m_packet);
    av_packet_unref(m_packet);
    if (result == AVERROR(EAGAIN)) {
        drainFrames(epoch);
        if (av_new_packet(m_packet, payload.size()) < 0)
            return;
        std::memcpy(m_packet->data, payload.constData(), static_cast<std::size_t>(payload.size()));
        m_packet->pts = pts;
        m_packet->dts = pts;
        m_packet->flags = keyframe ? AV_PKT_FLAG_KEY : 0;
        result = avcodec_send_packet(m_context, m_packet);
        av_packet_unref(m_packet);
    }
    if (result < 0) {
        resetCodec();
        emit decoderError(QStringLiteral("画面数据无法解码，正在等待新关键帧。"), epoch);
        return;
    }
    drainFrames(epoch);
}

void VideoDecoder::drainFrames(quint32 epoch)
{
    while (m_context && avcodec_receive_frame(m_context, m_frame) == 0) {
        const int width = m_frame->width;
        const int height = m_frame->height;
        const auto format = static_cast<AVPixelFormat>(m_frame->format);
        if (width <= 0 || height <= 0 || width > 8192 || height > 8192)
            continue;
        if (m_swsWidth != width || m_swsHeight != height || m_swsFormat != int(format)) {
            if (m_sws)
                sws_freeContext(m_sws);
            m_sws = sws_getContext(width, height, format,
                                   width, height, AV_PIX_FMT_BGRA,
                                   SWS_BILINEAR | SWS_ACCURATE_RND,
                                   nullptr, nullptr, nullptr);
            m_swsWidth = width;
            m_swsHeight = height;
            m_swsFormat = int(format);
        }
        if (!m_sws)
            continue;
        QImage image(width, height, QImage::Format_RGB32);
        uint8_t *destination[4] = {image.bits(), nullptr, nullptr, nullptr};
        int destinationLines[4] = {image.bytesPerLine(), 0, 0, 0};
        sws_scale(m_sws, m_frame->data, m_frame->linesize, 0, height,
                  destination, destinationLines);
        emit frameDecoded(image, epoch, m_frame->best_effort_timestamp);
        av_frame_unref(m_frame);
    }
}

void VideoDecoder::release()
{
    if (m_sws) {
        sws_freeContext(m_sws);
        m_sws = nullptr;
    }
    if (m_context) {
        avcodec_free_context(&m_context);
        m_context = nullptr;
    }
}

} // namespace clearphone

