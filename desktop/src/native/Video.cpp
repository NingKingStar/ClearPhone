#include "Video.h"
#include "Renderer.h"
#include "Wire.h"
#include <QElapsedTimer>
#include <QTcpSocket>
#include <QThread>
#include <QTimer>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/hwcontext_d3d11va.h>
}

namespace clearphone::native {

static AVPixelFormat chooseFormat(AVCodecContext *ctx, const AVPixelFormat *formats)
{
    for (auto f = formats; *f != AV_PIX_FMT_NONE; ++f)
        if (ctx->hw_device_ctx && *f == AV_PIX_FMT_D3D11)
            return *f;
    for (auto f = formats; *f != AV_PIX_FMT_NONE; ++f)
        if (*f == AV_PIX_FMT_YUV420P || *f == AV_PIX_FMT_YUVJ420P)
            return *f;
    return AV_PIX_FMT_NONE;
}

struct Video::State {
    HWND window;
    QTcpSocket *stream;
    bool software;
    Renderer renderer;
    AVCodecContext *decoder = nullptr;
    AVFrame *frame = av_frame_alloc();
    AVFrame *latest = av_frame_alloc();
    AVPacket *packet = av_packet_alloc();
    QByteArray config;
    QSize reported, displayed;
    bool header = false, dirty = false, pending = false, stopped = false;
    bool requestedWindow = false;
    int rendered = -1;

    ~State()
    {
        av_packet_free(&packet);
        av_frame_free(&frame);
        av_frame_free(&latest);
        avcodec_free_context(&decoder);
    }

    bool open()
    {
        avcodec_free_context(&decoder);
        const auto *codec = avcodec_find_decoder(AV_CODEC_ID_H264);
        if (!codec || !(decoder = avcodec_alloc_context3(codec)))
            return false;
        decoder->flags |= AV_CODEC_FLAG_LOW_DELAY;
        decoder->max_pixels = 8192LL * 8192;
        decoder->thread_count = 1;
        decoder->get_format = chooseFormat;
        if (!software) {
            auto *ref = av_hwdevice_ctx_alloc(AV_HWDEVICE_TYPE_D3D11VA);
            if (ref) {
                auto *ctx = reinterpret_cast<AVHWDeviceContext *>(ref->data);
                auto *hw = static_cast<AVD3D11VADeviceContext *>(ctx->hwctx);
                hw->device = renderer.device();
                hw->device->AddRef();
                if (av_hwdevice_ctx_init(ref) >= 0)
                    decoder->hw_device_ctx = ref;
                else
                    av_buffer_unref(&ref);
            }
            if (!decoder->hw_device_ctx)
                software = true;
        }
        if (avcodec_open2(decoder, codec, nullptr) >= 0)
            return true;
        if (software)
            return false;
        software = true;
        return open();
    }

    bool decode()
    {
        if (avcodec_send_packet(decoder, packet) < 0)
            return false;
        for (;;) {
            const int result = avcodec_receive_frame(decoder, frame);
            if (result == AVERROR(EAGAIN))
                return true;
            if (result < 0)
                return false;
            av_frame_unref(latest);
            av_frame_move_ref(latest, frame);
            dirty = true;
        }
    }

