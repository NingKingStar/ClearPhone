#pragma once
#include <QJsonObject>
#include <QRect>
#include <QSet>
#include <QLibrary>
namespace pc {
bool extendedKey(unsigned code, unsigned scan);
class Input {
  public:
    ~Input();
    void release();
    void apply(QJsonObject event, QRect desktop);
    bool gamepad();

  private:
    QSet<int> keys, buttons;
    QLibrary driver;
    void *client = nullptr, *target = nullptr;
    bool attached = false;
    void report(QJsonObject data);
};
} // namespace pc
