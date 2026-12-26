#pragma once

#include <QObject>
#include <QSize>
#include <memory>

class QTcpSocket;

namespace clearphone::native {

class Video final : public QObject {
    Q_OBJECT
public:
    Video(quintptr window, QTcpSocket *stream, bool software, bool hevc);
    ~Video() override;
    void start(bool printFps);
    void refresh();
signals:
    void resetVideo();
    void renderFps(int fps);
    void showWindow(QSize size);
    void frameSize(QSize size, bool hardware);
    void failed(int code);

private:
    struct State;
    std::unique_ptr<State> state;
    void pump();
};

} // namespace clearphone::native
