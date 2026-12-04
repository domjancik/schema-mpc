# MPC compatibility

Build targets specify the binary architecture and ABI. Hardware verification records an exact MPC model and firmware. The same build target can serve several hardware models after each model is tested.

| Device | Firmware | Target | Status |
| --- | --- | --- | --- |
| MPC Key 37 Gen 1 | 3.10.1.12 | `mpc-arm32` | Hardware pilot. Session Stack and fixture selection, Sound editing and playback, and Recorder Start/Stop have been exercised on this device. |
| MPC Live III and MPC XL | MPC OS 3.10.1 or later | `mpc-arm64` | Preview. No on-device verification yet. |
| Other MPC models and firmware | Various | To be confirmed | Untested |

Use the release notes for the test result of a particular ZIP. Build success alone does not establish hardware support.
