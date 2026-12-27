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
    bool software, hevc;
    bool skipped = false, awaitingKey = false;
    quint64 resetId = 0;
    QElapsedTimer sincePresent;
    bool delayed = false, packetReady = false;

    bool visible() const
    {
        return IsWindowVisible(window) && !IsIconic(GetAncestor(window, GA_ROOT));
    }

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
        const auto *codec = avcodec_find_decoder(hevc ? AV_CODEC_ID_HEVC : AV_CODEC_ID_H264);
        if (!codec || !(decoder = avcodec_alloc_context3(codec)))
            return false;
        decoder->flags |= AV_CODEC_FLAG_LOW_DELAY;
        decoder->max_pixels = 8192LL * 8192;
        // Slice workers do not introduce the buffered frames of frame threading.
        decoder->thread_type = FF_THREAD_SLICE;
        decoder->thread_count = software && hevc ? 4 : 1;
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
            // Keep the last good surface through rotation / encoder reset.
            dirty = false;
            return open();
        }
        if (!decoder || config.size() + h.length > Header::MaxPacket)
            return false;
        if (h.config) {
            config.append(stream->read(h.length));
            return true;
        }
        if (!h.key && (skipped || (!reported.isEmpty() && !visible()))) {
            // Drain the socket even while minimized. No compressed backlog,
            // no dependent frames sent to a decoder with missing references.
            skipped = true;
            return stream->skip(h.length) == h.length;
        }
        if (h.key) {
            if (skipped)
                avcodec_flush_buffers(decoder);
            skipped = awaitingKey = false;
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
        packetReady = true;
        return true;
    }

    bool completeFrameWaiting() const
    {
        if (stream->bytesAvailable() < 12)
            return false;
        const auto next = Header::parse(stream->peek(12).constData());
        return next.valid() && !next.session && !next.config
            && stream->bytesAvailable() >= 12 + next.length;
    }

    bool decodePacket()
    {
        packetReady = false;
        if (decode())
            return true;
        // Only retry a self-contained access unit. A broken reference chain
        // needs a new server session, handled by the parent.
        if (!software && (packet->flags & AV_PKT_FLAG_KEY)) {
            software = true;
            return open() && decode();
        }
        return false;
    }
};

Video::Video(quintptr window, QTcpSocket *stream, bool software, bool hevc)
    : state(new State{reinterpret_cast<HWND>(window), stream, software, hevc})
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
        if (s.stream->read(4) != (s.hevc ? "h265" : "h264"))
            return fail();
        s.header = true;
    }
    // Drain a bounded burst without building a second presentation queue.
    int budget = 4;
    while (budget > 0 && (s.packetReady || s.stream->bytesAvailable() >= 12)) {
        if (!s.packetReady) {
            const auto h = Header::parse(s.stream->peek(12).constData());
            if (!h.valid())
                return fail();
            if (s.stream->bytesAvailable() < 12 + h.length)
                break;
            s.stream->skip(12);
            if (!s.readPacket(h))
                return fail();
        }
        --budget;
        if (!s.packetReady)
            continue;
        // A partial TCP header or payload after a pair is not a backlog.
        // Keep one compressed packet in the existing AVPacket until the
        // pending surface can be drawn. Coalesce when another frame is ready.
        if (s.dirty && !s.reported.isEmpty() && !s.completeFrameWaiting()) {
            refresh();
            if (s.stopped)
                return;
            if (s.dirty && s.delayed && s.visible())
                return;
        }
        if (!s.decodePacket())
            return fail();
    }
    if (s.dirty || (s.skipped && !s.awaitingKey && s.visible()))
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
    if (!s.visible()
        || !GetClientRect(s.window, &rect) || !rect.right || !rect.bottom) {
        // Do not let the host persist a profile or turn off the panel until
        // the first real draw and Present have succeeded.
        if (!s.requestedWindow) {
            s.requestedWindow = true;
            emit showWindow(size);
        }
        return;
    }
    if (s.skipped && !s.awaitingKey) {
        s.awaitingKey = true;
        emit resetVideo();
        QTimer::singleShot(3000, this, [this, id = ++s.resetId] {
            if (id != state->resetId)
                return;
            if (state->awaitingKey && state->visible() && !state->stopped) {
                state->stopped = true;
                emit failed(3);
            } else {
                state->awaitingKey = false;
            }
        });
    }
    const QSize area(rect.right, rect.bottom);
    if (viewport(area, size).isEmpty())
        return;
    // A held packet can be the last one in the stream. Resume without
    // relying on another socket notification.
    if (s.dirty && area == s.displayed && s.sincePresent.isValid()) {
        const int wait = 5 - int(s.sincePresent.elapsed());
        if (wait > 0) {
            if (!s.delayed) {
                s.delayed = true;
                QTimer::singleShot(wait, Qt::PreciseTimer, this, [this] {
                    state->delayed = false;
                    if (state->packetReady)
                        pump();
                    else
                        refresh();
                });
            }
            return;
        }
    }
    if (!s.dirty && area == s.displayed)
        return;
    s.sincePresent.start(); // Measure start-to-start; drawing itself uses part of the interval.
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
