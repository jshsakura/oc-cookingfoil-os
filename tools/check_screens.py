#!/usr/bin/env python3
"""Checks that the device shows what is expected.

The same finger presses go to the device (over its serial port) and to the PC build of
the same interface. For each screen the device hands back what it really sent to its
panel, and the proved checker `tools/screenproof` counts, inside the round glass:
  blank  places that never got a colour (0 means the picture fills the screen)
  wrong  places whose colour is not the one the PC build drew

  tools/check_screens.py --host <foil_host> --data <folder with games/> [--fresh] [--out DIR]

`--fresh` writes the folder to the device's storage first (everything on it is replaced),
so that both sides start from the same games and settings. Without it the device keeps
what it has, and screens that show settings may differ.
What is not proved: this script (it unpacks the pictures and decides which places are
inside the circle), the device's copy of what it sent, and the panel itself.
"""
import argparse, base64, json, pathlib, shutil, struct, subprocess, sys, tempfile, time, zlib

import serial

HERE = pathlib.Path(__file__).resolve().parent
SIDE = 466
# rows of colours, then rows of the bits that say which places got one
ROWS = SIDE + -(-((SIDE * SIDE + 7) // 8) // (SIDE * 2))
# name, lines for both sides, whether the colours are compared (a running game is not: it does not stand still)
SCREENS = [
    ("home", ["freeze 12 34 80 0"], True),
    ("menu", ["home"], True),
    ("clock", ["tap 233 233"], True),
    ("settings", ["home", "home", "tap 233 381"], True),
    ("home-again", ["home", "home"], True),
    ("detail", ["tap 233 196"], True),
    ("play", ["tap 233 338", "wait 2500"], False),
    ("pause", ["home"], True),
    ("after-leaving", ["tap 233 350", "wait 800"], True),
    ("saves", ["home", "tap 381 233"], True),
    ("store-offline", ["home", "tap 233 83"], True),
]


class Device:
    def __init__(self, port):
        self.line = serial.Serial(port, 115200, timeout=0.2)

    def restart(self):
        self.line.dtr = False
        self.line.rts = True
        time.sleep(0.2)
        self.line.rts = False
        self.until("READY", 20)

    def until(self, word, seconds):
        """The whole lines up to the first that starts with `word`."""
        end, kept, part = time.time() + seconds, [], b""
        while time.time() < end:
            part += self.line.read(65536)
            *whole, part = part.split(b"\n")
            for raw in whole:
                text = raw.decode("utf-8", "replace").strip()
                if text:
                    kept.append(text)
                if text.startswith(word):
                    return kept
        raise SystemExit(f"the device did not say {word}")

    def say(self, text):
        self.line.write((text + "\n").encode())
        time.sleep(0.35)

    def screen(self):
        self.line.reset_input_buffer()
        self.line.write(b"stat\n")
        words = self.until("STAT", 5)[-1].split()
        return dict(w.split("=", 1) for w in words[1:] if "=" in w)["screen"]

    def picture(self):
        """What reached the panel: colours as (r, g, b) and whether each place got any."""
        self.say("shot")
        time.sleep(0.8)
        rows, ask = {}, "dump"
        for _ in range(8):
            self.line.reset_input_buffer()
            self.line.write((ask + "\n").encode())
            for text in self.until("SHOT END", 30):
                # A row that was damaged on the way fails its checksum and is asked for again.
                bits = text.split(" ")
                if bits[0] != "R" or len(bits) != 4 or not bits[1].isdigit():
                    continue
                try:
                    data = base64.b64decode(bits[3], validate=True)
                except ValueError:
                    continue
                if f"{zlib.crc32(data):08x}" == bits[2]:
                    rows[int(bits[1])] = data
            missing = [i for i in range(ROWS) if i not in rows]
            if not missing:
                break
            ask = f"row {missing[0]}"
        else:
            raise SystemExit("the picture did not arrive whole")
        colours = b"".join(rows[i] for i in range(SIDE))
        sent = b"".join(rows[i] for i in range(SIDE, ROWS))
        return struct.unpack(f">{SIDE * SIDE}H", colours), sent


def parts(colour):
    return colour >> 11, (colour >> 5) & 63, colour & 31


def judge(proof, seen, sent, want, slack, compare):
    words = [SIDE * SIDE, slack]
    for y in range(SIDE):
        for x in range(SIDE):
            at = y * SIDE + x
            dx, dy = 2 * x + 1 - SIDE, 2 * y + 1 - SIDE
            inside = 1 if dx * dx + dy * dy <= SIDE * SIDE else 0
            got = (sent[at >> 3] >> (at & 7)) & 1
            words += [inside, got, *parts(seen[at]), *parts(want[at] if compare else seen[at])]
    out = subprocess.run([proof], input=struct.pack(f"<{len(words)}I", *words), capture_output=True)
    if out.returncode != 0:
        raise SystemExit("the checker refused its input")
    return json.loads(out.stdout)


def save_png(path, colours):
    rows = bytearray()
    for c in colours:
        r, g, b = parts(c)
        rows += bytes((r * 255 // 31, g * 255 // 63, b * 255 // 31))
    path.write_bytes(b"P6 %d %d 255\n" % (SIDE, SIDE) + rows)


def main():
    ask = argparse.ArgumentParser()
    ask.add_argument("--port", default="/dev/ttyACM0")
    ask.add_argument("--host", required=True)
    ask.add_argument("--data", required=True)
    ask.add_argument("--proof", default=str(HERE / "screenproof" / "screenproof"))
    ask.add_argument("--slack", type=int, default=0)
    ask.add_argument("--fresh", action="store_true")
    ask.add_argument("--out")
    args = ask.parse_args()
    out = pathlib.Path(args.out) if args.out else None
    if out:
        out.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory() as temp:
        temp = pathlib.Path(temp)
        start = temp / "start"
        (start / "games").mkdir(parents=True)
        for game in sorted(pathlib.Path(args.data, "games").iterdir()):
            shutil.copy(game, start / "games")
        if args.fresh:
            subprocess.run(["bash", str(HERE / "storage.sh"), str(start), args.port], check=True, stdout=subprocess.DEVNULL)
            for extra in ("saves", "config"):
                shutil.rmtree(start / extra, ignore_errors=True)
        host = subprocess.Popen([args.host, "--round", "--data", str(start), "--commands"], stdin=subprocess.PIPE,
                                stdout=subprocess.PIPE, text=True)
        device = Device(args.port)
        device.restart()

        failed = 0
        for name, lines, compare in SCREENS:
            for text in lines:
                host.stdin.write(text + "\n")
                if text.startswith("wait "):
                    time.sleep(int(text[5:]) / 1000)
                else:
                    device.say(text)
            file = temp / f"{name}.raw"
            host.stdin.write(f"wait 400\nsave {file}\n")
            host.stdin.flush()
            said = host.stdout.readline().strip()
            if not said.startswith("saved"):
                raise SystemExit(f"the PC build said: {said}")
            raw = file.read_bytes()
            want = struct.unpack(f"<{SIDE * SIDE}H", raw[4:])
            seen, sent = device.picture()
            on_device, on_host = device.screen(), said.split("screen=")[1]
            counts = judge(args.proof, seen, sent, want, args.slack, compare)
            good = on_device == on_host and counts["blank"] == 0 and counts["wrong"] == 0
            failed += not good
            print(f"{name:14} device={on_device:7} pc={on_host:7} seen={counts['seen']} blank={counts['blank']} "
                  f"wrong={counts['wrong'] if compare else '-'}  {'ok' if good else 'WRONG'}", flush=True)
            if out:
                save_png(out / f"{name}-device.ppm", seen)
                save_png(out / f"{name}-pc.ppm", want)
        host.stdin.close()
        host.wait()
    print("FAILED" if failed else "the device shows what is expected")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
