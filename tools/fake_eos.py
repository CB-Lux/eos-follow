#!/usr/bin/env python3
"""Fake ETC Eos console for testing the Eos Follow bridge without a real console.

- OSC 1.1 over TCP (SLIP) on port 3037: answers cue list / patch queries, sends the show name,
  and runs through the cues by itself (active/pending cue, progress, text).
- sACN (E1.31) levels for universe 1 (channel N = address N), changing with every cue.
- Prints every message received from the bridge and flags anything that is NOT a read-only
  query (get / subscribe / ping) in red – the bridge must never send those.

Usage:  python3 tools/fake_eos.py [--port 3037] [--interval 10] [--sacn-target 127.0.0.1]
With --interval 0 you run the cues by hand: Enter = GO, a cue number (e.g. 12.5) = go to that cue, b = back.
Standard library only.
"""
import argparse
import random
import socket
import struct
import threading
import time
import uuid

CUES = [
    ("1", "Preshow", 5000, 5000), ("2", "House to half", 8000, 8000), ("3", "House out", 5000, 5000),
    ("10", "Battlements night", 3000, 6000), ("11", "Sentries enter", 2500, 2500), ("12", "Ghost appears", 5000, 5000),
    ("12.5", "Ghost exits", 3000, 3000), ("13", "Battlements dawn", 8000, 8000), ("20", "Throne room", 3000, 3000),
    ("21", "King's speech special", 2000, 4000), ("22", "Court exit", 6000, 6000), ("30", "Polonius & Laertes", 4000, 4000),
    ("31", "Ophelia alone", 3000, 3000), ("40", "Ghost and Hamlet", 6000, 6000), ("41", "Hamlet alone", 4000, 4000),
    ("99", "Interval", 5000, 5000),
]
UIDS = {c[0]: str(uuid.uuid5(uuid.NAMESPACE_DNS, "eosfollow-cue-" + c[0])).upper() for c in CUES}
LABELS = {1: "FOH L", 2: "FOH R", 3: "Side L", 4: "Side R", 5: "Back blue", 6: "Back blue",
          7: "Special DS", 8: "Special US", 21: "Ghost spot", 22: "Haze wash"}
SHOW = "Hamlet Demo"

RED, GREEN, DIM, RESET = "\033[31;1m", "\033[32m", "\033[2m", "\033[0m"


# ---- OSC + SLIP ----------------------------------------------------------------

def pad(b):
    return b + b"\0" * ((4 - len(b) % 4) % 4)


def osc_string(s):
    return pad(s.encode() + b"\0")


def osc_encode(address, *args):
    tags, data = ",", b""
    for a in args:
        if isinstance(a, bool):
            tags += "T" if a else "F"
        elif isinstance(a, int):
            tags += "i"
            data += struct.pack(">i", a)
        elif isinstance(a, float):
            tags += "f"
            data += struct.pack(">f", a)
        else:
            tags += "s"
            data += osc_string(str(a))
    return osc_string(address) + osc_string(tags) + data


def osc_decode(packet):
    def read_str(pos):
        end = packet.index(b"\0", pos)
        return packet[pos:end].decode(errors="replace"), (end + 4) & ~3

    address, pos = read_str(0)
    args = []
    if pos < len(packet):
        tags, pos = read_str(pos)
        for t in tags[1:]:
            if t == "i":
                args.append(struct.unpack(">i", packet[pos:pos + 4])[0]); pos += 4
            elif t == "f":
                args.append(struct.unpack(">f", packet[pos:pos + 4])[0]); pos += 4
            elif t == "s":
                s, pos = read_str(pos); args.append(s)
    return address, args


def slip(packet):
    return b"\xc0" + packet.replace(b"\xdb", b"\xdb\xdd").replace(b"\xc0", b"\xdb\xdc") + b"\xc0"


def is_allowed(address):
    return address in ("/eos/subscribe", "/eos/ping") or (
        address.startswith("/eos/get/") and not any(c in address for c in "*?[{ #"))


