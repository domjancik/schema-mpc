#include "ble_packet.h"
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
}
