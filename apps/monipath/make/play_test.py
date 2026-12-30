#!/usr/bin/env python3
"""Walks every letter with a made-up finger:  play_test.py <player> <monipath.foil> <folder for pictures> [lying|standing]

The roads are read out of main.c, so the finger goes where a child would. Fails when a letter does not end."""
import math, re, struct, subprocess, sys, tempfile
from pathlib import Path

player, app, out, way = sys.argv[1], sys.argv[2], Path(sys.argv[3]), sys.argv[4]
lies = way == "lying"
W, H = (1024, 600) if lies else (600, 1024)
src = (Path(__file__).resolve().parents[1] / "main.c").read_text()
shapes = {int(n): [int(v) for v in body.split(",")] for n, body in re.findall(r"\bG(\d+)\[\] = \{([-\d, ]+)\}", src)}
side, bx, by = (540, 104, 30) if lies else (560, 20, 100)
k, x0, y0 = side * .84 / 100, bx + side * .08, by + side * .12


def strokes(i):
    out, cur = [], []
    for v in shapes[i][:-1]:
        if v == -1:
            if cur == [0]:
                cy, r = (50, 34) if i == 7 else (66, 23)
                out.append([(50 - math.sin(a * math.tau / 60) * r, cy - math.cos(a * math.tau / 60) * r) for a in range(61)])
            else:
                out.append(list(zip(cur[::2], cur[1::2])))
            cur = []
        else:
            cur.append(v)
    return [[(x0 + x * k, y0 + y * k) for x, y in s] for s in out]


def drag(points, pace):
    for (ax, ay), (bx_, by_) in zip(points, points[1:]):
        n = max(1, round(math.hypot(bx_ - ax, by_ - ay) / pace))
        for j in range(n):
            yield ax + (bx_ - ax) * j / n, ay + (by_ - ay) * j / n
    for _ in range(3):
        yield points[-1]


def play(kind, i):
    """One of the four plays, the way a hand would do it."""
    if kind == 0:
        for row in range(6):
            xs = range(40, side - 39, 24)
            script.extend(f"{bx + x} {by + 50 + row * (side - 100) // 5}" for x in (xs if row % 2 == 0 else reversed(xs)))
    elif kind == 1:
        for turn in range(26):
            for n in range(9):
                script.extend([f"{bx + side // 6 + n % 3 * side // 3} {by + side // 6 + n // 3 * side // 3 + 14}", "- 2"])
                if turn == 1 and n == 3:
                    script.append(f"shot {way}-pop{i}")
    elif kind == 2:
        ex, ey = bx + side - 184 - 30 + 92, by + side // 2
        for n in range(5):
            script.extend(f"{x:.0f} {y:.0f}" for x, y in drag([(bx + 36 + n % 2 * 110 + 48, by + 76 + n * 84 + 48), (ex, ey)], 14))
            if n == 2:
                script.append(f"shot {way}-feed{i}")
            script.append("- 22")
    else:
        for n in range(34):
            xs = range(40, side - 39, 26)
            script.extend(f"{bx + x} {by + side - 90}" for x in (xs if n % 2 == 0 else reversed(xs)))
            if n == 6:
                script.append(f"shot {way}-catch{i}")


script = ["- 2", "mark opening", "- 60", f"shot {way}-village", "mark village"]
press = lambda x, y: script.extend([f"{x} {y}"] * 2 + ["- 2"])
tile, tx, ty = (88, 380, 100) if lies else (80, 20, 100)
NAME = ("rub", "pop", "feed", "catch")
press(tx + tile // 2 - 7, ty + tile // 2 - 7)
for i in range(24):
    script += ["- 12", "mark entering"] if i < 4 else ["- 12"]
    for s, points in enumerate(strokes(i)):
        path = list(drag(points, (9, 16, 28)[i % 3]))
        for j, (x, y) in enumerate(path):
            script.append(f"{round(x + 14 * math.sin(j / 5))} {round(y + 14 * math.cos(j / 7))}")
            if j == len(path) // 2 and (s == len(strokes(i)) - 1):
                script.append(f"shot {way}-{i:02}")
        script.append("- 16")
    script += ["mark walking"] if i < 4 else []
    script.append("- 330")
    script += ["mark cheering", f"shot {way}-{i:02}-play"] if i < 4 else []
    play(i % 4, i)
    if i % 4 == 0:
        script.append(f"shot {way}-rub{i}")
    script += [f"mark {NAME[i % 4]}"] if i < 4 else []
    script += ["- 420"]
    if i < 8:
        script += [f"shot {way}-{i:02}-done", "mark -", "- 60", "mark dancing"]
    if i < 23:
        press(*((790, 518) if lies else (500, 738)))
# Home, then the first letter again: only the letter is there now, and a finger that runs away is told so.
press(*((52, 146) if lies else (536, 50)))
script += ["- 30", f"shot {way}-village-after"]
press(tx + tile // 2 - 7, ty + tile // 2 - 7)
x, y = strokes(0)[0][0]
script += ["- 12", f"{x:.0f} {y:.0f}", f"{x + 60:.0f} {y:.0f}", f"{x + 60:.0f} {y + 180:.0f}", "- 3", f"shot {way}-slip", f"turn {H} {W}", "- 3", f"shot {way}-turned"]

out.mkdir(parents=True, exist_ok=True)
with tempfile.TemporaryDirectory() as tmp:
    r = subprocess.run([player, app, f"{tmp}/save", str(W), str(H), str(out)], input="\n".join(script) + "\n", text=True, capture_output=True)
    print(way, r.stdout.strip(), r.stderr.strip()[-300:])
    files = list(Path(tmp).iterdir())
    data = files[0].read_bytes() if files else b""
magic, fish, last = struct.unpack("<3i", data[:12]) if len(data) >= 36 else (0, 0, 0)
walked = list(data[12:36])
print(way, "fish", fish, "walked", walked)
sys.exit(r.returncode or walked != [1] * 24 or fish != 24)