# ---- Console state -----------------------------------------------------------

class Console:
    def __init__(self):
        self.clients = []
        self.lock = threading.Lock()
        self.active = None       # index into CUES
        self.progress = 0.0
        self.levels = [0] * 513  # address 1..512
        self.forbidden = 0

    def broadcast(self, address, *args):
        frame = slip(osc_encode(address, *args))
        with self.lock:
            for c in list(self.clients):
                try:
                    c.sendall(frame)
                except OSError:
                    self.clients.remove(c)

    def cue_text(self, i, pct=None):
        n, label, up, _ = CUES[i]
        t = f"1/{n} {label} {up / 1000:g}"
        return t + (f" {pct}%" if pct is not None else "")

    def send_state(self):
        if self.active is None:
            return
        n = CUES[self.active][0]
        self.broadcast(f"/eos/out/active/cue/1/{n}", float(self.progress))
        self.broadcast("/eos/out/active/cue", float(self.progress))  # bare progress, must not clear the cue
        self.broadcast("/eos/out/active/cue/text", self.cue_text(self.active, int(self.progress * 100)))
        nxt = (self.active + 1) % len(CUES)
        self.broadcast(f"/eos/out/pending/cue/1/{CUES[nxt][0]}")
        self.broadcast("/eos/out/pending/cue/text", self.cue_text(nxt))

    def go(self):
        self.run_cue(0 if self.active is None else (self.active + 1) % len(CUES), "GO")

    def command(self, text):
        """One line typed by the user: empty = GO, b = back, otherwise a cue number."""
        text = text.strip().lower()
        if not text:
            self.go()
        elif text == "b":
            if not self.active:
                print("No previous cue")
            else:
                self.run_cue(self.active - 1, "BACK to")
        else:
            i = next((i for i, c in enumerate(CUES) if c[0] == text), None)
            if i is None:
                print(f"No cue {text}. Cues: {' '.join(c[0] for c in CUES)}")
            else:
                self.run_cue(i, "GO TO")

    def run_cue(self, index, verb):
        self.active = index
        n, label, up, _ = CUES[index]
        print(f"{GREEN}{verb} cue {n} – {label}{RESET}")
        random.seed(n)
        target = {ch: random.choice([0, 0, 25, 40, 65, 80, 100]) for ch in list(range(1, 11)) + [21, 22]}
        start = {ch: self.levels[ch] for ch in target}
        steps = max(1, up // 100)
        for s in range(1, steps + 1):
            f = s / steps
            self.progress = f
            for ch in target:
                pct = start[ch] / 2.55 + (target[ch] - start[ch] / 2.55) * f
                self.levels[ch] = round(pct * 2.55)
            if s % 5 == 0 or s == steps:
                self.send_state()
            time.sleep(0.1)

    def handle(self, conn, address, args):
        ok = is_allowed(address)
        if not ok:
            self.forbidden += 1
            print(f"{RED}!!! FORBIDDEN message from bridge: {address} {args}  (total {self.forbidden}){RESET}")
            return
        print(f"{DIM}<- {address} {args}{RESET}")
        send = lambda a, *x: conn.sendall(slip(osc_encode(a, *x)))
        parts = address.strip("/").split("/")
        if address == "/eos/ping":
            send("/eos/out/ping", *args)
        elif address == "/eos/subscribe":
            send("/eos/out/show/name", SHOW)
            self.send_state()
        elif parts[2:3] == ["cue"] and len(parts) == 5 and parts[4] == "count":
            send(f"/eos/out/get/cue/{parts[3]}/count", len(CUES) if parts[3] == "1" else 0)
        elif parts[2:3] == ["cue"] and len(parts) == 6 and parts[4] == "index":
            i = int(parts[5])
            if parts[3] == "1" and 0 <= i < len(CUES):
                n, label, up, down = CUES[i]
                follow = 2000 if n == "12.5" else -1
                a = [i, UIDS[n], label, up, -1, down, -1] + [-1] * 9 + ["M" if n == "10" else "", "", "", ""]
                a += [follow, -1, 0, 0, 0, 0, 0, "Haze must be up" if n == "12" else "", "Act 1" if float(n) < 30 else "Act 2"]
                send(f"/eos/out/get/cue/1/{n}/0/list/0/1", *a)  # like a real Eos: index is arg 0
        elif parts[2:3] == ["patch"] and len(parts) == 4:
            ch = int(parts[3])
            send(f"/eos/out/get/patch/{ch}/1/list/0/1", 0, f"P{ch}", LABELS.get(ch, ""), "ETC", "Source Four", ch, ch)


def serve_client(console, conn, peer):
    print(f"Bridge connected from {peer[0]}")
    with console.lock:
        console.clients.append(conn)
    buf, esc = bytearray(), False
    try:
        while True:
            data = conn.recv(4096)
            if not data:
                break
            for b in data:
                if esc:
                    buf.append(0xC0 if b == 0xDC else 0xDB if b == 0xDD else b); esc = False
                elif b == 0xDB:
                    esc = True
                elif b == 0xC0:
                    if buf:
                        try:
                            console.handle(conn, *osc_decode(bytes(buf)))
                        except Exception as e:  # malformed packet
                            print(f"{RED}bad packet: {e}{RESET}")
                    buf.clear()
                else:
                    buf.append(b)
    except OSError:
        pass
    finally:
        with console.lock:
            if conn in console.clients:
                console.clients.remove(conn)
        conn.close()
        print("Bridge disconnected")


def sacn_sender(console, target):
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_TTL, 2)
    sock.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_LOOP, 1)
    cid = uuid.uuid4().bytes
    dest = (target or "239.255.0.1", 5568)
    seq = 0
    while True:
        dmx = bytes(console.levels[1:513])
        pkt = struct.pack(">HH12s", 0x0010, 0, b"ASC-E1.17\0\0\0")
        pkt += struct.pack(">HI16s", 0x7000 | 622, 4, cid)  # PDU lengths for a full 512-slot packet
        pkt += struct.pack(">HI64sBHBBH", 0x7000 | 600, 2, b"Fake Eos".ljust(64, b"\0"), 100, 0, seq, 0, 1)
        pkt += struct.pack(">HBBHHH", 0x7000 | 523, 2, 0xA1, 0, 1, 513) + b"\0" + dmx
        sock.sendto(pkt, dest)
        seq = (seq + 1) & 0xFF
        time.sleep(0.05)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", type=int, default=3037)
    ap.add_argument("--interval", type=float, default=10, help="seconds between automatic GOs (0 = by hand: Enter = GO, cue number = go to cue, b = back)")
    ap.add_argument("--sacn-target", default=None, help="unicast sACN to this IP instead of multicast 239.255.0.1")
    a = ap.parse_args()

    console = Console()
    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind(("0.0.0.0", a.port))
    srv.listen(4)
    print(f"Fake Eos '{SHOW}' – OSC TCP on port {a.port}, sACN universe 1 -> {a.sacn_target or '239.255.0.1'}")
    print("Bridge setup: Eos IP = this computer's IP; channels 1-10, 21, 22 at addresses 1/1-1/10, 1/21, 1/22")

    def accept_loop():
        while True:
            conn, peer = srv.accept()
            threading.Thread(target=serve_client, args=(console, conn, peer), daemon=True).start()

    threading.Thread(target=accept_loop, daemon=True).start()
    threading.Thread(target=sacn_sender, args=(console, a.sacn_target), daemon=True).start()

    try:
        while True:
            if a.interval > 0:
                time.sleep(a.interval)
                console.go()
            else:
                console.command(input("Enter = GO, cue number = go to cue, b = back: "))
    except KeyboardInterrupt:
        print(f"\nForbidden messages received: {console.forbidden}")


if __name__ == "__main__":
    main()
