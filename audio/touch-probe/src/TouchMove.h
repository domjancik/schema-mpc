#pragma once

#include <cstdint>
#include <cstdlib>

struct TouchMove {
    bool armed = false;
    int target = 0;
    int placed = 0;

    bool dragging = false;
    int x = 50, y = 83;
    static constexpr int Columns = 17, Rows = 9;
    static constexpr int Centers[] = {50, 19, 50, 81};

    void arm() { armed = true; target = 0; }
    void cancel() {
        armed = dragging = false;
        target = releaseTarget_ = 0;
        x = Centers[placed];
        y = placed ? 50 : 83;
    }
    void reset() { placed = 0; cancel(); }

    int cardCell() const {
        return ((100 - y) * (Rows - 1) + 50) / 100 * Columns + (x * (Columns - 1) + 50) / 100;
    }

    void beginDrag(int px, int py) {
        if (dragging) cancel();
        if (std::abs(px - Centers[placed]) > 9 || std::abs(py - (placed ? 50 : 83)) > 15) return;
        arm();
        dragging = true;
        x = px;
        y = py;
    }

    void dragTo(int px, int py, int64_t now) {
        if (!dragging) { aim(px, py); return; }
        if (px == 0 && py == 0) {
            // A single edge zero is a valid coordinate. The host writes both
            // resets in quick succession when the XY gesture ends.
            target = now - edgeAt_ <= 12 ? releaseTarget_ : 0;
            if (!place()) cancel();
            return;
        }
        if ((px == 0 || py == 0) && x > 0 && y > 0) {
            edgeAt_ = now;
            releaseTarget_ = target;
        } else if (px > 0 && py > 0) {
            releaseTarget_ = 0;
        }
        x = px;
        y = py;
        aim(px, py);
    }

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

private:
    int releaseTarget_ = 0;
    int64_t edgeAt_ = 0;
};
