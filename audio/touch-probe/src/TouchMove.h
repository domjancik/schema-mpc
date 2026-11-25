#pragma once

#include <cstdlib>

// A press arms a local preview. Coordinates never commit a move.
struct TouchMove {
    bool armed = false;
    int target = 0;
    int placed = 0;

    void arm() { armed = true; target = 0; }
    void cancel() { armed = false; target = 0; }
    void reset() { cancel(); placed = 0; }

    void aim(int x, int y)
    {
        if (!armed) return;
        constexpr int centers[] = {19, 50, 81};
        if (y < 30 || y > 70) { target = 0; return; }
        if (target && std::abs(x - centers[target - 1]) <= 9) return;
        target = 0;
        for (int i = 0; i < 3; ++i) {
            if (std::abs(x - centers[i]) <= 6) {
                target = i + 1;
                break;
            }
        }
    }

    bool place()
    {
        if (!armed || !target) return false;
        placed = target;
        cancel();
        return true;
    }
};
