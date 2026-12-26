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
std::optional<QPoint> absoluteMousePoint(QPoint pixel, QRect virtualDesktop) {
    if (!virtualDesktop.isValid() || !virtualDesktop.contains(pixel))
        return {};
    // Send the centre of the target pixel in the 16-bit virtual desktop range.
    auto axis = [](int offset, int extent) { return int((2LL * offset + 1) * 32768 / extent); };
    auto p = pixel - virtualDesktop.topLeft();
    return QPoint(axis(p.x(), virtualDesktop.width()), axis(p.y(), virtualDesktop.height()));
}
namespace {
std::optional<DWORD> integrityLevel(HANDLE process) {
    HANDLE token = nullptr;
    if (!OpenProcessToken(process, TOKEN_QUERY, &token))
        return {};
    alignas(TOKEN_MANDATORY_LABEL) unsigned char buffer[sizeof(TOKEN_MANDATORY_LABEL) + SECURITY_MAX_SID_SIZE]{};
    DWORD size = 0;
    const bool ok = GetTokenInformation(token, TokenIntegrityLevel, buffer, sizeof(buffer), &size);
    CloseHandle(token);
    if (!ok)
        return {};
    const auto sid = reinterpret_cast<const TOKEN_MANDATORY_LABEL *>(buffer)->Label.Sid;
    if (!IsValidSid(sid) || !*GetSidSubAuthorityCount(sid))
        return {};
    return *GetSidSubAuthority(sid, *GetSidSubAuthorityCount(sid) - 1);
}
bool mouse(DWORD flags, long x = 0, long y = 0, DWORD data = 0) {
    INPUT i{};
    i.type = INPUT_MOUSE;
    i.mi = {x, y, data, flags};
    return SendInput(1, &i, sizeof(i)) == 1;
}
bool key(WORD code, bool down, bool unicode = false) {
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
    return SendInput(1, &i, sizeof(i)) == 1;
}
constexpr DWORD downs[] = {MOUSEEVENTF_LEFTDOWN, MOUSEEVENTF_RIGHTDOWN, MOUSEEVENTF_MIDDLEDOWN};
constexpr DWORD ups[] = {MOUSEEVENTF_LEFTUP, MOUSEEVENTF_RIGHTUP, MOUSEEVENTF_MIDDLEUP};
struct WindowsMouse final : MouseOutput {
    bool position(QPoint pixel) override {
        const QRect bounds(GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN),
                           GetSystemMetrics(SM_CXVIRTUALSCREEN), GetSystemMetrics(SM_CYVIRTUALSCREEN));
        const auto p = absoluteMousePoint(pixel, bounds);
        return p && mouse(MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK, p->x(), p->y());
    }
    bool at(QPoint pixel) override {
        POINT p{};
        return GetCursorPos(&p) && p.x == pixel.x() && p.y == pixel.y();
    }
    bool move(int dx, int dy) override { return mouse(MOUSEEVENTF_MOVE, dx, dy); }
    bool button(int index, bool down) override { return mouse(down ? downs[index] : ups[index]); }
    bool wheel(int delta) override { return mouse(MOUSEEVENTF_WHEEL, 0, 0, delta); }
};
WindowsMouse systemMouse;
struct Pad {
    WORD buttons;
    BYTE left, right;
    SHORT lx, ly, rx, ry;
};
} // namespace
bool foregroundHasHigherIntegrity() {
    // Report a confirmed mismatch only. Never send the process ID, window title or token.
    static const auto own = integrityLevel(GetCurrentProcess());
    DWORD pid = 0;
    if (!own || !GetWindowThreadProcessId(GetForegroundWindow(), &pid) || !pid || pid == GetCurrentProcessId())
        return false;
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process)
        return false;
    const auto other = integrityLevel(process);
    CloseHandle(process);
    return other && *other > *own;
}
Input::Input() : Input(systemMouse) {}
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
void Input::releaseButtons() {
    for (int b : buttons.values())
        if (pointer.button(b, false))
            buttons.remove(b);
}
void Input::release() {
    targetButton = -1;
    targetPoint.reset();
    for (int k : keys.values())
        if (key(k, false))
            keys.remove(k);
    releaseButtons();
    report({});
}
bool Input::apply(QJsonObject e, QRect desktop) {
    QString op = e["op"].toString();
    bool down = e["down"].toBool();
    int code = e["k"].toInt(-1);
    if (op == "release") {
        release();
        return buttons.isEmpty();
    } else if (op == "pad")
        report(e);
    else if (op == "key" && code >= 8 && code < 255) {
        if (down) {
            if (key(code, true))
                keys.insert(code);
        } else if (keys.contains(code) && key(code, false))
            keys.remove(code);
    } else if (op == "text") {
        for (auto c : e["text"].toString().left(1024)) {
            key(c.unicode(), true, true);
            key(c.unicode(), false, true);
        }
    } else if (op == "button" && code >= 0 && code < 3) {
        const bool aimed = targetButton == code;
        targetButton = -1;
        if (down) {
            if (buttons.contains(code))
                return true;
            // A touch press must land at its own target. An independent mouse
            // button, relative tap or game binding has no such requirement.
            if (aimed && (!targetPoint || !pointer.at(*targetPoint)))
                return false;
            if (!pointer.button(code, true))
                return false;
            buttons.insert(code);
        } else if (buttons.contains(code)) {
            if (!pointer.button(code, false))
                return false;
            buttons.remove(code);
        }
    } else if (op == "scroll")
        return pointer.wheel(qBound(-1200, code, 1200));
    else if (op == "move") {
        const bool relative = e["relative"].toBool();
        targetButton = relative ? -1 : e["forButton"].toInt(-1);
        targetPoint.reset();
        if (e["x"].isDouble() && e["y"].isDouble()) {
            const double x = e["x"].toDouble(), y = e["y"].toDouble();
            if (relative) {
                if (pointer.move(qRound(qBound(-4096., x, 4096.)), qRound(qBound(-4096., y, 4096.))))
                    return true;
            } else if (desktop.isValid() && x >= 0 && x <= 1 && y >= 0 && y <= 1) {
                const QPoint pixel(desktop.x() + qRound(x * (desktop.width() - 1)),
                                   desktop.y() + qRound(y * (desktop.height() - 1)));
                if (pointer.position(pixel)) {
                    targetPoint = pixel;
                    return true;
                }
            }
        }
        releaseButtons();
        return false;
    }
    return true;
}
} // namespace pc
