#include "remote_osc.h"
#include "scene_drag.h"
#include "dmx_monitor.h"
#include "meter_sources.h"
#include "studio_address.h"
#include "stack_navigation.h"
#include <cassert>
#include <limits>

int main()
{
    const auto osc = remoteOscFloat("/mpc/key37/tap/1/level", 0.5f);
    assert(osc.size == 32);
    assert(std::memcmp(osc.bytes.data(), "/mpc/key37/tap/1/level", 21) == 0);
    assert(std::memcmp(osc.bytes.data() + 24, ",f\0\0\x3f\x00\x00\x00", 8) == 0);

    SceneDragInput drag;
    drag.position(50, 50, 0);
    drag.begin();
    assert(drag.takeStart() == 22);
    drag.position(0, 50, 100);
    assert(drag.takeEnd() == SceneDragInput::NoEvent);
    drag.position(85, 50, 140);
    assert(drag.previewCell() == 25);
    drag.position(0, 50, 200);
    drag.position(0, 0, 201);
    assert(drag.takeEnd() == 25);

    drag.position(50, 50, 300);
    drag.begin();
    drag.position(0, 50, 310);
    drag.position(0, 6, 330);
    drag.position(0, 0, 331);
    assert(drag.takeEnd() == SceneDragInput::Cancelled);
    SceneDragInput beforeCoordinates;
    beforeCoordinates.begin();
    beforeCoordinates.position(14, 0, 10);
    assert(beforeCoordinates.takeStart() == -1);
    beforeCoordinates.position(14, 70, 11);
    assert(beforeCoordinates.takeStart() == 10);
    beforeCoordinates.position(0, 70, 100);
    beforeCoordinates.position(0, 0, 101);
    assert(beforeCoordinates.takeEnd() == 10);
    DmxMonitor monitor;
    std::array<uint8_t, 512> levels{};
    levels[63] = 25;
    levels[64] = 173;
    levels[511] = 255;
    assert(!monitor.update(false, 0, 0, levels.data(), levels.size()));
    assert(monitor.update(true, 0, 0, levels.data(), levels.size()));
    assert(monitor.levels()[63] == 25);
    assert(!monitor.update(true, 0, 499, levels.data(), levels.size()));
    assert(monitor.update(true, 1, 499, levels.data(), levels.size()));
    assert(monitor.levels()[0] == 173);
    assert(monitor.update(true, 7, 500, levels.data(), levels.size()));
    assert(monitor.levels()[63] == 255);
    assert(monitor.update(true, 7, 501, levels.data(), 0));
    assert(monitor.levels()[63] == DmxMonitor::Missing);
    assert(monitor.update(true, 0, 502, levels.data(), 2));
    assert(monitor.levels()[0] == 0 && monitor.levels()[2] == DmxMonitor::Missing);
    assert(monitor.update(true, 0, 1002, levels.data(), 2));
    StackDial dial;
    assert(dial.take(0) == 0);
    dial.move(31);
    assert(dial.take(1) == 1);
    dial.move(0);
    assert(dial.take(35) == 0);
    assert(dial.take(103) == 0);
    dial.move(1);
    dial.move(0);
    assert(dial.take(105, 260) == -1);
    assert(dial.take(210) == 0);
    dial.move(28);
    assert(dial.take(350, 260) == 0);
    assert(dial.take(370, 260) == 0);
    dial.move(32);
    assert(dial.take(380, 260) == 1);
    assert(stackStep(2, 2, 1) == 2);
    assert(stackStep(31, 2, -1) == 1);
    assert(stackStep(0, 2, -1) == 0);
    StackPlayhead playhead;
    playhead.reset(16);
    assert(playhead.update(48, 100) == 16);
    const int midway = playhead.update(48, 180);
    assert(midway > 16 && midway < 48);
    assert(playhead.update(48, 280) == 48);
    assert(playhead.update(16, 300) == 48);
    assert(playhead.update(16, 480) == 16);
    assert(stackZoneAt(0.249f, 4) == 0);
    assert(stackZoneAt(0.250f, 4) == 1);
    assert(stackZoneAt(0.499f, 4) == 1);
    assert(stackZoneAt(0.500f, 4) == 2);
    assert(stackZoneAt(1.0f, 4) == 3);
    assert(stackZoneAt(1.25f, 4) == 3);
    assert(stackZoneAt(-0.1f, 4) == 0);
    assert(playhead.update(16, 500, 28) == 28);
    assert(playhead.update(16, 620) == 28);
    assert(playhead.update(16, 680) == 28);
    assert(playhead.update(16, 850) == 16);
    MeterSources expanded;
    for (unsigned slot = 1; slot <= 8; ++slot)
        assert(expanded.accept({slot, slot, slot / 8.0f, 0.25f}, 100));
    assert(expanded.read(8, 101).peak == 1.0f);
    assert(expanded.merged(101).peak == 1.0f);
    assert(expanded.read(9, 101).peak == 0.0f);
    assert(!expanded.accept({9, 9, 1.0f, 1.0f}, 101));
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
