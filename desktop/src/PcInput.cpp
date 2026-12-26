#include "PcInput.h"
#include <QCoreApplication>
#include <windows.h>
namespace pc {
bool extendedKey(unsigned code, unsigned scan) {
    // Some layouts return keypad scans without E0 for navigation keys.
    // With Num Lock on, Windows then releases Shift while moving the caret.
    return (scan >> 8) == 0xe0 || (code >= VK_PRIOR && code <= VK_DOWN) || code == VK_INSERT ||
           code == VK_DELETE || code == VK_RCONTROL || code == VK_RMENU || code == VK_DIVIDE ||
           code == VK_LWIN || code == VK_RWIN;
}
namespace {
void mouse(DWORD flags, long x = 0, long y = 0, DWORD data = 0) {
    INPUT i{};
    i.type = INPUT_MOUSE;
    i.mi = {x, y, data, flags};
    SendInput(1, &i, sizeof(i));
}
void key(WORD code, bool down, bool unicode = false) {
    INPUT i{};
    i.type = INPUT_KEYBOARD;
    if (unicode) {
        i.ki.wScan = code;
        i.ki.dwFlags = KEYEVENTF_UNICODE;
    } else {
        i.ki.wVk = code;
        auto scan = MapVirtualKeyW(code, MAPVK_VK_TO_VSC_EX);
        i.ki.wScan = scan & 255;
        if (extendedKey(code, scan))
            i.ki.dwFlags = KEYEVENTF_EXTENDEDKEY;
    }
    if (!down)
        i.ki.dwFlags |= KEYEVENTF_KEYUP;
    SendInput(1, &i, sizeof(i));
}
constexpr DWORD downs[] = {MOUSEEVENTF_LEFTDOWN, MOUSEEVENTF_RIGHTDOWN, MOUSEEVENTF_MIDDLEDOWN};
constexpr DWORD ups[] = {MOUSEEVENTF_LEFTUP, MOUSEEVENTF_RIGHTUP, MOUSEEVENTF_MIDDLEUP};
struct Pad {
    WORD buttons;
    BYTE left, right;
    SHORT lx, ly, rx, ry;
};
} // namespace
bool Input::gamepad() {
    if (attached)
        return true;
    if (client)
        return false;
    driver.setFileName(QCoreApplication::applicationDirPath() + "/ViGEmClient.dll");
    if (!driver.load())
        return false;
    for (auto name : {"vigem_alloc", "vigem_connect", "vigem_target_x360_alloc", "vigem_target_add",
                      "vigem_target_x360_update", "vigem_target_remove", "vigem_target_free",
                      "vigem_disconnect", "vigem_free"})
        if (!driver.resolve(name))
            return false;
    client = reinterpret_cast<void *(*)()>(driver.resolve("vigem_alloc"))();
    if (!client ||
        reinterpret_cast<unsigned (*)(void *)>(driver.resolve("vigem_connect"))(client) != 0x20000000)
        return false;
    target = reinterpret_cast<void *(*)()>(driver.resolve("vigem_target_x360_alloc"))();
    attached = target && reinterpret_cast<unsigned (*)(void *, void *)>(driver.resolve("vigem_target_add"))(
                             client, target) == 0x20000000;
    return attached;
}
void Input::report(QJsonObject j) {
    if (!attached)
        return;
    auto axis = [&](const char *k) { return SHORT(qBound(-32767, j[k].toInt(), 32767)); };
    Pad pad{WORD(j["buttons"].toInt()),
            BYTE(j["lt"].toInt()),
            BYTE(j["rt"].toInt()),
            axis("lx"),
            axis("ly"),
            axis("rx"),
            axis("ry")};
    reinterpret_cast<unsigned (*)(void *, void *, Pad)>(driver.resolve("vigem_target_x360_update"))(
        client, target, pad);
}
Input::~Input() {
    release();
    if (attached)
        reinterpret_cast<unsigned (*)(void *, void *)>(driver.resolve("vigem_target_remove"))(client, target);
    if (target)
        reinterpret_cast<void (*)(void *)>(driver.resolve("vigem_target_free"))(target);
    if (client) {
        reinterpret_cast<void (*)(void *)>(driver.resolve("vigem_disconnect"))(client);
        reinterpret_cast<void (*)(void *)>(driver.resolve("vigem_free"))(client);
    }
}
void Input::release() {
    for (int k : keys)
        key(k, false);
    for (int b : buttons)
        mouse(ups[b]);
    keys.clear();
    buttons.clear();
    report({});
}
void Input::apply(QJsonObject e, QRect desktop) {
    QString op = e["op"].toString();
    bool down = e["down"].toBool();
    int code = e["k"].toInt(-1);
    if (op == "release")
        release();
    else if (op == "pad")
        report(e);
    else if (op == "key" && code >= 8 && code < 255) {
        if (down)
            keys.insert(code);
        else if (!keys.remove(code))
            return;
        key(code, down);
    } else if (op == "text") {
        for (auto c : e["text"].toString().left(1024)) {
            key(c.unicode(), true, true);
            key(c.unicode(), false, true);
        }
    } else if (op == "button" && code >= 0 && code < 3) {
        if (down)
            buttons.insert(code);
        else if (!buttons.remove(code))
            return;
        mouse(down ? downs[code] : ups[code]);
    } else if (op == "scroll")
        mouse(MOUSEEVENTF_WHEEL, 0, 0, qBound(-1200, code, 1200));
    else if (op == "move") {
        auto x = e["x"].toDouble(), y = e["y"].toDouble();
        if (e["relative"].toBool())
            mouse(MOUSEEVENTF_MOVE, qRound(qBound(-4096., x, 4096.)), qRound(qBound(-4096., y, 4096.)));
        else if (x >= 0 && x <= 1 && y >= 0 && y <= 1) {
            SetCursorPos(desktop.x() + qRound(x * (desktop.width() - 1)),
                         desktop.y() + qRound(y * (desktop.height() - 1)));
        }
    }
}
} // namespace pc
