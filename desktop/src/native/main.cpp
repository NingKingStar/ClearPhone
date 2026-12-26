#include "Audio.h"
#include "Video.h"
#include "Wire.h"

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QNetworkProxy>
#include <QProcess>
#include <QRandomGenerator>
#include <QTcpSocket>
#include <QThread>
#include <utility>
#include <windows.h>
#include <windowsx.h>

using namespace clearphone::native;

namespace {

void logLine(QByteArray line)
{
    line.append('\n');
    DWORD written;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), line.constData(), DWORD(line.size()), &written, nullptr);
}

QString option(const QStringList &args, const QString &prefix)
{
    for (const auto &arg : args)
        if (arg.startsWith(prefix))
            return arg.mid(prefix.size());
    return {};
}

// Use the controller's private ADB smart socket; no adb forward listeners.
// Each channel selects the exact same serial and random server instance.
bool request(QTcpSocket &s, const QByteArray &name)
{
    const auto message = QByteArray::number(name.size(), 16).rightJustified(4, '0') + name;
    if (s.write(message) != message.size())
        return false;
    while (s.bytesAvailable() < 4)
        if (!s.waitForReadyRead(1500))
            return false;
    return s.read(4) == "OKAY";
}

bool channel(QTcpSocket &s, quint16 port, const QString &serial, const QString &id, bool first)
{
    s.setProxy(QNetworkProxy::NoProxy);
    QDeadlineTimer deadline(first ? 4000 : 1000);
    do {
        s.connectToHost(QHostAddress::LocalHost, port);
        if (!s.waitForConnected(1000))
            return false;
        s.setSocketOption(QAbstractSocket::LowDelayOption, 1);
        if (!request(s, "host:transport:" + serial.toUtf8()))
            return false;
        if (request(s, "localabstract:scrcpy_" + id.toLatin1())) {
            if (!first)
                return true;
            if (s.bytesAvailable() || s.waitForReadyRead(1000))
                return s.read(1) == QByteArray(1, '\0');
        }
        s.abort();
        QThread::msleep(70);
    } while (!deadline.hasExpired());
    return false;
}

struct Window {
    QTcpSocket control;
    QSize frame;
    bool dragging = false;
    bool ctrl = false, shift = false;
    Video *video = nullptr;

    QSize client;
    QByteArray pendingMove;

    void flushMove()
    {
        if (!pendingMove.isEmpty()) {
            const auto last = std::exchange(pendingMove, QByteArray());
            send(last);
        }
    }

    void send(const QByteArray &data)
    {
        flushMove();
        if (data.isEmpty())
            return;
        if (control.bytesToWrite() > 65536 || control.write(data) != data.size())
            QCoreApplication::exit(2);
        else
            control.flush();
    }

