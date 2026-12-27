#include "PcMedia.h"
#include "PcTimestamps.h"
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QScopeGuard>
#include <QtEndian>
#include <windows.h>
#include <d3d11.h>
#include <timeapi.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <endpointvolume.h>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/mathematics.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>
}
using Microsoft::WRL::ComPtr;
using namespace std::chrono;
namespace pc {

qint64 counter100ns(qint64 ticks, qint64 frequency) {
    return ticks > 0 && frequency > 0 ? av_rescale(ticks, 10'000'000, frequency) : 0;
}

static qint64 performanceTicks() {
    LARGE_INTEGER counter{};
    QueryPerformanceCounter(&counter);
    return counter.QuadPart;
}

static qint64 performanceFrequency() {
    LARGE_INTEGER frequency{};
    QueryPerformanceFrequency(&frequency);
    return frequency.QuadPart;
}

// The phone always sends 48 kHz signed 16-bit little-endian mono PCM.
// Windows shared endpoints can advertise only stereo floating-point samples.
QByteArray microphonePcm(const QByteArray &mono, const QAudioFormat &output) {
    const int channels = output.channelCount();
    const auto type = output.sampleFormat();
    if (output.sampleRate() != 48000 || (channels != 1 && channels != 2) ||
        (type != QAudioFormat::Int16 && type != QAudioFormat::Float) ||
        mono.isEmpty() || mono.size() > 4096 || mono.size() % 2)
        return {};
    if (type == QAudioFormat::Int16 && channels == 1)
        return mono;
    const int stride = output.bytesPerSample();
    QByteArray pcm(mono.size() / 2 * output.bytesPerFrame(), Qt::Uninitialized);
    char *dst = pcm.data();
    for (int i = 0; i < mono.size(); i += 2) {
        const char *src = mono.constData() + i;
        if (type == QAudioFormat::Float) {
            float sample = qFromLittleEndian<qint16>(src) / 32768.0f;
            memcpy(dst, &sample, sizeof(sample));
        } else {
            memcpy(dst, src, 2);
        }
        if (channels == 2)
            memcpy(dst + stride, dst, stride);
        dst += stride * channels;
    }
    return pcm;
}

bool unlocked() {
    HDESK desk = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
    if (!desk)
        return false;
    wchar_t name[256]{};
    DWORD size;
    bool ok =
        GetUserObjectInformationW(desk, UOI_NAME, name, sizeof(name), &size) && !_wcsicmp(name, L"Default");
    CloseDesktop(desk);
    return ok;
}

static QRect desktopBounds(const DXGI_OUTPUT_DESC &description) {
    const auto &r = description.DesktopCoordinates;
    return {r.left, r.top, r.right - r.left, r.bottom - r.top};
}

QList<Display> displays() {
    QList<Display> result;
    ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))
        return result;
    ComPtr<IDXGIAdapter1> adapter;
    for (int a = 0; SUCCEEDED(factory->EnumAdapters1(a, &adapter)); ++a) {
        ComPtr<IDXGIOutput> output;
        for (int i = 0; SUCCEEDED(adapter->EnumOutputs(i, &output)); ++i) {
            DXGI_OUTPUT_DESC d{};
            if (FAILED(output->GetDesc(&d)) || !d.AttachedToDesktop)
                continue;
            result.append(Display{QString::fromWCharArray(d.DeviceName), desktopBounds(d), a, i});
        }
    }
    return result;
}
QSize Profile::fit(QSize source) const {
    const int edge = qMin(source.width(), source.height());
    if (edge <= 0)
        return {};
    const double ratio =
        std::min({1.0, double(height) / edge, 3840.0 / qMax(source.width(), source.height())});
    return {int(source.width() * ratio) & ~1, int(source.height() * ratio) & ~1};
}

