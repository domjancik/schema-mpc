#include "meter_sources.h"
#include "studio_address.h"
#include <cassert>
#include <limits>

int main()
{
    assert(studioAddress(0, 18792) == "No LAN IPv4 address");
    assert(studioAddress(0xc0a801f4, 18792) == "http://192.168.1.244:18792/mpc");
    assert(studioAddress(0xc0a8feff, 18792) == "192.168.254.255:18792/mpc");
    MeterSources sources;
    assert(sources.accept({1, 10, 0.25f, 0.1f}, 1000));
    assert(sources.accept({2, 20, 0.75f, 0.4f}, 1000));
    assert(sources.read(1, 1080).peak == 0.25f);
    assert(sources.read(2, 1080).peak == 0.75f);
    assert(sources.merged(1080).rms == 0.4f);
    assert(sources.accept({1, 11, 0.9f, 0.5f}, 1090));
    assert(sources.read(1, 1090).peak == 0.0f);
    assert(sources.read(2, 1090).peak == 0.75f);
    assert(sources.accept({1, 10, 0.3f, 0.1f}, 1120));
    assert(sources.read(1, 1220).peak == 0.3f);
    assert(sources.merged(1300).peak == 0.0f);
    assert(!sources.accept({0, 31, 0.5f, 0.5f}, 1400));
    assert(!sources.accept({1, 32, std::numeric_limits<float>::quiet_NaN(), 0.1f}, 1400));
}
