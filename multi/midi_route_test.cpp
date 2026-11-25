#include "midi_route.h"

#include <cassert>
#include <vector>

int main()
{
    using Kind = MidiRoute::Kind;
    std::vector<MidiRoute::Message> events;
    const auto emit = [&](MidiRoute::Message event) {
        events.push_back(event);
        return true;
    };
    MidiRoute route;
    route.receive({Kind::NoteOn, 1, 48, 38}, emit);
    assert(events.empty());
    route.receive({Kind::NoteOn, 0, 48, 38}, emit);
    route.receive({Kind::NoteOn, 0, 55, 74}, emit);
    assert((events == std::vector<MidiRoute::Message>{
        {Kind::Control, 1, 74, 38}, {Kind::NoteOn, 1, 60, 38},
        {Kind::Control, 1, 74, 74}, {Kind::NoteOn, 1, 67, 74}
    }));
    assert(route.active() == 2);
    route.receive({Kind::NoteOn, 0, 48, 0}, emit);
    assert((events.back() == MidiRoute::Message{Kind::NoteOff, 1, 60, 0}));
    route.panic(emit);
    assert(route.active() == 0);
    assert((events[events.size()-2] == MidiRoute::Message{Kind::NoteOff, 1, 67, 0}));
    assert((events.back() == MidiRoute::Message{Kind::Control, 1, 123, 0}));
}