    LRESULT dispatch(HWND hwnd, UINT msg, WPARAM w, LPARAM l)
    {
        auto pointer = [&](int action, int wheel = 0) {
            if (client.isEmpty())
                return false;
            POINT point{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            if (wheel)
                ScreenToClient(hwnd, &point);
            auto bytes = pointerMessage(frame, client, {point.x, point.y},
                                        action, wheel, msg == WM_MOUSEHWHEEL);
            // Only supersede unsent motion when the socket is backed up.
            // All boundaries (including capture loss) flush the last move.
            if (action == 2 && control.bytesToWrite() >= 256)
                pendingMove = bytes;
            else
                send(bytes);
            return !bytes.isEmpty();
        };
        switch (msg) {
        case WM_CLOSE:
            QCoreApplication::quit();
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_SIZE:
            if (LOWORD(l) && HIWORD(l))
                client = QSize(LOWORD(l), HIWORD(l));
            [[fallthrough]];
        case WM_SHOWWINDOW:
            if (msg == WM_SHOWWINDOW && !w && dragging)
                SendMessageW(hwnd, WM_CANCELMODE, 0, 0);
            [[fallthrough]];
        case WM_APP + 71:
            if (video)
                QMetaObject::invokeMethod(video, &Video::refresh, Qt::QueuedConnection);
            break;
        case WM_WINDOWPOSCHANGED:
            if (video && (reinterpret_cast<WINDOWPOS *>(l)->flags & SWP_SHOWWINDOW))
                QMetaObject::invokeMethod(video, &Video::refresh, Qt::QueuedConnection);
            break;
        case WM_LBUTTONDOWN:
            if (pointer(0)) {
                dragging = true;
                SetCapture(hwnd);
            }
            return 0;
        case WM_MOUSEMOVE:
            if (dragging)
                pointer(2);
            return 0;
        case WM_LBUTTONUP:
        case WM_CANCELMODE:
        case WM_CAPTURECHANGED:
            if (dragging) {
                dragging = false;
                if (msg != WM_LBUTTONUP) {
                    POINT pt{};
                    GetCursorPos(&pt);
                    ScreenToClient(hwnd, &pt);
                    l = MAKELPARAM(pt.x, pt.y);
                }
                pointer(1);
                if (GetCapture() == hwnd)
                    ReleaseCapture();
            }
            return 0;
        case WM_MOUSEWHEEL:
        case WM_MOUSEHWHEEL:
            pointer(0, GET_WHEEL_DELTA_WPARAM(w));
            return 0;
        case WM_RBUTTONDOWN:
        case WM_RBUTTONUP:
            send(QByteArray(1, char(4)) + char(msg == WM_RBUTTONUP));
            return 0;
        case WM_MBUTTONDOWN:
        case WM_MBUTTONUP: {
            QByteArray key;
            QDataStream stream(&key, QIODevice::WriteOnly);
            stream << quint8(0) << quint8(msg == WM_MBUTTONUP) << quint32(3) << quint32(0) << quint32(0);
            send(key);
            return 0;
        }
        // Same targeted panel shortcuts as DirectController sends to SDL.
        case WM_KEYDOWN:
        case WM_KEYUP:
            if (w == VK_CONTROL)
                ctrl = msg == WM_KEYDOWN;
            if (w == VK_SHIFT)
                shift = msg == WM_KEYDOWN;
            if (ctrl && w == 'O' && msg == WM_KEYDOWN)
                send(QByteArray(1, char(10)) + char(shift));
            return 0;
        }
        return DefWindowProcW(hwnd, msg, w, l);
    }

    static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l)
    {
        if (msg == WM_NCCREATE)
            SetWindowLongPtrW(hwnd, GWLP_USERDATA,
                LONG_PTR(reinterpret_cast<CREATESTRUCTW *>(l)->lpCreateParams));
        auto *self = reinterpret_cast<Window *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        return self ? self->dispatch(hwnd, msg, w, l) : DefWindowProcW(hwnd, msg, w, l);
    }
};

} // namespace

