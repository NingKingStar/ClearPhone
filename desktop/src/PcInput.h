#pragma once
#include <QJsonObject>
#include <QRect>
#include <QSet>
#include <QLibrary>
#include <optional>
namespace pc {
bool extendedKey(unsigned code, unsigned scan);
bool foregroundHasHigherIntegrity();
std::optional<QPoint> absoluteMousePoint(QPoint pixel, QRect virtualDesktop);

struct MouseOutput {
    virtual ~MouseOutput() = default;
    virtual bool position(QPoint pixel) = 0;
    virtual bool at(QPoint pixel) = 0;
    virtual bool move(int dx, int dy) = 0;
    virtual bool button(int index, bool down) = 0;
    virtual bool wheel(int delta) = 0;
};
class Input {
  public:
    Input();
    explicit Input(MouseOutput &output) : pointer(output) {}
    ~Input();
    void release();
    bool apply(QJsonObject event, QRect desktop);
    bool gamepad();

  private:
    MouseOutput &pointer;
    int targetButton = -1;
    std::optional<QPoint> targetPoint;
    void releaseButtons();
    QSet<int> keys, buttons;
    QLibrary driver;
    void *client = nullptr, *target = nullptr;
    bool attached = false;
    void report(QJsonObject data);
};
} // namespace pc