// Convert the duplicated BGRA texture on the capture adapter. Only the
// scaled NV12 surface crosses the PCIe bus on the hardware path.
struct GpuScale {
    ComPtr<ID3D11VideoDevice> video;
    ComPtr<ID3D11VideoContext> context;
    ComPtr<ID3D11VideoProcessorEnumerator> formats;
    ComPtr<ID3D11VideoProcessor> processor;
    ComPtr<ID3D11Texture2D> rgb, yuv;
    ComPtr<ID3D11VideoProcessorInputView> from;
    ComPtr<ID3D11VideoProcessorOutputView> to;
    bool init(ID3D11Device *device, ID3D11DeviceContext *immediate, QSize input, QSize output, int fps) {
        if (FAILED(device->QueryInterface(IID_PPV_ARGS(&video))) ||
            FAILED(immediate->QueryInterface(IID_PPV_ARGS(&context))))
            return false;
        D3D11_VIDEO_PROCESSOR_CONTENT_DESC content{};
        content.InputFrameFormat = D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE;
        content.InputWidth = input.width();
        content.InputHeight = input.height();
        content.OutputWidth = output.width();
        content.OutputHeight = output.height();
        content.InputFrameRate = content.OutputFrameRate = {UINT(fps), 1};
        content.Usage = D3D11_VIDEO_USAGE_PLAYBACK_NORMAL;
        if (FAILED(video->CreateVideoProcessorEnumerator(&content, &formats)) ||
            FAILED(video->CreateVideoProcessor(formats.Get(), 0, &processor)))
            return false;
        D3D11_TEXTURE2D_DESC d{};
        d.Width = input.width();
        d.Height = input.height();
        d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        d.MipLevels = d.ArraySize = d.SampleDesc.Count = 1;
        d.BindFlags = D3D11_BIND_RENDER_TARGET;
        if (FAILED(device->CreateTexture2D(&d, nullptr, &rgb)))
            return false;
        d.Width = output.width();
        d.Height = output.height();
        d.Format = DXGI_FORMAT_NV12;
        if (FAILED(device->CreateTexture2D(&d, nullptr, &yuv)))
            return false;
        D3D11_VIDEO_PROCESSOR_INPUT_VIEW_DESC iv{};
        iv.ViewDimension = D3D11_VPIV_DIMENSION_TEXTURE2D;
        D3D11_VIDEO_PROCESSOR_OUTPUT_VIEW_DESC ov{};
        ov.ViewDimension = D3D11_VPOV_DIMENSION_TEXTURE2D;
        if (FAILED(video->CreateVideoProcessorInputView(rgb.Get(), formats.Get(), &iv, &from)) ||
            FAILED(video->CreateVideoProcessorOutputView(yuv.Get(), formats.Get(), &ov, &to)))
            return false;
        context->VideoProcessorSetStreamAutoProcessingMode(processor.Get(), 0, FALSE);
        context->VideoProcessorSetStreamFrameFormat(processor.Get(), 0, D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE);
        RECT src{0, 0, input.width(), input.height()}, dst{0, 0, output.width(), output.height()};
        context->VideoProcessorSetStreamSourceRect(processor.Get(), 0, TRUE, &src);
        context->VideoProcessorSetStreamDestRect(processor.Get(), 0, TRUE, &dst);
        return true;
    }
    bool scale(ID3D11DeviceContext *immediate, ID3D11Texture2D *source) {
        immediate->CopyResource(rgb.Get(), source);
        D3D11_VIDEO_PROCESSOR_STREAM stream{};
        stream.Enable = TRUE;
        stream.pInputSurface = from.Get();
        return SUCCEEDED(context->VideoProcessorBlt(processor.Get(), to.Get(), 0, 1, &stream));
    }
};
struct Encoder {
    EncoderTimes times;
    AVCodecContext *ctx = nullptr;
    AVFrame *frame = av_frame_alloc();
    AVPacket *packet = av_packet_alloc();
    SwsContext *scale = nullptr;
    ~Encoder() {
        sws_freeContext(scale);
        avcodec_free_context(&ctx);
        av_frame_free(&frame);
        av_packet_free(&packet);
    }
    bool init(QSize source, QSize size, Profile p) {
        if (!frame || !packet)
            return false;
        for (const char *name : {"h264_nvenc", "h264_qsv", "h264_amf"}) {
            auto codec = avcodec_find_encoder_by_name(name);
            if (!codec)
                continue;
            ctx = avcodec_alloc_context3(codec);
            if (!ctx)
                continue;
            ctx->width = size.width();
            ctx->height = size.height();
            ctx->time_base = {1, p.fps};
            ctx->framerate = {p.fps, 1};
            ctx->bit_rate = p.mbps * 1000000;
            ctx->rc_max_rate = ctx->bit_rate;
            ctx->rc_buffer_size = 2 * ctx->bit_rate / p.fps;
            ctx->pix_fmt = AV_PIX_FMT_NV12;
            ctx->gop_size = p.fps;
            ctx->max_b_frames = 0;
            ctx->flags |= AV_CODEC_FLAG_LOW_DELAY;
            if (!strcmp(name, "h264_nvenc")) {
                av_opt_set(ctx->priv_data, "preset", "p2", 0);
                av_opt_set(ctx->priv_data, "tune", "ull", 0);
                av_opt_set(ctx->priv_data, "rc", "cbr", 0);
                av_opt_set(ctx->priv_data, "zerolatency", "1", 0);
                av_opt_set(ctx->priv_data, "delay", "0", 0);
            } else if (!strcmp(name, "h264_amf")) {
                av_opt_set(ctx->priv_data, "usage", "ultralowlatency", 0);
                av_opt_set(ctx->priv_data, "rc", "cbr", 0);
            } else
                av_opt_set(ctx->priv_data, "async_depth", "1", 0);
            if (avcodec_open2(ctx, codec, nullptr) >= 0)
                break;
            avcodec_free_context(&ctx);
        }
        if (!ctx)
            return false;
        frame->format = ctx->pix_fmt;
        frame->width = ctx->width;
        frame->height = ctx->height;
        scale = sws_getContext(source.width(), source.height(), AV_PIX_FMT_BGRA, ctx->width, ctx->height,
                               AV_PIX_FMT_NV12, SWS_FAST_BILINEAR, nullptr, nullptr, nullptr);
        return scale && av_frame_get_buffer(frame, 32) >= 0;
    }
    bool encode(const QImage &image, qint64 captured, const Send &send) {
        if (av_frame_make_writable(frame) < 0)
            return false;
        const uint8_t *planes[] = {image.constBits(), nullptr, nullptr, nullptr};
        int pitch[] = {int(image.bytesPerLine()), 0, 0, 0};
        if (sws_scale(scale, planes, pitch, 0, image.height(), frame->data, frame->linesize) != ctx->height)
            return false;
        return submit(captured, send);
    }
    bool nv12(D3D11_MAPPED_SUBRESOURCE map, qint64 captured, const Send &send) {
        if (av_frame_make_writable(frame) < 0)
            return false;
        auto p = static_cast<const BYTE *>(map.pData);
        for (int plane = 0; plane < 2; ++plane)
            for (int row = 0; row < (ctx->height >> plane); ++row, p += map.RowPitch)
                memcpy(frame->data[plane] + row * frame->linesize[plane], p, ctx->width);
        return submit(captured, send);
    }
    bool submit(qint64 captured, const Send &send) {
        const auto id = times.submit(captured);
        if (!id)
            return false;
        frame->pts = *id;
        if (avcodec_send_frame(ctx, frame) < 0)
            return false;
        for (;;) {
            int rc = avcodec_receive_packet(ctx, packet);
            if (rc == AVERROR(EAGAIN))
                return true;
            if (rc < 0)
                return false;
            const auto stamp = times.take(packet->pts, packet->dts);
            bool ok = stamp && send('V', mediaPayload(*stamp, reinterpret_cast<char *>(packet->data), packet->size));
            av_packet_unref(packet);
            if (!ok)
                return false;
        }
    }
};