    bool readPacket(const Header &h)
    {
        if (!h.valid())
            return false;
        if (h.session) {
            config.clear();
            av_frame_unref(latest);
            dirty = false;
            return open();
        }
        if (!decoder || config.size() + h.length > Header::MaxPacket)
            return false;
        if (h.config) {
            config.append(stream->read(h.length));
            return true;
        }
        av_packet_unref(packet);
        if (av_new_packet(packet, int(config.size()) + h.length) < 0)
            return false;
        if (!config.isEmpty())
            memcpy(packet->data, config.constData(), config.size());
        if (stream->read(reinterpret_cast<char *>(packet->data) + config.size(), h.length)
            != h.length)
            return false;
        config.clear();
        packet->pts = packet->dts = h.pts;
        if (h.key)
            packet->flags |= AV_PKT_FLAG_KEY;
        if (decode())
            return true;
        // Only retry a self-contained access unit. A broken reference chain
        // needs a new server session, handled by the parent.
        if (!software && h.key) {
            software = true;
            return open() && decode();
        }
        return false;
    }
};

Video::Video(quintptr window, QTcpSocket *stream, bool software)
    : state(new State{reinterpret_cast<HWND>(window), stream, software})
{
    stream->setParent(this);
    stream->setReadBufferSize(Header::MaxPacket + 12);
}

Video::~Video() = default;

void Video::start(bool printFps)
{
    auto &s = *state;
    if (!s.frame || !s.latest || !s.packet || !s.renderer.initialize(s.window)) {
        emit failed(3);
        return;
    }
    connect(s.stream, &QTcpSocket::readyRead, this, &Video::pump);
    connect(s.stream, &QTcpSocket::disconnected, this, [this] { emit failed(2); });
    if (s.stream->state() != QAbstractSocket::ConnectedState) {
        emit failed(2);
        return;
    }
    if (printFps) {
        s.rendered = 0;
        auto *timer = new QTimer(this);
        timer->setTimerType(Qt::PreciseTimer);
        QElapsedTimer elapsed;
        elapsed.start();
        connect(timer, &QTimer::timeout, this, [this, elapsed]() mutable {
            const auto ms = elapsed.restart();
            if (ms > 0)
                emit renderFps(qRound(state->rendered * 1000.0 / ms));
            state->rendered = 0;
        });
        timer->start(1000);
    }
    pump();
}

void Video::pump()
{
    auto &s = *state;
    if (s.pending || s.stopped || QThread::currentThread()->isInterruptionRequested())
        return;
    auto fail = [&] {
        s.stopped = true;
        emit failed(3);
    };
    if (!s.header) {
        if (s.stream->bytesAvailable() < 4)
            return;
        if (s.stream->read(4) != "h264")
            return fail();
        s.header = true;
    }
    // Never queue a GUI event per frame. Drain a bounded burst, preserving
    // inter-frame decoder state and presenting only its newest output.
    int budget = 4;
    while (s.stream->bytesAvailable() >= 12 && budget > 0) {
        const auto h = Header::parse(s.stream->peek(12).constData());
        if (!h.valid())
            return fail();
        if (s.stream->bytesAvailable() < 12 + h.length)
            break;
        s.stream->skip(12);
        if (!s.readPacket(h))
            return fail();
        --budget;
    }
    if (s.dirty)
        refresh();
    if (!budget && s.stream->bytesAvailable() >= 12) {
        s.pending = true;
        QTimer::singleShot(0, this, [this] {
            state->pending = false;
            pump();
        });
    }
}

void Video::refresh()
{
    auto &s = *state;
    if (s.stopped || !s.latest->width)
        return;
    const QSize size(s.latest->width, s.latest->height);
    RECT rect{};
    if (!IsWindowVisible(s.window) || IsIconic(GetAncestor(s.window, GA_ROOT))
        || !GetClientRect(s.window, &rect) || !rect.right || !rect.bottom) {
        // Do not let the host persist a profile or turn off the panel until
        // the first real draw and Present have succeeded.
        if (!s.requestedWindow) {
            s.requestedWindow = true;
            emit showWindow(size);
        }
        return;
    }
    const QSize area(rect.right, rect.bottom);
    if (!s.dirty && area == s.displayed)
        return;
    if (!s.renderer.draw(*s.latest, area, s.dirty)) {
        s.stopped = true;
        emit failed(3);
        return;
    }
    if (s.dirty && s.rendered >= 0) // Exclude resize-only redraws.
        ++s.rendered;
    s.dirty = false;
    s.displayed = area;
    if (size != s.reported) {
        s.reported = size;
        emit frameSize(size, s.latest->format == AV_PIX_FMT_D3D11);
    }
}

} // namespace clearphone::native
