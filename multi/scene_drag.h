#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>

class SceneDragInput {
public:
    static constexpr int Columns = 9, Rows = 5;
    static constexpr int NoEvent = -2, Cancelled = -1;

    void begin()
    {
        edge_.store(0);
        end_.store(0);
        const auto point = point_.load();
        const bool inside = interior(point);
        start_.store(inside ? cell(point) + 1 : 0);
        waiting_.store(!inside);
        active_.store(inside);
    }

    void position(int x, int y, uint32_t ms)
    {
        const unsigned point = static_cast<unsigned>(x + y * 128);
        const auto before = point_.exchange(point);
        if (!active_.load()) {
            if (interior(point) && waiting_.exchange(false)) {
                start_.store(cell(point) + 1);
                active_.store(true);
            }
            return;
        }
        if (!point) {
            const auto pending = edge_.exchange(0);
            const unsigned elapsed = (ms - (pending >> 6)) & ClockMask;
            end_.store(pending && elapsed <= 12 ? (pending & 63) + 1 : 1);
            active_.store(false);
        } else if (interior(point)) {
            edge_.store(0);
        } else if (interior(before)) {
            // A reset often arrives as two writes. Preserve the last interior
            // cell only until the second write, or until edge movement resumes.
            edge_.store(((ms & ClockMask) << 6) | (cell(before) + 1));
        } else if (point != before) {
            edge_.store(0);
        }
    }

    int takeStart() { return start_.exchange(0) - 1; }
    int takeEnd() { return static_cast<int>(end_.exchange(0)) - 2; }

    int previewCell() const
    {
        const auto point = point_.load();
        return active_.load() && interior(point) ? cell(point) : -1;
    }

    void cancel()
    {
        active_.store(false);
        waiting_.store(false);
        start_.store(0);
        end_.store(0);
        edge_.store(0);
    }

private:
    static constexpr unsigned ClockMask = (1u << 26) - 1;
    static bool interior(unsigned point)
    {
        const unsigned x = point & 127, y = point >> 7;
        // Leave a small margin at the two reset boundaries, so touching the
        // bottom-left corner cannot commit the preview from the edge.
        return x > 1 && y > 1 && x < 100 && y < 100;
    }

    static int cell(unsigned point)
    {
        const int x = static_cast<int>(point & 127), y = static_cast<int>(point >> 7);
        return std::min(Columns - 1, x * Columns / 100) +
               std::min(Rows - 1, (100 - y) * Rows / 100) * Columns;
    }

    std::atomic<unsigned> point_{0}, edge_{0};
    std::atomic<int> start_{0};
    std::atomic<unsigned> end_{0};
    std::atomic<bool> active_{false}, waiting_{false};
};
