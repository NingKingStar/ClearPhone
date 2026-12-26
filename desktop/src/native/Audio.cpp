#include "Audio.h"
#include "Wire.h"
#include <QAudioSink>
#include <QMediaDevices>
#include <QTcpSocket>

extern "C" {
#include <libavcodec/avcodec.h>
}

namespace clearphone::native {

Audio::Audio(QTcpSocket *socket) : stream(socket)
{
    retry.setSingleShot(true);
    retry.setTimerType(Qt::PreciseTimer);
    connect(&retry, &QTimer::timeout, this, &Audio::pump);
}

Audio::~Audio()
{
    if (sink) {
        sink->disconnect(this);
        sink->reset();
    }
    avcodec_free_context(&decoder);
    av_frame_free(&frame);
    av_packet_free(&packet);
}

void Audio::start()
{
    stream->setReadBufferSize(256 * 1024);
    connect(stream, &QTcpSocket::readyRead, this, &Audio::pump);
    connect(stream, &QTcpSocket::disconnected, this, [this] {
        // A transport disconnect closes all three sockets in arbitrary
        // notification order. Let video/control select standby first. An
        // isolated audio EOF is still fatal for the requested PC route.
        QTimer::singleShot(150, this, &Audio::failed);
    });
    pump();
}

bool Audio::open(const QByteArray &config)
{
    const auto *codec = avcodec_find_decoder_by_name("opus");
    if (decoder || !codec || !config.startsWith("OpusHead") || config.size() < 19
        || config[9] != 2)
        return false;
    decoder = avcodec_alloc_context3(codec);
    frame = av_frame_alloc();
    packet = av_packet_alloc();
    if (!decoder || !frame || !packet)
        return false;
    decoder->extradata = static_cast<uint8_t *>(av_mallocz(config.size() + AV_INPUT_BUFFER_PADDING_SIZE));
    if (!decoder->extradata)
        return false;
    decoder->extradata_size = int(config.size());
    memcpy(decoder->extradata, config.data(), config.size());
    if (avcodec_open2(decoder, codec, nullptr) < 0)
        return false;
    output = sink->start();
    return output != nullptr;
}

bool Audio::prepareOutput()
{
    QAudioFormat format;
    format.setChannelCount(2);
    format.setSampleRate(48000);
    format.setSampleFormat(QAudioFormat::Float);
    const auto device = QMediaDevices::defaultAudioOutput();
    if (device.isNull() || !device.isFormatSupported(format)) {
        qWarning("Missing stereo float output");
        return false;
    }
    sink = new QAudioSink(device, format, this);
    sink->setBufferSize(format.bytesForDuration(60000));
    connect(sink, &QAudioSink::stateChanged, this, [this](QtAudio::State state) {
        if (state == QtAudio::StoppedState && sink->error() != QtAudio::NoError)
            emit failed();
    });
    return true;
}

bool Audio::decode()
{
    if (avcodec_send_packet(decoder, packet) < 0)
        return false;
    for (;;) {
        const int result = avcodec_receive_frame(decoder, frame);
        if (result == AVERROR(EAGAIN))
            return true;
        if (result < 0 || frame->format != AV_SAMPLE_FMT_FLTP || frame->ch_layout.nb_channels != 2
            || frame->sample_rate != 48000 || frame->nb_samples > 5760) {
            qWarning("Invalid Opus frame %d fmt %d channels %d rate %d samples %d", result,
                     frame->format, frame->ch_layout.nb_channels, frame->sample_rate, frame->nb_samples);
            return false;
        }
        const auto offset = pcm.size();
        pcm.resize(offset + frame->nb_samples * 8);
        auto *dst = reinterpret_cast<float *>(pcm.data() + offset);
        for (int i = 0; i < frame->nb_samples; ++i) {
            dst[2*i] = reinterpret_cast<float *>(frame->data[0])[i];
            dst[2*i+1] = reinterpret_cast<float *>(frame->data[1])[i];
        }
    }
}

void Audio::flush()
{
    if (pcm.isEmpty())
        return;
    const auto written = output->write(pcm);
    if (written > 0)
        stalled.invalidate();
    else if (!stalled.isValid())
        stalled.start();
    if (written < 0 || (stalled.isValid() && stalled.elapsed() > 500)) {
        qWarning("Output write error");
        emit failed();
        return;
    }
    pcm.remove(0, written);
    if (!pcm.isEmpty())
        retry.start(4);
}

void Audio::pump()
{
    // Apply backpressure at the socket instead of queuing decoded PCM on
    // startup or while WASAPI is catching up after a burst.
    if (retry.isActive())
        return;
    flush();
    if (!pcm.isEmpty())
        return;
    if (!header) {
        if (stream->bytesAvailable() < 4)
            return;
        if (stream->read(4) != "opus")
            return emit failed();
        header = true;
    }
    while (stream->bytesAvailable() >= 12) {
        const auto h = Header::parse(stream->peek(12).constData());
        if (!h.valid() || h.session || h.length > 65536)
            return emit failed();
        if (stream->bytesAvailable() < 12 + h.length)
            return;
        stream->skip(12);
        if (h.config) {
            if (!open(stream->read(h.length))) {
                qWarning("Cannot initialize Opus");
                return emit failed();
            }
        } else {
            if (!packet)
                return emit failed();
            av_packet_unref(packet);
            if (av_new_packet(packet, h.length) < 0
                || stream->read(reinterpret_cast<char *>(packet->data), h.length) != h.length
                || !decode())
                return emit failed();
            flush();
            if (!pcm.isEmpty())
                return;
        }
    }
}

} // namespace clearphone::native
