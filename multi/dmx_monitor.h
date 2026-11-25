#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

class DmxMonitor {
public:
    static constexpr int PageSize = 64;
    static constexpr int Pages = 8;
    static constexpr int Missing = 256;

    bool update(bool enabled, int page, int64_t now, const uint8_t* frame, std::size_t count)
    {
        if (!enabled) {
            page_ = -1;
            return false;
        }

        page = std::clamp(page, 0, Pages - 1);
        if (page == page_ && count == count_ && now < next_)
            return false;

        page_ = page;
        count_ = count;
        next_ = now + 500;
        for (int cell = 0; cell < PageSize; ++cell) {
            const auto channel = static_cast<std::size_t>(page * PageSize + cell);
            levels_[cell] = channel < count ? frame[channel] : Missing;
        }
        return true;
    }

    const auto& levels() const { return levels_; }

private:
    std::array<int, PageSize> levels_{};
    int page_ = -1;
    std::size_t count_ = 0;
    int64_t next_ = 0;
};
