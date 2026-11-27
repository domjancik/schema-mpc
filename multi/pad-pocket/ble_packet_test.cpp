#include "ble_packet.h"
#include "light_bank.h"
#include <cassert>

int main()
{
    using namespace pocket;
    const auto packet = pocketPacket(0x23, pocketRegion(4, 0, 12));
    const Bytes expected{0, 0x59, 0x23, 8, 0, 0, 4, 0, 0, 0, 0, 12, 0, 0, 0xef};
    assert(packet == expected);
    Bytes fragments{16, 5, 0};
    fragments.insert(fragments.end(), packet.begin(), packet.begin() + 5);
    assert(!takePocketPacket(fragments));
    fragments.insert(fragments.end(), packet.begin() + 5, packet.end());
    auto result = takePocketPacket(fragments);
    assert(result && *result == packet && fragments.empty());
    auto corrupted = packet;
    corrupted.back() ^= 1;
    corrupted.insert(corrupted.end(), packet.begin(), packet.end());
    assert(takePocketPacket(corrupted) == packet);

    Bytes baseline(LightBankSize, 0x55);
    PadRgb colors{};
    colors.front() = {1, 2, 3};
    colors.back() = {4, 5, 6};
    const auto bank = rgbBank(baseline, colors);
    assert(bank[12 * 26 + 5] == 1);
    assert(bank[3 * 26 + 7] == 6);
    for (unsigned index = 0; index < bank.size(); ++index) {
        if (index % 26 < 5 || index % 26 > 7) assert(bank[index] == baseline[index]);
    }
    const PadRgb current{};
    auto changes = lightSpans(current, colors, 416);
    assert(changes.count == 1 && changes.spans[0].first == 3 && changes.spans[0].last == 12);
    changes = lightSpans(current, colors, 90);
    assert(changes.count == 2 && changes.spans[0].first == 3 && changes.spans[0].last == 3);
    assert(changes.spans[1].first == 12 && changes.spans[1].last == 12);
    assert(lightSpans(colors, colors, 416).count == 0);
    PadRgb all{};
    all.fill({10, 20, 30});
    changes = lightSpans(current, all, 512 - 3 - 15);
    assert(changes.count == 1 && changes.spans[0].first == 0 && changes.spans[0].last == 15);
    assert(changes.spans[0].size() == 393);
}
