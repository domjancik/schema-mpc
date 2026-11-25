# Schéma Recorder for MPC Key 37

Schéma Recorder is a standalone VST2 insert for the Key 37 on MPC OS 3.10.1. It remotely controls the Windows Schéma live recorder and passes stereo audio through unchanged. Recording, clocking, file writes and device access stay on the Windows recorder.

## Build and install

Run from the Key 37 repository root with Python, Pillow and the same Zig and SDK tools used by Schéma Session.

    ./live-recorder/mpc-plugin/Build-Key37.ps1 -Zig ../zig-tool/ziglang/zig.exe

The ARM32 package is under **build/Schema Lab - VST - Schema Recorder** alongside this README. In that package, create **Content/recorder-remote.txt** as one line of space-separated fields.

    <Windows recorder IPv4 address> 19111 <32 hexadecimal characters>

Use the same 16-byte key configured on the desktop recorder. Keep the actual key out of Git and distribution archives. Use the recorder link on a trusted local network. Copy the package to the SD card's **VST2 Plugins** folder, then discover it under **Schema Lab → Schema Recorder** in an insert slot. A full restart has been required for other new packages on this Key 37.

## Controls

- **Record** shows the connection, current take, elapsed time, markers, source states, and the desktop Zoom audio peak. Tap **Enable actions** and then **Start**, **Stop** or **Mark** within eight seconds. An action disarms the panel. Use the desktop recorder page to confirm where files are written and to edit richer take metadata.
- **Preview** offers the screen or C922 camera at 1 or 2 fps. It starts off when the plug-in loads or the project is recalled. Each 12 × 8 frame uses four brightness levels. The public SDK supports a bundled filmstrip selected by parameter values. This uses one such control per cell. The short hardware take produced both preview feeds. The Preview tab has yet to be exercised on the device.
- The audio readout is a remote peak meter. The insert passes the MPC audio through untouched.

Outbound control and preview polling run on a dedicated Linux worker. The audio callback only copies samples. A missing desktop or invalid configuration leaves the insert passing audio. The client sends each state-changing request once because a lost reply may correspond to an accepted command.

## Local verification

The build runs the wire codec tests and SDK ARM32 package validator. The Linux loopback test loads the real VST, exercises commands and reconnect against a fake desktop bound to an ephemeral port, tests status and both previews, verifies that project recall disarms actions and disables preview, and compares each stereo sample.

    mkdir -p .build
    c++ -std=c++17 -O2 -fPIC -shared -pthread -Isdk/framework live-recorder/mpc-plugin/src/Recorder.cpp -ldl -o .build/recorder-loopback.so
    c++ -std=c++17 -O2 -pthread -Isdk/framework live-recorder/mpc-plugin/recorder_loopback_test.cpp -ldl -o .build/recorder-loopback-test
    .build/recorder-loopback-test ./.build/recorder-loopback.so

The SDK host simulator's generic state comparison expects every parameter, including operational triggers, to round-trip exactly. Recorder clears action and preview state on recall. Verify that behavior with the Linux loopback test.


## Key 37 hardware check

Recorder 0.1.1 was discovered as Audio 001 insert 2 in pocketrecorder1125.xpj and reloaded after an MPC app restart. The native Record panel started and stopped a 13-second take. The saved files were readable H.264 from C922 and the MPC screen, plus a native 14-channel, 48 kHz float32 Zoom recording with zero dropped buffers. Screen Viewer evidence is stored with the desktop take dated 2026-11-25 21:42:51.
