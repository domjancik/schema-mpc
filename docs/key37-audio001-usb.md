# Audio 001 to DMX channel 1

`Projects/schemaaudio1.xpj` is a separate SD card copy prepared offline. Audio 001 monitors stereo Input 1/2 in **In** mode. Schéma Session sits in the first insert on that track, so Peak Power reads the local audio on Slot 0. The graph maps that signal to one dimmer at DMX channel 1. Its Constant input is zero. The Master uses **Graph** and **USB-DMX** and is armed during playback. The saved project reopens with Output Off.

The device sent 302 channel 1 frames in 10 seconds with all values at zero during monitoring. A temporary steady test at DMX 64 increased the fixture camera's median luminance from 12.1 to 87.1. After the test, the Master was re-armed on the audio-driven graph, and another 302 frames were all zero. The fixture response to actual audio at the physical inputs has not been observed.

[Audio input and monitor](evidence/14-audio-001-monitor.png) · [Active USB-DMX route](evidence/15-audio-001-usb-dmx.png)

## Saved performance copy

Saved the working live project as `Projects/schemaaudiolive.xpj` on the SD card. Inspection of the saved XPJ confirmed Audio 001 in Monitor In on stereo Input 1/2, the Schéma Session Master on that track, Graph routed to USB-DMX channel 1, and the edited graph. The host also restored AIR Maximizer in the first insert and Schéma Session in the second. After the first editor upgrade and re-arm, the local relay received 301 frames in 10 seconds, 17 with a nonzero channel 1 value and a peak of 4 out of 255.

[Saved live project and input monitor](evidence/16-audio-live-saved.png)
