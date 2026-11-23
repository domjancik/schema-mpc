# Studio address verification on Key 37

The screenshots were saved by the MPC Remote Screen Viewer from the physical Key 37 running firmware 3.10.1.12.

1. [Saved project on the SD card](evidence/01-saved-project.png). The shared routing test was saved as `schemashared.xpj` before reboot.
2. [First on-device readout](evidence/02-first-readout.png). The 0–1 parameter was identified as a boolean and the skin rendered `0`.
3. [Corrected readout after reboot](evidence/03-verified-studio-address.png). Schema Session 0.1.2 displays the IPv4 URL in the Master’s Studio tab before Studio is enabled. The address served the pairing page with HTTP 200 when Studio was enabled.

The native test covers IPv4 formatting, including the 31-character MPC parameter display limit. The hardware check also confirmed that a project saved with the earlier version reopened with the new plugin and Output Off.
