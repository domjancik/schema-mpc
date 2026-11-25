#include "midi_route.h"
#include "midi_modulation.h"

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
    events.clear();
    route.configure({3, 7, -12, 10, 31, 20, 100}, emit);
    route.receive({Kind::NoteOn, 0, 60, 38}, emit);
    route.receive({Kind::NoteOn, 3, 10, 64}, emit);
    route.receive({Kind::Control, 3, 11, 127}, emit);
    assert(events.empty());
    route.receive({Kind::NoteOn, 3, 60, 127}, emit);
    route.receive({Kind::Control, 3, 31, 0}, emit);
    route.receive({Kind::Control, 3, 31, 0}, emit);
    assert((events == std::vector<MidiRoute::Message>{
        {Kind::Control, 7, 10, 100}, {Kind::NoteOn, 7, 48, 127},
        {Kind::Control, 7, 10, 20},
    }));
    route.configure({3, 0, 0, -1, -1, 0, 127}, emit);
    assert((events[events.size()-2] == MidiRoute::Message{Kind::NoteOff, 7, 48, 0}));
    assert(route.active() == 0);
    MidiModulation modulation;
    MidiControlTarget gate{40, 0, 2, 1, 48, .0f, .5f, .1f, 110.f};
    events.clear();
    for (const float level : {0.f, .49f, .51f, .49f, .43f, .39f, .43f, 0.f}) {
        gate.level = level;
        modulation.update({gate}, 200, emit);
    }
    assert((events == std::vector<MidiRoute::Message>{{Kind::NoteOn, 1, 48, 110},
                                                     {Kind::NoteOff, 1, 48, 0}}));
    gate.level = .9f;
    modulation.update({gate}, 300, emit);
    modulation.update({}, 302, emit);
    assert((events.back() == MidiRoute::Message{Kind::NoteOff, 1, 48, 0}));

    MidiControlTarget cc{41, 0, 1, 1, 74, .25f, 20.f, 100.f, 0.f};
    events.clear();
    modulation.update({cc}, 500, emit);
    modulation.update({cc}, 525, emit);
    cc.level = 1;
    modulation.update({cc}, 530, emit);
    assert((events == std::vector<MidiRoute::Message>{{Kind::Control, 1, 74, 40}}));
    modulation.update({cc}, 540, emit);
    assert((events.back() == MidiRoute::Message{Kind::Control, 1, 74, 100}));
}
