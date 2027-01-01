"""A stand-in for the hub: the pairing, session and retro endpoints as the real one answers them.

Prints the port it listens on, then serves until killed. Every value is made up.
"""
import hashlib
import json
import os
import struct
import sys
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse

ACCESS_KEY = "fake-access-key-" + "a" * 27
POLLS_BEFORE_APPROVAL = 3
CART = b"\0asm\1\0\0\0" + bytes(500)
SMALL = bytes(range(256)) * 128          # 32 KB
SLOW = b"\x5a" * (64 * 1024)

state = {"secret": None, "polls": 0, "delivered": False, "requests": 0,
         "words": lambda: os.listdir(sys.argv[1])}


def game(system, number, name, file, size, **extra):
    gid = "%s-%010x" % (system, number)
    return {"id": gid, "name": name, "system": system, "file": file, "size": size,
            "romUrl": "/api/retro/games/%s/rom" % gid,
            # Fields the device does not read, so the reader has something to step over.
            "bezel": {"kind": "none", "hasBezel": False, "note": "a \"quoted\" {brace]"},
            "install": {"rom": "roms/%s/%s" % (system, file), "extras": []}, **extra}


GAMES = {
    "gb": [
        game("gb", 1, "작은 게임", "small.gb", len(SMALL)),
        game("gb", 2, "느린 게임", "slow.gb", len(SLOW)),
        game("gb", 3, "압축 게임", "packed.zip", 1000),
        game("gb", 4, "꺼진 게임", "off.gb", 1000, coreOff=True),
        game("gb", 5, "나쁜 이름", "../escape.gb", 1000),
    ],
    "gbc": [game("gbc", 6, "Colour: test", "Colour: test?.gbc", len(SMALL))],
}


