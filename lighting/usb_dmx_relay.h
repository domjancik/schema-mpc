#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <array>

class DmxLease
{
public:
    bool receive(const unsigned char* data, std::size_t size, unsigned universe, int64_t now)
    {
        constexpr unsigned char header[]{'A','r','t','-','N','e','t',0,0,0x50,0,14};
        if ((size != 20 && size != 530) || std::memcmp(data, header, sizeof(header)) != 0
            || !data[12] || data[13] || data[14] != (universe & 255)
            || data[15] != (universe >> 8))
            return false;
        if (size == 20) {
            if (data[16] || data[17] != 2 || data[19])
                return false;
            frame_.fill(0);
            frame_[0] = data[18];
        } else {
            if (data[16] != 2 || data[17] != 0)
                return false;
            std::memcpy(frame_.data(), data + 18, frame_.size());
        }
        expires_ = now + 250;
        return true;
    }

    const std::array<unsigned char, 512>& frame(int64_t now) const
    {
        static constexpr std::array<unsigned char, 512> dark{};
        return now < expires_ ? frame_ : dark;
    }
    unsigned char level(int64_t now) const { return frame(now)[0]; }
    void clear() { expires_ = 0; }

private:
    std::array<unsigned char, 512> frame_{};
    int64_t expires_ = 0;
};
