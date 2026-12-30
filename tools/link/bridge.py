#!/usr/bin/env python3
"""The XIAO on this computer's USB, and the panel's test build on a twin: this carries the wire between them.

    ~/.platformio/penv/bin/python tools/link/bridge.py /dev/cu.usbmodem1101 http://127.0.0.1:8081 [seconds]

The panel must be built with AGENT_TEST_HOST (env matrix-waveshare-rgb-agent-fake): /api/link/test takes what
the XIAO says and gives back what the panel says. Without a panel's address it only wakes the XIAO's USB side
and prints its frames.

BRIDGE_NET=1: a twin knows only its own made-up Wi-Fi and would tell the XIAO to join that. With this the bridge asks
for the home's Wi-Fi here, at the keyboard (the password is not shown, not kept and not printed), tells the XIAO that
one, and lets none of the twin's own pass. For what the XIAO does by the network itself: the radio, a talk."""
import struct, sys, time, urllib.request
import serial

def crc(b, c=0xFFFF):
    for x in b:
        c ^= x << 8
        for _ in range(8): c = ((c << 1) ^ 0x1021) & 0xFFFF if c & 0x8000 else (c << 1) & 0xFFFF
    return c
def pack(t, s, d=b""):
    h = bytes([t, s]) + struct.pack("<H", len(d)) + d
    return b"\xA7\x5C" + h + struct.pack("<H", crc(h))
def frames(buf):
    out = []
    while True:
        i = buf.find(b"\xA7\x5C")
        if i < 0: return out, buf[-1:]
        buf = buf[i:]
        if len(buf) < 6: return out, buf
        n = struct.unpack("<H", buf[4:6])[0]
        if n > (1032 if buf[2] in (9, 18) else 192): buf = buf[1:]; continue
        if len(buf) < n + 8: return out, buf
        if struct.unpack("<H", buf[6 + n:8 + n])[0] != crc(buf[2:6 + n]): buf = buf[1:]; continue
        out.append((buf[2], buf[3], buf[6:6 + n])); buf = buf[8 + n:]
NAME = {1: "HELLO", 2: "KNOB", 3: "TEXT", 4: "FW_ASK", 5: "FW_END"}
def show(t, s, d):
    if t == 1:
        p, can, up, rtt, bad = struct.unpack("<BHIHH", d[:11]); return f"HELLO proto {p} can {can:04x} up {up} s rtt {rtt} us bad {bad} fw {d[11:27].split(bytes(1))[0].decode()} build {d[27:35].hex()}"
    if t == 2: return "KNOB right %d left %d click %d hold %d" % struct.unpack("<4H", d)
    if t == 3: return "TEXT " + d.decode(errors="replace")
    if t == 4: return "FW_ASK %d" % struct.unpack("<I", d)
    if t == 5: return f"FW_END {'ok' if d[0] else 'refused'} {d[1:].split(bytes(1))[0].decode()}"
    if t == 8: return "SHOT kind %d id %d, %d B, %dx%d" % struct.unpack("<BBIHH", d)
    if t == 10: return "SOUND " + "".join(" .:-=+*#%@"[min(9, v // 26)] for v in d[4:36])
    if t == 6: return f"MODULE {d[0]} {d[2:14].split(bytes(1))[0].decode()} {['absent', 'working', 'FAULT'][d[1]]} {d[14:].split(bytes(1))[0].decode()}"
    if t == 7: return f"VALUES {d[0]} " + ", ".join("%s %.1f %s" % (k.split(bytes(1))[0].decode(), v, u.split(bytes(1))[0].decode()) for k, v, u in struct.iter_unpack("<8sf6s", d[1:]))
    return f"{t} {d.hex()}"
def order(part, what, arg=0, id=0): return pack(19, 0, struct.pack("<12s12sHB", part.encode(), what.encode(), arg, id))
def home_net(panel_bytes, net):
    """What the panel says, with every NET of its own (type 26) taken out and the home's put in its place, once for each."""
    fs, rest = frames(panel_bytes)
    if not any(t == 26 for t, _, _ in fs): return panel_bytes, False
    out = b"".join(pack(t, s, d) for t, s, d in fs if t != 26) + rest
    return out + net, True
def ask_net():
    import getpass
    ssid = input("The home's Wi-Fi, its name: ").strip(); pw = getpass.getpass("Its password (not shown): ")
    return pack(26, 0, struct.pack("<33s65s", ssid.encode()[:32], pw.encode()[:64]))
def main():
    import os
    net = ask_net() if os.environ.get("BRIDGE_NET") else None
    port, panel, secs = sys.argv[1], sys.argv[2] if len(sys.argv) > 2 and sys.argv[2] != "-" else None, float(sys.argv[3]) if len(sys.argv) > 3 else 20
    s = serial.Serial(port, 115200, timeout=0.02); buf, last, t0, woke, heard = b"", None, time.time(), 0, 0
    while time.time() - t0 < secs:
        # Its USB side sleeps until a good frame comes, and sleeps again after a restart: a FW_ASK it will ignore
        # wakes it (a WELCOME would tell a new firmware on trial that a panel has answered).
        try:
            if time.time() - woke > 1 and time.time() - heard > 1.5 or not panel and time.time() - woke > 1:
                s.write(pack(16, 0, struct.pack("<BBI", 1, 0, 0)) if not panel else pack(4, 0, bytes(4))); woke = time.time()
            got = s.read(4096)
        except (serial.SerialException, OSError):
            print(f"{time.time() - t0:6.2f} (USB went away)", flush=True); got = b""; s.close(); time.sleep(1)
            while time.time() - t0 < secs:
                try: s = serial.Serial(port, 115200, timeout=0.02); break
                except (serial.SerialException, OSError): time.sleep(0.5)
            continue
        if got: heard = time.time()
        if got:
            fs, buf = frames(buf + got)
            for f in fs:
                line = show(*f)
                if f[0] != 4 and line != last: print(f"{time.time() - t0:6.2f} {line}", flush=True)
                last = line
        if panel:
            r = urllib.request.urlopen(urllib.request.Request(panel + "/api/link/test", data=("hex=" + got.hex()).encode()), timeout=20).read().decode()
            if r:
                b = bytes.fromhex(r)
                if net:
                    b, told = home_net(b, net)
                    if told: print(f"{time.time() - t0:6.2f} (the home's Wi-Fi told to the XIAO in place of the twin's)", flush=True)
                s.write(b)
if __name__ == "__main__": main()
