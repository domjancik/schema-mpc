"""Authenticated, bounded LAN controls for the Schéma Recorder insert and pad bridge."""
import hmac
import math
import queue
import socket
import struct
import time

REQUEST = struct.Struct("<4sBBH16s")
REPLY = struct.Struct("<4sBBH")
ACTIONS = {1: "start", 2: "stop", 3: "mark"}
SOURCES = {"c922": 1, "zoom": 2, "mpc": 4, "midi": 8, "usb-dmx": 16, "dmx": 32}
PREVIEWS = {4: "mpc-preview.bin", 5: "c922-preview.bin"}


def safe_text(value, size):
    return str(value).replace("|", "/").replace("\r", " ").replace("\n", " ").encode("ascii", "replace")[:size]


class RecorderRemote:
    def __init__(self, recorder, commands, token, peers):
        if len(token) != 16:
            raise ValueError("Recorder token must contain 16 bytes")
        self.recorder, self.commands, self.token, self.peers = recorder, commands, token, peers
        self.receipts = {}
        self.sample = {}
        self.sample_at = 0.0

    def reply(self, packet, peer):
        if peer[0] not in self.peers or len(packet) != REQUEST.size:
            return None
        magic, command, reserved, request_id, token = REQUEST.unpack(packet)
        if magic != b"SRQ1" or reserved or not request_id or not hmac.compare_digest(token, self.token):
            return None

        def response(code, payload=b""):
            return REPLY.pack(b"SRS1", command, code, request_id) + payload

        if command in PREVIEWS:
            try:
                folder = self.recorder.folder
                if folder:
                    path = folder/PREVIEWS[command]
                    if time.time() - path.stat().st_mtime <= 3:
                        image = path.read_bytes()
                        if len(image) == 96 and max(image) <= 3:
                            return response(0, image)
            except OSError:
                pass
            return response(1)
        if command != 0 and command not in ACTIONS:
            return response(2)

        now = time.monotonic()
        key = peer, request_id, command
        if command in ACTIONS:
            self.receipts = {k: v for k, v in self.receipts.items() if v[0] > now}
            receipt = self.receipts.get(key)
            if receipt:
                return receipt[1]
            if len(self.receipts) >= 128:
                return response(2)
            try:
                self.commands.put_nowait(ACTIONS[command])
            except queue.Full:
                return response(2)
        if now - self.sample_at >= 0.10:
            self.sample = self.recorder.status()
            self.sample_at = now
        status = self.sample
        state = 2 if status.get("saving") else 1 if status.get("recording") else 3 if status.get("seconds") else 0
        sources = {source["id"]: source for source in status.get("sources", [])}
        mask = sum(SOURCES.get(name, 0) for name, source in sources.items() if source["state"] == "Recording")
        zoom = sources.get("zoom", {}).get("progress", {})
        peak_level = zoom.get("peak", 0)
        peak = int(min(2.0, max(0.0, peak_level))*1000) if math.isfinite(peak_level) else 0
        folder = self.recorder.folder
        take = folder.name if folder else ""
        message = "Accepted" if command in ACTIONS else ""
        fields = (state, int(status.get("seconds", 0)), peak, mask, status.get("marks", 0))
        payload = "|".join(map(str, fields)).encode("ascii")+b"|"+safe_text(take, 64)+b"|"+safe_text(message, 32)
        result = response(0, payload)
        if command in ACTIONS:
            self.receipts[key] = (now+20, result)
        return result

    def serve(self, host, port):
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as server:
            server.bind((host, port))
            while True:
                packet, peer = server.recvfrom(64)
                reply = self.reply(packet, peer)
                if reply is not None:
                    server.sendto(reply, peer)