int main(int argc, char **argv)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    const auto serial = args.value(2);
    const auto adb = qEnvironmentVariable("ADB");
    const auto jar = qEnvironmentVariable("SCRCPY_SERVER_PATH");
    const quint16 port = qEnvironmentVariable("ADB_SERVER_SOCKET").section(':', -1).toUShort();
    const auto id = QString::number(QRandomGenerator::system()->generate() & 0x7fffffff, 16)
                        .rightJustified(8, '0');
    const auto remote = "/data/local/tmp/clearphone-video-" + id + ".jar";
    const int fps = option(args, "--max-fps=").toInt();
    const int size = option(args, "--max-size=").toInt();
    const auto rateOption = option(args, "--video-bit-rate=");
    const int bitRate = rateOption.isEmpty() ? 8000000 : rateOption.toInt();
    const bool hevc = args.contains("--video-codec=h265");
    const bool audio = args.contains("--require-audio");
    if (!port || args.value(1) != "-s" || serial.isEmpty() || adb.isEmpty() || jar.isEmpty()
        || fps <= 0 || fps > 120 || size < 0 || size > 16384 || bitRate <= 0)
        return 3;

    QTcpSocket sound;
    Audio playback(&sound);
    if (audio && !playback.prepareOutput()) {
        logLine("Audio failed");
        return 4;
    }
    QProcess server;
    server.setStandardOutputFile(QProcess::nullDevice());
    server.setStandardErrorFile(QProcess::nullDevice());
    server.start(adb, {"-s", serial, "push", jar, remote});
    if (!server.waitForFinished(4000) || server.exitCode() != 0)
        return 3;
    server.start(adb, {"-s", serial, "shell", "-T", "CLASSPATH=" + remote, "app_process",
                       "/", "com.genymobile.scrcpy.Server", "5.1", "scid=" + id,
                       "tunnel_forward=true", "send_device_meta=false", hevc ? "video_codec=h265" : "video_codec=h264",
                       "audio_source=output", "audio_codec=opus", audio ? "audio=true" : "audio=false",
                       "control=true", "clipboard_autosync=false", "downsize_on_error=false",
                       "power_on=false", "max_fps=" + QString::number(fps),
                       "video_bit_rate=" + QString::number(bitRate),
                       "max_size=" + QString::number(size),
                       args.contains("--stay-awake") ? "stay_awake=true" : "stay_awake=false"});
    Window window;
    auto stream = std::make_unique<QTcpSocket>();
    if (!server.waitForStarted(1500) || !channel(*stream, port, serial, id, true)
        || (audio && !channel(sound, port, serial, id, false))
        || !channel(window.control, port, serial, id, false))
        return 3;

    WNDCLASSW cls{};
    cls.lpfnWndProc = Window::proc;
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    cls.lpszClassName = L"ClearPhoneNativeVideo";
    if (!RegisterClassW(&cls))
        return 3;
    const auto title = option(args, "--window-title=").toStdWString();
    const auto hwnd = CreateWindowExW(0, cls.lpszClassName, title.c_str(), WS_POPUP,
        40, 40, 360, 800, nullptr, nullptr, cls.hInstance, &window);
    if (!hwnd)
        return 3;
    QThread worker;
    auto *video = new Video(quintptr(hwnd), stream.release(), args.contains("--hwdec=disabled"), hevc);
    window.video = video;
    QObject::connect(&window.control, &QTcpSocket::bytesWritten, &app, [&] {
        if (window.control.bytesToWrite() < 256)
            window.flushMove();
    });
    QObject::connect(video, &Video::resetVideo, &app, [&] {
        window.send(QByteArray(1, char(17))); // scrcpy 5.1 TYPE_RESET_VIDEO
    });
    video->moveToThread(&worker);
    QObject::connect(&worker, &QThread::started, video, [video, printFps = args.contains("--print-fps")] {
        video->start(printFps);
    });
    QObject::connect(video, &Video::renderFps, &app, [](int fps) {
        logLine("INFO: " + QByteArray::number(fps) + " fps");
    });
    QObject::connect(&worker, &QThread::finished, video, &QObject::deleteLater);
    QObject::connect(video, &Video::failed, &app, [](int code) { QCoreApplication::exit(code); });
    QObject::connect(video, &Video::showWindow, &app, [&](QSize frame) {
        const auto initial = frame.scaled(1200, 800, Qt::KeepAspectRatio);
        SetWindowPos(hwnd, nullptr, 0, 0, initial.width(), initial.height(),
                     SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOMOVE | SWP_SHOWWINDOW);
        QMetaObject::invokeMethod(video, &Video::refresh, Qt::QueuedConnection);
    });
    QObject::connect(video, &Video::frameSize, &app, [&](QSize frame, bool hardware) {
        if (window.frame.isEmpty())
            logLine(hardware ? "Video decoding: d3d11va" : "Video decoding: software");
        window.frame = frame;
        logLine("Texture: " + QByteArray::number(frame.width()) + "x" + QByteArray::number(frame.height()));
    });
    QObject::connect(&window.control, &QTcpSocket::readyRead, &app, [&] { window.control.readAll(); });
    QObject::connect(&window.control, &QTcpSocket::disconnected, &app, [] { QCoreApplication::exit(2); });
    QObject::connect(&server, &QProcess::finished, &app, [] { QCoreApplication::exit(2); });
    if (audio) {
        QObject::connect(&playback, &Audio::failed, &app, [] {
            logLine("Audio failed");
            QCoreApplication::exit(4);
        });
        QTimer::singleShot(0, &playback, &Audio::start);
    }
    worker.start();
    const int result = app.exec();
    window.video = nullptr;
    worker.requestInterruption();
    worker.quit();
    // DXGI may synchronously message the HWND during Present or teardown.
    while (!worker.wait(10)) {
        MSG msg;
        PeekMessageW(&msg, nullptr, 0, 0, PM_NOREMOVE);
    }
    DestroyWindow(hwnd);
    window.control.abort();
    sound.disconnect(&playback);
    sound.abort();
    if (server.state() != QProcess::NotRunning && !server.waitForFinished(200)) {
        server.kill();
        server.waitForFinished(500);
    }
    return result;
}
