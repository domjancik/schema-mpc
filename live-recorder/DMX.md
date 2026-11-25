# DMX recording

Use the recorder's DMX source at the start of a take or run the collector against an empty DMX track in the take folder.

    python live-recorder/dmx.py --folder "<existing take folder>" --listen 0.0.0.0:19110 --peer 192.168.1.245

With an already-enabled Schéma archive mirror, the incoming datagrams go to UDP 19110. For a build with mirror support, put a line with the recorder's IPv4 address followed by 19110 in the Session package's Content/dmx-record.txt before MPC app startup. The lighting target remains separate. An absent or invalid recording target disables mirroring. The sender copies direct USB-DMX after the adapter write, legacy relay frames after the loopback handoff, and Art-Net after the live UDP send. It never waits for the recorder or feeds it back into the lighting path. A successful network send or USB write does not measure what a fixture physically received.

To record Art-Net packets already arriving at the PC, choose --listen <IPv4>:6454 on a free capture socket. Broadcast frames require a broadcast-receiving bind such as 0.0.0.0:6454. A regular UDP listener cannot observe switched unicast addressed exclusively to another host. For that path, use a dedicated mirror destination or a capture point that already sees the traffic. The collector does not respond to ArtPoll, merge sources, send DMX, or open a USB adapter.

The dmx-artnet.jsonl file has one record per received frame. It keeps desktop receive time as Unix nanoseconds, source IPv4 and UDP port, capture provenance, Art-Net port address, sequence, physical port and the exact slot bytes in base64. The first decoded byte is DMX channel 1. Multiple sources and universes remain distinguishable. Datagram arrival times are useful for aligning recordings with the take timeline. They are not calibrated timestamps of the fixture or USB bus.

The dmx-progress.json file includes frame count, universes, bytes, and the epoch start and last frame in seconds. A live collector with no recent frames is waiting for DMX. A stop-take file tells the collector to flush and close, and existing DMX tracks are never overwritten.

The parser tests use synthetic packets and never open a DMX output.

    python live-recorder/test_dmx.py

Art-Net™ Designed by and Copyright Artistic Licence Engineering Ltd. [Art-Net 4 specification](https://art-net.org.uk/art-net-specification/)