void video(std::stop_token stop, Display screen, Profile quality, Send send) {
    auto fail = [&](const char *s) {
        if (!stop.stop_requested())
            send('E', s);
    };
    ComPtr<IDXGIFactory1> factory;
    ComPtr<IDXGIAdapter1> adapter;
    ComPtr<IDXGIOutput> output;
    ComPtr<IDXGIOutput1> extended;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGIOutputDuplication> dup;
    DXGI_OUTPUT_DESC info{};
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) ||
        FAILED(factory->EnumAdapters1(screen.adapter, &adapter)) ||
        FAILED(adapter->EnumOutputs(screen.output, &output)) || FAILED(output->GetDesc(&info)) ||
        !info.AttachedToDesktop || screen.rect != desktopBounds(info) ||
        screen.name != QString::fromWCharArray(info.DeviceName) || FAILED(output.As(&extended)) ||
        FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr,
                                 D3D11_CREATE_DEVICE_VIDEO_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &device,
                                 nullptr, &context)) ||
        FAILED(extended->DuplicateOutput(device.Get(), &dup)))
        return fail("桌面采集不可用");
    DXGI_OUTDUPL_DESC desc{};
    dup->GetDesc(&desc);
    const auto size = quality.fit(screen.rect.size());
    Encoder encoder;
    if (!encoder.init(screen.rect.size(), size, quality))
        return fail("无法启动 H.264 硬件编码");
    QJsonObject config{{"w", size.width()},
                       {"h", size.height()},
                       {"fps", quality.fps},
                       {"rate", quality.mbps},
                       {"encoder", QString::fromLatin1(encoder.ctx->codec->name)}};
    send('C', QJsonDocument(config).toJson(QJsonDocument::Compact));
    GpuScale scaler;
    bool gpu = desc.Rotation <= DXGI_MODE_ROTATION_IDENTITY &&
               scaler.init(device.Get(), context.Get(), screen.rect.size(), size, quality.fps);
    qInfo("PC capture: %s", gpu ? "D3D11 NV12" : "BGRA");
    const bool precision = timeBeginPeriod(1) == TIMERR_NOERROR;
    auto restore = qScopeGuard([&] {
        if (precision)
            timeEndPeriod(1);
    });
    ComPtr<ID3D11Texture2D> staging;
    auto next = steady_clock::now();
    auto period = nanoseconds(1000000000 / quality.fps);
    const auto frequency = performanceFrequency();
    DesktopTime timeline;
    while (!stop.stop_requested()) {
        std::this_thread::sleep_until(next);
        DXGI_OUTDUPL_FRAME_INFO fi{};
        ComPtr<IDXGIResource> resource;
        HRESULT rc = dup->AcquireNextFrame(30, &fi, &resource);
        if (rc == DXGI_ERROR_WAIT_TIMEOUT)
            continue;
        if (FAILED(rc))
            return fail("显示模式已变更，请重新连接");
        const auto captured = timeline.capture(fi.LastPresentTime.QuadPart, fi.LastMouseUpdateTime.QuadPart,
                                               performanceTicks(), frequency);
        next = std::max(next + period, steady_clock::now());
        ComPtr<ID3D11Texture2D> texture;
        if (FAILED(resource.As(&texture)))
            return fail("桌面纹理不可用");
        D3D11_TEXTURE2D_DESC d{};
        if (gpu) {
            texture->GetDesc(&d);
            if (QSize(int(d.Width), int(d.Height)) != screen.rect.size())
                return fail("显示器尺寸已变更");
            if (scaler.scale(context.Get(), texture.Get()))
                texture = scaler.yuv;
            else {
                gpu = false;
                staging.Reset();
            }
        }
        texture->GetDesc(&d);
        if (!staging) {
            d.Usage = D3D11_USAGE_STAGING;
            d.BindFlags = 0;
            d.MiscFlags = 0;
            d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            if (FAILED(device->CreateTexture2D(&d, nullptr, &staging)))
                return fail("无法创建帧缓冲");
        }
        context->CopyResource(staging.Get(), texture.Get());
        dup->ReleaseFrame();
        D3D11_MAPPED_SUBRESOURCE map{};
        if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &map)))
            return fail("无法读取桌面");
        auto unmap = qScopeGuard([&] { context->Unmap(staging.Get(), 0); });
        if (gpu) {
            if (!encoder.nv12(map, captured, send))
                return fail("编码或传输中断");
            continue;
        }
        QImage image(static_cast<const uchar *>(map.pData), d.Width, d.Height, map.RowPitch,
                     QImage::Format_RGB32);
        if (desc.Rotation >= DXGI_MODE_ROTATION_ROTATE90)
            image = image.transformed(QTransform().rotate(90 * (desc.Rotation - 1)));
        if (image.size() != screen.rect.size())
            return fail("显示器尺寸已变更");
        if (!encoder.encode(image, captured, send))
            return fail("编码或传输中断");
    }
}

