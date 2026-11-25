#include "src/TouchProbe.cpp"

#include <cassert>

static void testMove()
{
    TouchMove move;
    move.aim(50, 50);
    assert(move.target == 0 && move.placed == 0);
    move.arm();
    assert(!move.place()); // stale XY from the previous gesture
    move.aim(19, 50);
    assert(move.target == 1);
    move.aim(26, 50);
    assert(move.target == 1); // small finger jitter at the same seam
    move.aim(50, 50);
    assert(move.target == 2 && move.placed == 0); // hover is inert, including a pause
    move.aim(50, 10);
    assert(!move.place()); // outside the insertion row
    move.aim(81, 50);
    move.cancel();
    assert(move.target == 0 && move.placed == 0);
    move.arm();
    move.aim(81, 50);
    assert(move.place() && !move.armed && move.placed == 3);
    assert(!move.place() && move.placed == 3);
    move.reset();
    assert(!move.armed && move.placed == 0);
}

static void testDropSignal()
{
    TouchMove move;
    move.beginDrag(50, 83);
    assert(move.dragging);
    move.dragTo(81, 50, 100);
    move.dragTo(0, 50, 120);
    assert(move.dragging && move.placed == 0); // the left edge is still a drag
    move.dragTo(50, 50, 160);
    move.dragTo(0, 50, 200);
    move.dragTo(0, 0, 200);
    assert(!move.dragging && move.placed == 2);
    move.beginDrag(50, 50);
    assert(move.dragging); // pick up the same block at its new seam
    move.dragTo(81, 50, 230);
    move.dragTo(100, 50, 240);
    move.dragTo(0, 50, 260);
    move.dragTo(0, 0, 260);
    assert(!move.dragging && move.placed == 2); // outside the right edge cancels
}

static void testBindings()
{
    TouchProbe probe;
    for (int index = 0; index < probe.numParams(); ++index)
        assert(!probe.param(index).automatable);

    probe.set(PadDown, 1);
    probe.set(PadDown, 0);
    assert(!probe.getBool(Armed)); // contact telemetry alone never mutates the mock stack
    probe.set(PickUp, 1);
    probe.set(X, 81);
    probe.set(Y, 51);
    probe.set(Hold, 1);
    probe.set(Hold, 0);
    assert(probe.getInt(Seam) == 3 && probe.getInt(LastPlacement) == 0);
    probe.set(Place, 1);
    assert(probe.getInt(LastPlacement) == 3 && !probe.getBool(Armed));
    probe.set(ClearTrace, 1);
    assert(probe.getInt(LastPlacement) == 0);
}

int main()
{
    testMove();
    testDropSignal();
    testBindings();
}
