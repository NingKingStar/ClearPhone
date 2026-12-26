#pragma once

#include <QProcess>
#include <QTcpSocket>
#include <QTimer>
#include <QQueue>

class ClearPhoneTests;

namespace clearphone {

// One control-only scrcpy connection per viewer. No second audio/video capture.
class DirectKeyboard : public QObject {
    Q_OBJECT
public:
    explicit DirectKeyboard(QObject *parent);
    ~DirectKeyboard() override;
#ifdef Q_OS_WIN
    void attach(quintptr window, quintptr player);
#endif
    void start(const QString &adb, const QProcessEnvironment &environment, quint16 port,
               const QString &serial, const QString &server);
    void text(const QString &text, bool paste = false);
    void key(int key, int modifiers);
    void cancel();
    bool pending() const { return m_pace.isActive() || !m_queue.isEmpty() || m_socket.bytesToWrite() > 0; }
    bool ready() const { return m_state == Ready; }
    bool hasFailed() const { return m_state == Failed; }

signals:
    void statusChanged();
    void failed();

private:
    friend class ::ClearPhoneTests;
    void connectSocket();
    void readStatus();
    void fail();
    void enqueue(const QByteArray &message);
    void flush();
    enum State { Starting, Selecting, Connecting, Waiting, Ready, Failed };
    State m_state = Starting;
    QProcess m_process;
    QTcpSocket m_socket;
    QTimer m_deadline;
    QTimer m_pace;
    QQueue<QByteArray> m_queue;
    QString m_serial;
    QString m_id;
    quint16 m_port = 0;
    quintptr m_host = 0;
};

} // namespace clearphone
