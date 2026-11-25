#include "src/RecorderWire.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstring>
#include <string>
#include <vector>

int main()
{
    using namespace recorder;
    Token token{};
    assert(parseToken("00112233445566778899AaBbCcDdEeFf", token));
    assert(token[0] == 0 && token[15] == 255);
    assert(!parseToken("00112233445566778899AaBbCcDdEeFx", token));
    assert(!parseToken("00112233445566778899AaBbCcDdEeFf0", token));
    const auto req = makeRequest(Command::Mark, 0x3b61, token);
    assert(req.size() == 24 && std::memcmp(req.data(), "SRQ1\x03\x00\x61\x3b", 8) == 0);
    assert(std::equal(token.begin(), token.end(), req.begin() + 8));

    const char status[] = "1|92|725|29|4|2026-11-25_20-00-00|Recording";
    std::vector<uint8_t> resp{'S','R','S','1',0,0,0x61,0x3b};
    resp.insert(resp.end(), status, status + sizeof(status) - 1);
    Response packet{};
    assert(decodeResponse(resp.data(), resp.size(), Command::Status, 0x3b61, packet));
    assert(!decodeResponse(resp.data(), resp.size(), Command::Status, 0x3b62, packet));
    assert(!decodeResponse(resp.data(), resp.size(), Command::Start, 0x3b61, packet));
    RecorderStatus info{};
    assert(parseStatus(packet.payload, packet.size, info));
    assert(info.state == 1 && info.elapsedSeconds == 92 && info.peakMilli == 725);
    assert(info.sources == 29 && info.markers == 4);
    assert(info.take == "2026-11-25_20-00-00" && info.message == "Recording");
    assert(info.displaySource(4) == "Recording" && info.displaySource(32) == "Inactive");

    for (const std::string bad : {"1|92|725|29|4|Take", "4|92|725|29|4|Take|Status",
                                  "1|92|2001|29|4|Take|Status", "1|92|725|64|4|Take|Status",
                                  "1|4294967296|725|29|4|Take|Status", "1|-1|725|29|4|Take|Status",
                                  "1|92|725|29|4|Take|Status|Extra", "1|92|725|29|4|Take|Line\nBreak"}) {
        assert(!parseStatus(reinterpret_cast<const uint8_t*>(bad.data()), bad.size(), info));
    }
    assert(!decodeResponse(resp.data(), 7, Command::Status, 0x3b61, packet));

    std::array<uint8_t, HeaderBytes + PreviewPixels> preview{};
    std::copy_n("SRS1", 4, preview.begin());
    preview[4] = static_cast<uint8_t>(Command::Camera);
    preview[6] = 0x61;
    preview[7] = 0x3b;
    preview.back() = 3;
    assert(decodeResponse(preview.data(), preview.size(), Command::Camera, 0x3b61, packet));
    assert(validPreview(packet));
    preview.back() = 4;
    assert(!validPreview(packet));
    assert(decodeResponse(preview.data(), preview.size() - 1, Command::Camera, 0x3b61, packet));
    assert(!validPreview(packet));
}
