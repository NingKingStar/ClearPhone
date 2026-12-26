#include "DirectKeyboard.h"

#include <QDataStream>
#include <QFileInfo>
#include <QHostAddress>
#include <QRandomGenerator>
#include <QRegularExpression>
#ifdef Q_OS_WIN
#include <windows.h>
#include <commctrl.h>
#endif

namespace clearphone {

#ifdef Q_OS_WIN
// A click can focus the foreign SDL child. Return keyboard input to the
// Qt IME receiver without activating a background or hidden viewer.
static LRESULT CALLBACK keyboardProc(HWND host, UINT msg, WPARAM w, LPARAM l,
                                     UINT_PTR id, DWORD_PTR data)
{
    auto *keyboard = reinterpret_cast<DirectKeyboard *>(id);
    const auto player = reinterpret_cast<HWND>(data);
    if (msg == WM_NCDESTROY)
        RemoveWindowSubclass(host, keyboardProc, id);
    if (msg == WM_KILLFOCUS || msg == WM_PARENTNOTIFY || msg == WM_ACTIVATE) {
        if (msg == WM_KILLFOCUS)
            keyboard->cancel();
        QTimer::singleShot(0, keyboard, [host, player] {
            if (GetForegroundWindow() == host && (!GetFocus() || GetFocus() == player)
                && GetParent(player) == host && IsWindowVisible(player) && !IsIconic(host))
                SetFocus(host);
        });
    }
    return DefSubclassProc(host, msg, w, l);
}

void DirectKeyboard::attach(quintptr window, quintptr player)
{
    m_host = window;
    SetWindowSubclass(reinterpret_cast<HWND>(window), keyboardProc,
                      reinterpret_cast<UINT_PTR>(this), player);
}
#endif

DirectKeyboard::DirectKeyboard(QObject *parent) : QObject(parent)
{
    m_pace.setTimerType(Qt::PreciseTimer);
    m_pace.setSingleShot(true);
    connect(&m_pace, &QTimer::timeout, this, &DirectKeyboard::flush);
    m_deadline.setSingleShot(true);
    connect(&m_deadline, &QTimer::timeout, this, &DirectKeyboard::fail);
    connect(&m_socket, &QTcpSocket::connected, this, [this] {
        m_socket.setSocketOption(QAbstractSocket::LowDelayOption, 1);
        m_state = Selecting;
        const auto target = "host:transport:" + m_serial.toUtf8();
        m_socket.write(QByteArray::number(target.size(), 16).rightJustified(4, '0') + target);
    });
    connect(&m_socket, &QTcpSocket::readyRead, this, &DirectKeyboard::readStatus);
    connect(&m_socket, &QTcpSocket::errorOccurred, this, &DirectKeyboard::fail);
    connect(&m_process, &QProcess::errorOccurred, this, &DirectKeyboard::fail);
    connect(&m_process, &QProcess::finished, this, [this](int code) {
        if (m_state != Starting || code != 0) {
            fail();
            return;
        }
        m_state = Connecting;
        const QString jar = "/data/local/tmp/clearphone-keys-" + m_id + ".jar";
        m_process.setArguments({"-s", m_serial, "shell", "-T", "CLASSPATH=" + jar,
                                "app_process", "/", "com.genymobile.scrcpy.Server", "5.1",
                                "scid=" + m_id, "video=false", "audio=false", "control=true",
                                "tunnel_forward=true", "send_device_meta=false",
                                "clipboard_autosync=false", "power_on=false", "log_level=error"});
        m_process.start();
        QTimer::singleShot(150, this, &DirectKeyboard::connectSocket);
    });
}

DirectKeyboard::~DirectKeyboard()
{
#ifdef Q_OS_WIN
    if (m_host)
        RemoveWindowSubclass(reinterpret_cast<HWND>(m_host), keyboardProc,
                             reinterpret_cast<UINT_PTR>(this));
#endif
    m_socket.disconnect(this);
    m_process.disconnect(this);
    m_socket.abort();
    if (m_process.state() != QProcess::NotRunning && !m_process.waitForFinished(250)) {
        m_process.kill();
        m_process.waitForFinished(500);
    }
}

void DirectKeyboard::start(const QString &adb, const QProcessEnvironment &environment,
                           quint16 port, const QString &serial, const QString &server)
{
    m_port = port;
    m_serial = serial;
    m_id = QString::number(QRandomGenerator::system()->generate() & 0x7fffffff, 16)
               .rightJustified(8, '0');
    m_process.setProgram(adb);
    m_process.setWorkingDirectory(QFileInfo(adb).absolutePath());
    m_process.setProcessEnvironment(environment);
    m_process.setStandardOutputFile(QProcess::nullDevice());
    m_process.setStandardErrorFile(QProcess::nullDevice());
    m_process.setArguments({"-s", serial, "push", server,
                            "/data/local/tmp/clearphone-keys-" + m_id + ".jar"});
    m_deadline.start(8000);
    m_process.start();
}

void DirectKeyboard::connectSocket()
{
    if (m_state == Connecting)
        m_socket.connectToHost(QHostAddress::LocalHost, m_port);
}

// ADB smart socket on ClearPhone's private loopback port. Select the exact
// transport before opening the server socket, without a public port forward.
void DirectKeyboard::readStatus()
{
    while ((m_state == Selecting || m_state == Connecting) && m_socket.bytesAvailable() >= 4) {
        const auto reply = m_socket.read(4);
        if (reply == "FAIL" && m_state == Connecting) {
            // app_process may still be starting.
            m_socket.abort();
            QTimer::singleShot(90, this, &DirectKeyboard::connectSocket);
            return;
        }
        if (reply != "OKAY") {
            fail();
            return;
        }
        if (m_state == Selecting) {
            m_state = Connecting;
            const auto target = "localabstract:scrcpy_" + m_id.toLatin1();
            m_socket.write(QByteArray::number(target.size(), 16).rightJustified(4, '0') + target);
        } else {
            m_state = Waiting;
        }
    }
    if (m_state == Waiting && m_socket.bytesAvailable()) {
        if (m_socket.read(1) != QByteArray(1, '\0')) {
            fail();
            return;
        }
        m_state = Ready;
        m_deadline.stop();
        emit statusChanged();
    }
    if (m_state == Ready)
        m_socket.readAll();
}

void DirectKeyboard::fail()
{
    if (m_state == Failed)
        return;
    m_state = Failed;
    cancel();
    m_deadline.stop();
    m_socket.abort();
    if (m_process.state() != QProcess::NotRunning)
        m_process.kill();
    emit statusChanged();
    emit failed();
}

void DirectKeyboard::cancel()
{
    m_queue.clear();
    m_pace.stop();
}

void DirectKeyboard::enqueue(const QByteArray &message)
{
    if (!ready())
        return;
    if (m_queue.size() >= 512 || m_socket.bytesToWrite() > 1024 * 1024) {
        fail(); // Never silently drop a key pair under sustained backpressure.
        return;
    }
    m_queue.enqueue(message);
    flush();
}

void DirectKeyboard::flush()
{
    if (m_pace.isActive())
        return;
#ifdef Q_OS_WIN
    const auto host = reinterpret_cast<HWND>(m_host);
    if (!host || GetForegroundWindow() != host || GetFocus() != host
        || !IsWindowVisible(host) || IsIconic(host)) {
        cancel();
        return;
    }
#endif
    while (!m_queue.isEmpty() && !m_pace.isActive()) {
        const auto message = m_queue.dequeue();
        if (m_socket.write(message) != message.size()) {
            fail();
            return;
        }
        m_socket.flush();
        // Android dispatches PASTE asynchronously. Keep the next commit
        // from replacing the clipboard before the app consumes this one.
        if (message.front() == 9)
            m_pace.start(100);
    }
}

void DirectKeyboard::text(const QString &text, bool paste)
{
    const auto bytes = text.toUtf8();
    if (bytes.isEmpty() || bytes.size() > 65535)
        return;
    // scrcpy 5.1 injectText maps through Android KeyCharacterMap, which
    // cannot represent Chinese IME commits. SET_CLIPBOARD(paste) can.
    static const QRegularExpression nonAscii(QStringLiteral("[^ -~]"));
    QByteArray message;
    QDataStream out(&message, QIODevice::WriteOnly);
    if (paste || bytes.size() > 300 || text.contains(nonAscii))
        out << quint8(9) << quint64(0) << quint8(1);
    else
        out << quint8(1);
    out << quint32(bytes.size());
    message.append(bytes);
    enqueue(message);
}

void DirectKeyboard::key(int key, int modifiers)
{
    static const QHash<int, int> android{
        {Qt::Key_Backspace, 67}, {Qt::Key_Delete, 112}, {Qt::Key_Return, 66},
        {Qt::Key_Enter, 66}, {Qt::Key_Left, 21}, {Qt::Key_Right, 22},
        {Qt::Key_Up, 19}, {Qt::Key_Down, 20}, {Qt::Key_Home, 122},
        {Qt::Key_End, 123}, {Qt::Key_Tab, 61}, {Qt::Key_Escape, 111}
    };
    int code = android.value(key);
    if ((modifiers & Qt::ControlModifier) && key >= Qt::Key_A && key <= Qt::Key_Z)
        code = 29 + key - Qt::Key_A;
    if (!code)
        return;
    const quint32 meta = (modifiers & Qt::ControlModifier ? 0x1000 : 0)
                       | (modifiers & Qt::ShiftModifier ? 1 : 0);
    QByteArray message;
    QDataStream out(&message, QIODevice::WriteOnly);
    for (int action : {0, 1})
        out << quint8(0) << quint8(action) << quint32(code) << quint32(0) << meta;
    enqueue(message);
}

} // namespace clearphone
