#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>

namespace recorder {

enum class Command : uint8_t { Status, Start, Stop, Mark, Screen, Camera };
constexpr std::size_t HeaderBytes = 8;
constexpr std::size_t PreviewPixels = 12 * 8;
constexpr std::size_t RequestBytes = HeaderBytes + 16;
constexpr std::size_t MaxResponse = 512;

using Token = std::array<uint8_t, 16>;

inline bool parseToken(std::string_view text, Token& token)
{
    if (text.size() != token.size() * 2)
        return false;
    const auto nibble = [](char ch) {
        if (ch >= '0' && ch <= '9') return ch - '0';
        if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
        if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
        return -1;
    };
    Token parsed{};
    for (std::size_t i = 0; i < parsed.size(); ++i) {
        const int high = nibble(text[i * 2]), low = nibble(text[i * 2 + 1]);
        if (high < 0 || low < 0)
            return false;
        parsed[i] = static_cast<uint8_t>((high << 4) | low);
    }
    token = parsed;
    return true;
}

inline std::array<uint8_t, RequestBytes> makeRequest(Command command, uint16_t id, const Token& token)
{
    std::array<uint8_t, RequestBytes> request{'S', 'R', 'Q', '1', static_cast<uint8_t>(command), 0,
        static_cast<uint8_t>(id), static_cast<uint8_t>(id >> 8)};
    std::copy(token.begin(), token.end(), request.begin() + HeaderBytes);
    return request;
}

struct Response {
    uint8_t code = 0;
    const uint8_t* payload = nullptr;
    std::size_t size = 0;
};

inline bool decodeResponse(const uint8_t* bytes, std::size_t length, Command command, uint16_t id,
                           Response& response)
{
    if (length < HeaderBytes || length > MaxResponse || std::memcmp(bytes, "SRS1", 4) ||
        bytes[4] != static_cast<uint8_t>(command) || bytes[5] > 2 ||
        id != (bytes[6] | static_cast<uint16_t>(bytes[7]) << 8))
        return false;
    response = {bytes[5], bytes + HeaderBytes, length - HeaderBytes};
    return true;
}

inline bool validPreview(const Response& response)
{
    return response.code == 0 && response.size == PreviewPixels &&
           std::all_of(response.payload, response.payload + response.size, [](uint8_t value) { return value < 4; });
}

struct RecorderStatus {
    uint32_t state = 0;
    uint32_t elapsedSeconds = 0;
    uint32_t peakMilli = 0;
    uint32_t sources = 0;
    uint32_t markers = 0;
    std::string take;
    std::string message;

    std::string_view displaySource(unsigned bit) const
    {
        if (!(sources & bit)) return "Inactive";
        if (state == 1 || state == 2) return "Recording";
        if (state == 3) return "Saved";
        return "Ready";
    }
};

inline bool parseNumber(std::string_view field, uint32_t& value)
{
    if (field.empty() || field.size() > 10)
        return false;
    uint32_t parsed = 0;
    for (const char digit : field) {
        if (digit < '0' || digit > '9' || parsed > (std::numeric_limits<uint32_t>::max() - (digit - '0')) / 10)
            return false;
        parsed = parsed * 10 + (digit - '0');
    }
    value = parsed;
    return true;
}

inline bool parseStatus(const uint8_t* bytes, std::size_t size, RecorderStatus& status)
{
    const std::string_view payload(reinterpret_cast<const char*>(bytes), size);
    if (!std::all_of(payload.begin(), payload.end(), [](char ch) { return ch >= 32 && ch <= 126; }))
        return false;
    std::array<std::string_view, 7> fields{};
    auto remaining = payload;
    for (std::size_t i = 0; i < fields.size() - 1; ++i) {
        const auto end = remaining.find('|');
        if (end == std::string_view::npos) return false;
        fields[i] = remaining.substr(0, end);
        remaining.remove_prefix(end + 1);
    }
    fields.back() = remaining;
    if (fields.back().find('|') != std::string_view::npos)
        return false;
    RecorderStatus parsed{};
    const std::array<uint32_t*, 5> values{&parsed.state, &parsed.elapsedSeconds, &parsed.peakMilli,
                                         &parsed.sources, &parsed.markers};
    for (std::size_t i = 0; i < values.size(); ++i)
        if (!parseNumber(fields[i], *values[i])) return false;
    if (parsed.state > 3 || parsed.peakMilli > 2000 || parsed.sources > 63)
        return false;
    parsed.take = fields[5].substr(0, 30);
    parsed.message = fields[6].substr(0, 30);
    status = parsed;
    return true;
}

} // namespace recorder
