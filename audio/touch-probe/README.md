# Key 37 touch drag-and-drop probe

An isolated stereo pass-through insert. The screen uses a native XYPad, a wrapper with a documented Mouse Down action, and a separate Hold button. Its small Stack mock does not store anything in the Session or Audio Stack graph. Q-Links and host automation are disabled for the probe parameters.

## Test on the Key 37

Install **Schema Lab - VST - Schema Touch Probe** in the SD card's **VST2 Plugins** folder and use a disposable test project. If the insert picker has not discovered the new plug-in, save and restart the MPC. In the plug-in:

1. Clear counters. Touch the XY area, drag horizontally and vertically, stop moving for two seconds with your finger down, then lift. Check whether both axes change and whether **Down** increments on each contact. Repeat with a second press at the same coordinates and a drag that leaves the area. The wrapper's Down value toggles on presses, so a zero reported on the next press is still a press.
2. Hold the separate **Hold here, then lift** button. Compare its on-screen level and the timestamped changes while holding still, on lift, and on the following press. Try a normal release, release outside the button, and exit the tab mid-contact. A Hold result applies to that control only. A usable direct gesture needs coordinates and a release signal for the **same** captured contact and a clean cancellation path.
3. Tap **Pick up branch** then move into seams 1–3. The arrow follows the eligible input seam with a small jitter margin. Pause or lift to check that the preview remains inert. Tap **Place explicitly** to show the selected seam in the result, or **Cancel** to discard it. Leaving the insertion row clears the active seam.
4. Repeat a short subset through the Remote Screen Viewer with a held mouse drag. Record physical touchscreen and viewer outcomes separately.

Capture the probe screen and the host logs together so a physical lift can be paired with the event trace. The probe writes `schema-touch-dnd` lines to the MPC application's stderr from a background thread. Each line contains a sequence number, milliseconds since plug-in start, parameter change, coordinates and seam. If the local journal receives app stderr, use `journalctl -u acvs --since '5 minutes ago' --no-pager | grep schema-touch-dnd`. Missing log lines are inconclusive if stderr is routed elsewhere. The on-screen counters work without log collection.

Keep the working Mark → Choose seam → Place interaction in production unless the Key 37 reports a usable contact end and cancel. A pause is never a commit signal.

## Key 37 viewer retest

On November 25, 2026, the Key 37 loaded Touch Probe 0.1.0 on MPC OS 3.10.1.12 in the disposable `schematouchretest1125.xpj` project. A held drag in the Remote Screen Viewer delivered X/Y updates and a single Mouse Down event. The preview went from seam 1 to seam 3 and remained visible after release. Only **Place explicitly** committed the move. Further presses at the same coordinates still produced separate Mouse Down toggles. Neither a click of the separate Hold control nor a drag from it to outside its bounds changed the Hold parameter.

The trace does not expose a release or cancellation event for the XY contact through the viewer. This retest supports a draggable preview with a separate Place action. The viewer trace alone cannot establish how the physical touchscreen delivers release.

## Physical touchscreen retest

A separate run using the physical XY area produced more than 6,900 coordinate updates and 36 Mouse Down toggles in the captured trace. A seam could remain selected after lifting, with **Nothing placed** still visible. No Hold or distinct contact-end event appeared in that capture. The separate Hold button was exercised through the viewer only. Keep placement explicit while using the drag position for the preview.

## Gesture-end follow-up

Touch Probe 0.1.2 adds side-by-side plain and momentary native sliders. The momentary slider uses the SDK’s `ResetOnGestureEnd` handle modifier. The same modifier wraps the XY surface’s X handle directly. An earlier version wrapped the relative alias instead and lost X updates. Reopening the disposable project loaded both updates without a reboot.

Through the viewer, the plain slider retained 77 after release. The momentary slider wrote 77 then 0, and also reset when released beyond its bounds. The XY drag reached seam 3 at X=82, Y=50, then wrote X=0 with Y unchanged on lift. It also reset on release outside the right edge, after reporting X=100. Dragging to the left edge produced the same zero as a release, so the trace does not provide an unambiguous drop signal at that boundary. The probe still uses explicit placement while testing that ambiguity. Multitouch and the modifier’s physical hold timing are separate checks.

## Draggable Gain card

Touch Probe 0.1.3 paints the shared Schéma Gain card inside the native XY editor. Drag the card from its current position, move onto one of the three Add inputs, then lift. A valid drop moves the card to that seam. Releasing elsewhere returns it to its last placement. **Clear counters and preview** returns Gain to its original position.

Both XY axes use direct `ResetOnGestureEnd` bindings. A single zero changes the preview. A pair of zeros within 12 ms completes the gesture and uses the last eligible seam. In the on-unit viewer test, Gain dropped onto seam 3. Dragging the placed block to the left edge cancelled and left it at seam 3. The bottom-left corner remains ambiguous because a drag can reach both zeros there without lifting. This experiment stays inside the disposable probe.

On the physical Key 37 the card followed a finger and dropped on lift. The trace shows movement continuing after X reached zero while Y stayed nonzero. Across 13 captured lifts from eligible seams, both axes reset within 1 ms. The screenshot confirms the Gain block stayed placed after release.

## Build

From the repository root, with the SDK, Python/Pillow and Zig installed:

```powershell
python sdk/tools/build.py audio/touch-probe --target arm32 --no-validate --zig zig
python audio/touch-probe/skin.py 'audio/touch-probe/build/Schema Lab - VST - Schema Touch Probe'
python sdk/tools/package.py audio/touch-probe --out audio/touch-probe/build
```
