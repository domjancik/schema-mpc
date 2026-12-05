# Schéma Input

Schéma Input is a stereo pass-through effect that sends Peak and RMS measurements to Schéma Light on the same MPC. It leaves the audio signal intact.

1. Add Schéma Input as an insert on the source track.
2. Set **Send to** to **Bus 1** through **Bus 8**. Give each active sender a different bus.
3. In Light, set a **Peak Power** or **RMS Power** block’s **Slot** to the same bus number. Slot **0** uses Light’s own insert audio.

The status shows when the bus is sending, when another Input owns it, or when Light is offline. A released bus becomes available to another sender. The chosen bus saves with the MPC project.

The install and firmware requirements are shared with [Schéma Light](../../multi/README.md).

The optional PCM sender reads `Content/pcm-spike.txt` with one line containing the receiver IPv4 address, UDP port, and bus number. It streams the chosen bus during playback. With no file there is no PCM sender.
