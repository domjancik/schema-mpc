#include "usb_dmx_relay.h"
#include <cassert>

int main()
{
    const unsigned char packet[]{'A','r','t','-','N','e','t',0,0,0x50,0,14,
                                 1,0,0x19,0x79,0,2,80,0};
    DmxLease lease;
    assert(lease.level(0) == 0);
    assert(!lease.receive(packet, sizeof(packet) - 1, 31001, 100));
    assert(!lease.receive(packet, sizeof(packet), 31002, 100));
    assert(lease.receive(packet, sizeof(packet), 31001, 100));
    assert(lease.level(349) == 80);
    assert(lease.level(350) == 0);
    assert(lease.receive(packet, sizeof(packet), 31001, 400));
    assert(lease.level(420) == 80);
    lease.clear();
    assert(lease.level(420) == 0);
    unsigned char full[530]{};
    std::memcpy(full, packet, 18);
    full[16] = 2;
    full[17] = 0;
    full[18] = 51;
    full[118] = 153;
    assert(lease.receive(full, sizeof(full), 31001, 500));
    assert(lease.level(500) == 51 && lease.frame(500)[100] == 153);
    assert(lease.frame(750)[100] == 0);
}