class Hub(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *args):
        pass

    def date_time_string(self, timestamp=None):
        return "Sat, 26 Dec 2026 04:52:14 GMT"

    def reply(self, status, body, kind="application/json; charset=utf-8"):
        data = body if isinstance(body, bytes) else json.dumps(body, ensure_ascii=False).encode()
        self.send_response(status)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def listed(self, body):
        """A list with its ETag, or 304. What was answered goes on record for the test."""
        if "games" in body and "more" in state["words"]():
            body["games"], body["total"] = body["games"] + [game("gb", 9, "새 게임", "new.gb", 4096)], body["total"] + 1
        data = json.dumps(body, ensure_ascii=False).encode()
        etag = 'W/"%s"' % hashlib.sha1(data).hexdigest()
        same = self.headers.get("If-None-Match") == etag
        with open(sys.argv[1] + "/asked", "a") as f:
            f.write("304\n" if same else "200\n")
        self.send_response(304 if same else 200)
        self.send_header("ETag", etag)
        if not same:
            self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        if not same:
            self.wfile.write(data)

    def pending(self):
        host = self.headers["Host"]
        return {"status": "pending", "passwordOnly": True, "pairUrl": "http://%s/pair/%s" % (host, "t" * 43),
                "pairCode": "ABCD2345", "expiresAt": int(time.time() * 1000) + 600000}

    def device_ok(self):
        key = self.headers.get("X-Device-Key", "")
        return len(key) == 64 and all(c in "0123456789ABCDEF" for c in key)

    def paired(self):
        return self.device_ok() and self.headers.get("X-Access-Key") == ACCESS_KEY

    def speech(self, wav):
        """Answers with what arrived, so the test can see the sound came through whole."""
        if not self.paired():
            return self.reply(401, {"error": "no-credentials"})
        good = (self.headers["Content-Type"] == "audio/wav" and wav[:4] == b"RIFF" and wav[8:16] == b"WAVEfmt "
                and struct.unpack("<HHIIHH", wav[20:36]) == (1, 1, 16000, 32000, 2, 16)
                and struct.unpack("<I", wav[4:8])[0] == len(wav) - 8 and struct.unpack("<I", wav[40:44])[0] == len(wav) - 44)
        if not good:
            return self.reply(400, {"error": "bad", "code": "bad_audio"})
        if len(wav) - 44 > 480000:
            return self.reply(413, {"error": "long", "code": "audio_too_long"})
        if not any(wav[44:]):
            return self.reply(422, {"error": "empty", "code": "empty_audio"})
        self.reply(200, {"text": "들은 말 %d" % ((len(wav) - 44) // 2)})

    def stalled(self, body):
        """The first hundred bytes, and of the rest nothing at all however often it is asked for."""
        part = self.headers.get("Range", "")
        start = int(part[6:-1]) if part else 0
        state["stalled"] = True
        self.send_response(206 if start else 200)
        self.send_header("Content-Length", str(len(body) - start))
        self.end_headers()
        self.wfile.write(b"" if start else body[:100])
        self.close_connection = True

    def broken_off(self, body, always):
        """A hundred bytes of what was asked for, then the line goes dead. Not `always`: only the first time, and from then on
        all of it whatever part is asked for."""
        part = self.headers.get("Range", "")
        start = int(part[6:-1]) if always and part else 0
        cut = always or not part
        self.send_response(206 if start else 200)
        self.send_header("Content-Length", str(len(body) - start))
        if start:
            self.send_header("Content-Range", "bytes %d-%d/%d" % (start, len(body) - 1, len(body)))
        self.end_headers()
        if cut and not always:
            state["firsts"] = state.get("firsts", 0) + 1
            cut = state["firsts"] == 1
        self.wfile.write(body[start:start + 100] if cut else body[start:])
        self.close_connection = True

    def in_pieces(self, body, other):
        """A part of what is asked for and the line goes dead, again and again. With `other` the file is another one from the
        second time on, as long as the first and comes whole."""
        state["swaps"] = state.get("swaps", 0) + (1 if other else 0)
        now = other if other and state["swaps"] > 1 else body
        etag = 'W/"%s"' % hashlib.sha1(now).hexdigest()
        part = self.headers.get("Range", "")
        start = int(part[6:-1]) if part and self.headers.get("If-Range", etag) == etag else 0
        with open(sys.argv[1] + "/ranges", "a") as f:
            f.write("%d %d\n" % (int(part[6:-1]) if part else 0, start))
        self.send_response(206 if start else 200)
        self.send_header("ETag", etag)
        self.send_header("Content-Length", str(len(now) - start))
        self.end_headers()
        self.wfile.write(now[start:] if now is other else now[start:start + max(7000, len(now) // 5)])
        self.close_connection = True

    def voice(self, asked):
        """`blocks` blocks of sound, each beginning with its number; "slow" ones a moment apart, "cut" ends too soon."""
        if not self.paired():
            return self.reply(401, {"error": "no-credentials"})
        if asked["text"] == "none" or asked["lang"] != "ko":
            return self.reply(503, {"error": "reading aloud is not set up", "code": "not_configured"})
        how, blocks = asked["text"].split()
        self.send_response(200)
        self.send_header("Content-Type", "audio/wav")
        self.send_header("Content-Length", str(60 + int(blocks) * 256 + (1000 if how == "cut" else 0)))
        self.end_headers()
        try:
            self.wfile.write(b"RIFF" + bytes(56))
            for i in range(int(blocks)):
                self.wfile.write(struct.pack("<hBB", i + 1, 0, 0) + bytes(252))
                if how == "slow":
                    self.wfile.flush()
                    time.sleep(0.02)
        except OSError:
            pass
        self.close_connection = True

    def do_POST(self):
        raw = self.rfile.read(int(self.headers["Content-Length"]))
        if urlparse(self.path).path == "/api/device/chat":
            asked = json.loads(raw)
            said = asked.get("history", [])
            return self.reply(200, {"reply": "%s|%d|%s" % (asked["message"], len(said), "/".join("%s:%s" % (t["role"], t["text"]) for t in said)[-60:])})
        if urlparse(self.path).path == "/api/device/speech":
            return self.speech(raw)
        if urlparse(self.path).path == "/api/device/voice":
            return self.voice(json.loads(raw))
        body = json.loads(raw)
        if urlparse(self.path).path != "/api/pair/request":
            return self.reply(404, {"error": "not found"})
        secret = body.get("pairSecret", "")
        if len(body.get("deviceKey", "")) != 64 or len(secret) != 64 or body.get("platform") != "esp32":
            return self.reply(400, {"error": "invalid"})
        state.update(secret=secret, polls=0, requests=state["requests"] + 1)
        self.reply(200, self.pending())

    def do_GET(self):
        url = urlparse(self.path)
        query = parse_qs(url.query)
        if url.path == "/api/pair/status":
            if self.headers.get("X-Pair-Secret") != state["secret"]:
                return self.reply(409, {"error": "pairSecret mismatch"})
            state["polls"] += 1
            if state["polls"] < POLLS_BEFORE_APPROVAL:
                return self.reply(200, self.pending())
            out = {"status": "approved", "passwordOnly": True}
            if not state["delivered"]:
                state["delivered"] = True
                out.update(accessKey=ACCESS_KEY, libraryUrl="http://example.com")
            return self.reply(200, out)
        if not self.paired():
            return self.reply(401, {"error": "no-credentials"})
        if url.path == "/api/session":
            return self.reply(200, {"token": "cfs_fake", "expiresAt": 0})
        if url.path == "/api/retro/games":
            games = GAMES.get(query["system"][0], []) if "system" in query else [g for s in GAMES.values() for g in s]
            page, size = int(query.get("page", ["1"])[0]), 2  # smaller than asked, so paging is exercised
            size = max(size, int(query["pageSize"][0]))
            return self.listed({"total": len(games), "page": page, "pageSize": size,
                                "games": games[(page - 1) * size:page * size]})
        if url.path == "/api/retro/games/gb-0000000001/rom" and "pieces" in state["words"]():
            return self.in_pieces(SMALL, None)
        if url.path == "/api/retro/games/gb-0000000001/rom" and "swapped" in state["words"]():
            return self.in_pieces(b"\xee" * len(SMALL), SMALL)
        if url.path == "/api/retro/games/gb-0000000001/rom" and "dead" in state["words"]():
            with open(sys.argv[1] + "/ranges", "a") as f:
                f.write("dead\n")
            return self.reply(503, {"error": "busy"})
        if url.path == "/api/retro/games/gb-0000000001/rom" or url.path == "/api/retro/games/gbc-0000000006/rom":
            return self.reply(200, SMALL, "application/octet-stream")
        if url.path == "/api/retro/games/gb-0000000002/rom":
            self.send_response(200)
            self.send_header("Content-Length", str(len(SLOW)))
            self.end_headers()
            try:
                for at in range(0, len(SLOW), 1024):
                    self.wfile.write(SLOW[at:at + 1024])
                    self.wfile.flush()
                    time.sleep(0.1)
            except (BrokenPipeError, ConnectionResetError):
                pass
            return
        if url.path == "/api/homebrew":
            if "sleeps" in state["words"]():
                time.sleep(4)
            # "newer": the file is another version already, and the list says so from the second look on.
            state["looks"] = state.get("looks", 0) + 1 if "newer" in state["words"]() else 0
            return self.listed({"homebrew": ([NEWER] if state["looks"] > 1 else []) + APPS})
        if url.path.startswith("/api/homebrew/m-") and url.path.endswith("/download"):
            if "4444" in url.path and "newer" in state["words"]():
                return self.reply(200, NEW_FIRM, "application/octet-stream")
            if "4444" in url.path and "stalls" in state["words"]():
                return self.stalled(CART)
            if "4444" in url.path and state.pop("stalled", False) and self.headers.get("Range") == "bytes=100-":
                open(os.path.join(sys.argv[1], "went-on"), "w").close()
            if "4444" in url.path and ("cuts" in state["words"]() or "whole" in state["words"]()):
                return self.broken_off(CART, "cuts" in state["words"]())
            if "7777" in url.path and "pieces" in state["words"]():
                return self.in_pieces(FOIL, None)
            if "7777" in url.path:
                return self.reply(200, FOIL, "application/octet-stream")
            return self.reply(200, CART + (b"2" if "2222" in url.path else b""), "application/octet-stream")
        self.reply(404, {"error": "no such game"})


def app(digit, name, kind, file, body, platform="esp32", **extra):
    digest = hashlib.sha256(body).hexdigest()
    return {"id": "m-" + digit * 12, "platform": platform, "kind": kind, "name": name, "file_name": file, "size": len(body), "hash": digest,
            "description": "설명 " + name, "version": "1." + digit, "author": "누군가", "chip": None, "votes": {"up": int(digit, 16), "down": 0},
            "released_at": "2026-12-0%sT00:00:00.000Z" % digit, "files": [], "icon_url": None, **extra}


FOIL = b"FOILAPP1" + bytes(range(256)) * 1200  # more than a cartridge may be
OLD = {"released_at": "2026-11-01T00:00:00.000Z", "votes": {"up": 0, "down": 0}}

APPS = [app("1", "Snake", "wasm", "cart.wasm", CART), app("2", "가나 게임", "wasm", "cart.wasm", CART + b"2"),
        app("3", "Bad sum", "wasm", "bad.wasm", CART, hash="0" * 64, category="life"), dict(app("4", "Firm", "firmware", "firm.bin", CART, chip="esp32s3"), changes=[{"version": "1.9", "text": "가나\n둘째"}, {"version": "", "text": "x"}, {"version": "1.8", "text": "첫 판"}]),
        app("5", "Too big", "wasm", "big.wasm", bytes(256 * 1024 + 1)), app("6", "Switch app", "app", "x.nro", CART, platform="switch"),
        app("7", "Whole glass", "foil", "game.foil", FOIL, **OLD, category="life"), app("c", "Tablet only", "foil", "game.foil", FOIL, **OLD, category="life", chip="esp32p4"), app("8", "Too much", "foil", "game.foil", FOIL, **{**OLD, "size": 3 << 30}),
        app("9", "Not one", "foil", "game.bin", FOIL, **OLD), app("a", "Night song", "music", "night.opus", CART, votes={"up": 1, "down": 0}, released_at="2026-12-09T00:00:00.000Z"),
        app("b", "No song", "music", "night.exe", CART, votes={"up": 1, "down": 0}, released_at="2026-12-09T00:00:00.000Z")]

NEW_FIRM = CART[:-1] + b"n"  # as long as the old one
NEWER = dict(app("4", "Firm", "firmware", "firm.bin", NEW_FIRM, chip="esp32s3"), version="1.9")

server = ThreadingHTTPServer(("127.0.0.1", 0), Hub)
print(server.server_address[1], flush=True)
sys.stderr = open("/dev/null", "w")
server.serve_forever()
