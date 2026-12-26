#pragma once

#include <algorithm>

namespace clearphone {

// Only a round trip to the device can establish congestion. FPS is an
// activity gate, never a signal to reduce the encoder budget.
class DirectRate {
public:
    void reset(int fixed, int initial)
    {
        ceiling = fixed;
        current = std::clamp(initial, fixed / 2, fixed);
        cooldown = current == fixed ? 5 : 30;
        idle();
    }

    void idle() { slow = fast = 0; }

    int sample(int ms, int frames, int cap)
    {
        if (ms < 0 || frames < std::max(20, cap / 3)) {
            idle();
            return 0;
        }
        if (cooldown > 0) {
            --cooldown;
            return 0;
        }
        slow = ms >= 140 ? slow + 1 : 0;
        fast = ms <= 60 ? fast + 1 : 0;
        const int step = ceiling / 4;
        int next = current;
        if (slow >= 4)
            next = std::max(ceiling / 2, current - step);
        else if (fast >= 12)
            next = std::min(ceiling, current + step);
        if (next == current)
            return 0;
        idle();
        cooldown = 30;
        current = next;
        return current;
    }

private:
    int ceiling = 0, current = 0, slow = 0, fast = 0, cooldown = 0;
};

} // namespace clearphone