bool sendPcm(qint64 first100ns, const QByteArray &pcm, quint32 frames, const Send &send, quint32 skip) {
    if (first100ns <= 0 || skip >= frames || (!pcm.isEmpty() && pcm.size() != qint64(frames) * 4))
        return false;
    // first100ns already identifies the first retained sample.
    frames -= skip;
    // Bound a burst from the capture client. Stamp each slice at its own first sample.
    for (quint32 offset = 0; offset < frames;) {
        const auto count = qMin<quint32>(480, frames - offset);
        const char *samples = pcm.isEmpty() ? nullptr : pcm.constData() + qsizetype(skip + offset) * 4;
        if (!send('A', mediaPayload(first100ns + LoopbackTime::span(offset), samples, count * 4)))
            return false;
        offset += count;
    }
    return true;
}

// WASAPI shared mode converts the mix to stereo PCM. Mute only this endpoint,
// and undo our own change on every exit, including an encoder failure.
void audio(std::stop_token stop, bool mute, Send send, LoopbackTime &timeline) {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    auto done = qScopeGuard([&] {
        if (SUCCEEDED(hr))
            CoUninitialize();
    });
    ComPtr<IMMDeviceEnumerator> devices;
    ComPtr<IMMDevice> device;
    ComPtr<IAudioClient> client;
    ComPtr<IAudioCaptureClient> capture;
    ComPtr<IAudioEndpointVolume> volume;
    WAVEFORMATEX fmt{WAVE_FORMAT_PCM, 2, 48000, 192000, 4, 16, 0};
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&devices))) ||
        FAILED(devices->GetDefaultAudioEndpoint(eRender, eConsole, &device)) ||
        FAILED(
            device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void **)client.GetAddressOf())) ||
        FAILED(client->Initialize(AUDCLNT_SHAREMODE_SHARED,
                                  AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                                      AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                                  2000000, 0, &fmt, nullptr)) ||
        FAILED(client->GetService(IID_PPV_ARGS(&capture))) || FAILED(client->Start())) {
        send('E', "无法采集电脑声音");
        return;
    }
    BOOL old = FALSE;
    if (mute && (FAILED(device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr,
                                         (void **)volume.GetAddressOf())) ||
                 FAILED(volume->GetMute(&old)) || (!old && FAILED(volume->SetMute(TRUE, nullptr))))) {
        send('E', "电脑静音失败");
        return;
    }
    auto restore = qScopeGuard([&] {
        client->Stop();
        if (volume && !old)
            volume->SetMute(FALSE, nullptr);
    });
    const auto frequency = performanceFrequency();
    timeline.restart();
    while (!stop.stop_requested()) {
        BYTE *data = nullptr;
        UINT32 n = 0;
        DWORD flags = 0;
        UINT64 first = 0;
        hr = capture->GetBuffer(&data, &n, &flags, nullptr, &first);
        if (hr == AUDCLNT_S_BUFFER_EMPTY) {
            Sleep(3);
            continue;
        }
        if (FAILED(hr)) {
            send('E', "声音设备已更改");
            return;
        }
        const auto read = counter100ns(performanceTicks(), frequency);
        const auto stamp = timeline.capture(first, n, read, flags & AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR,
                                            flags & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY);
        const bool silent = flags & AUDCLNT_BUFFERFLAGS_SILENT;
        const QByteArray pcm = silent || !stamp ? QByteArray() : QByteArray(reinterpret_cast<char *>(data), n * 4);
        if (FAILED(capture->ReleaseBuffer(n))) {
            send('E', "无法释放声音缓冲区");
            return;
        }
        if (!stamp) {
            qWarning("PC audio: dropped an overlapping or untimed capture packet");
            continue;
        }
        if (!sendPcm(stamp, pcm, n, send, timeline.skippedFrames()))
            return;
    }
}
} // namespace pc
