#!/usr/bin/env python3
"""How well the radio knows that somebody is in the room (src/radio).

    python3 tools/radio/report.py presence/2026-12-27.csv [more days...]

A line is 10 s: time, move (mean, most), drift, line, seconds of movement of these 10, packets a second, rssi,
the camera's motion and light, the microphone's level, a hand at the panel, the owner's mark (gone, here).
The truth is the owner's marks; a hand at the panel means "here" too. For several times of holding on after
the last movement it says how often the panel would have gone dark over somebody, and how long it shone for nobody.
Nothing leaves this computer."""
import csv, pathlib, sys

KEYS = ["time", "move", "most", "drift", "line", "moved", "packets", "rssi", "camera", "light", "sound", "hand", "mark"]


def seconds(t):
    h, m, s = t.split(":")
    return int(h) * 3600 + int(m) * 60 + int(s)


def read(paths):
    rows, day = [], 0
    for p in sorted(paths):
        for r in csv.reader(pathlib.Path(p).open(encoding="utf-8")):
            if len(r) != len(KEYS):
                continue
            d = dict(zip(KEYS, r))
            d["at"] = day * 86400 + seconds(d["time"])
            for k in KEYS[1:12]:
                d[k] = float(d[k])
            rows.append(d)
        day += 1
    return rows


def judge(rows):
    """Each line's truth: True here, False gone, None not known (before the first mark, or a hand after "gone")."""
    truth = None
    for r in rows:
        if r["mark"] == "gone":
            truth = False
        elif r["mark"] == "here" or r["hand"]:
            truth = True
        r["here"] = truth
    return rows


def hold(rows, minutes, camera=False):
    last, dark, dark_n, idle, here, gone, was = None, 0, 0, 0, 0, 0, True
    for r in rows:
        if r["moved"] >= 2 or r["hand"] or (camera and r["camera"] > 3):
            last = r["at"]
        on = last is not None and r["at"] - last < minutes * 60
        if r["here"] is True:
            here += 1
            dark += not on
            dark_n += was and not on
        elif r["here"] is False:
            gone += 1
            idle += on
        was = on
    return here, gone, dark, dark_n, idle


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    rows = judge(read(sys.argv[1:]))
    if not rows:
        sys.exit("no lines in these files")
    hours = len(rows) / 360
    print(f"{hours:.1f} h of lines, {sum(r['packets'] for r in rows) / len(rows):.0f} packets a second, rssi {sum(r['rssi'] for r in rows) / len(rows):.0f}")
    for name, want in (("somebody here", True), ("nobody", False), ("not known", None)):
        part = [r for r in rows if r["here"] is want]
        if part:
            moved = sum(r["moved"] >= 2 for r in part) / len(part)
            print(f"{name:>14}: {len(part) / 360:5.1f} h, movement in {moved:.0%} of the lines, move {sum(r['move'] for r in part) / len(part):.2f}, drift {sum(r['drift'] for r in part) / len(part):.2f}")
    if not any(r["here"] is False for r in rows):
        print("no mark of leaving yet: false alarms cannot be told")
    print("\n hold, min | dark over somebody       | shone for nobody")
    for m in (3, 5, 10, 15, 30):
        here, gone, dark, n, idle = hold(rows, m)
        a = f"{n} times, {dark / 6:.0f} min of {here / 6:.0f}" if here else "-"
        b = f"{idle / 6:.0f} min of {gone / 6:.0f}" if gone else "-"
        print(f"{m:>10} | {a:<24} | {b}")


if __name__ == "__main__":
    main()
