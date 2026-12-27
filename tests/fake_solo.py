"""A stand-in for a SOLO server: pairing, songs, sound, covers and songs being made, as the real one answers.

Prints the port it listens on and its process number, then serves until killed. Every value is made up.
"""
import base64
import json
import os
import re
import sys
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

HERE = os.path.dirname(os.path.abspath(__file__))
TONE = open(os.path.join(HERE, "tone.mp3"), "rb").read()
COVER = open(os.path.join(HERE, "cover.jpg"), "rb").read()
PASSWORD, CODE, TOKEN = "open sesame", "Code-from_the-page", "t" * 43
TAG = 90000  # a cover inside the file, larger than what is needed to begin
TAGGED = b"ID3\3\0\0" + bytes([TAG >> 21 & 127, TAG >> 14 & 127, TAG >> 7 & 127, TAG & 127]) + b"\xff\xfb" * (TAG // 2) + TONE
PLAIN_RATE = 22050


def song(sid, title, seconds, **more):
    return {"id": sid, "title": title, "artist": "Nobody", "tags": "a, \"b\"", "duration": seconds, "cover": True,
            "cover_version": 3, "liked": False, "added": 1.5, "source": "suno", "lyrics": False, "shared": False, **more}


SONGS = [song("suno-tagged", "꼬리표가 큰 곡", 3.1), song("breaks", "Breaks \"twice\"", 3.0, liked=True),
         song("packed one", "M4A", 12.0, cover=False), song("gone", "Not there", 5), song("x" * 90, "Too long a name", 5)]
state = {"breaks": 0, "jobs": [], "looks": 0, "codes": {CODE}, "orders": [], "pages": 0}


class Solo(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *_):
        pass

    def answer(self, status, body, kind="application/json", cut=None, **headers):
        data = body if isinstance(body, bytes) else json.dumps(body, ensure_ascii=False).encode()
        self.send_response(status)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(data)))
        for name, value in headers.items():
            self.send_header(name.replace("_", "-"), value)
        self.end_headers()
        self.wfile.write(data if cut is None else data[:cut])
        if cut is not None:
            self.close_connection = True

    def sound(self, data, breaks=False):
        first = int((re.match(r"bytes=(\d+)-", self.headers.get("Range", "")) or [0, 0])[1])
        if first >= len(data):
            return self.answer(416, b"")
        cut = None
        if breaks and state["breaks"] < 2:
            state["breaks"] += 1
            cut = 7001
        self.answer(206 if first else 200, data[first:], "audio/mpeg", cut)

    def allowed(self):
        return self.headers.get("Authorization") == "Bearer " + TOKEN

    def do_GET(self):
        path = self.path
        if path == "/seen":
            return self.answer(200, {"orders": state["orders"], "breaks": state["breaks"]})
        if not self.allowed():
            return self.answer(401, {"detail": "no"})
        if path == "/api/tracks":
            return self.answer(200, SONGS)
        if path == "/api/themes":
            return self.answer(200, [{"id": "cafe", "name": "카페", "instrumental": False, "duration": None}])
        if path == "/api/jobs":
            state["looks"] += 1
            for job in state["jobs"]:
                if job["status"] == "making":
                    job["progress"] = round(job["progress"] + 0.4, 3)
                    job["heard"] = 12.5
                    if job["progress"] > 1:
                        job.update(status="done", progress=1.0, track="made")
                        SONGS.insert(0, song("made", job["title"], 3))
                elif job["status"] == "queued":
                    job["status"] = "making"
            return self.answer(200, state["jobs"] + [{"id": "s1", "kind": "suno", "status": "done"}])
        if path == "/api/audio/suno-tagged":
            return self.sound(TAGGED)
        if path == "/api/audio/breaks":
            return self.sound(TONE, breaks=True)
        if path == "/api/audio/packed%20one":
            return self.sound(b"\0\0\0\x20ftypM4A " + bytes(5000))
        if path.startswith("/api/pcm/packed%20one/"):
            piece = int(path.rsplit("/", 1)[1])
            if piece > 1:
                return self.answer(404, {})
            one = (1000 + piece).to_bytes(2, "little")
            return self.answer(200, one * (PLAIN_RATE * (10 if piece == 0 else 2)), "application/octet-stream")
        if path == "/api/cover/suno-tagged":
            return self.answer(200, COVER, "image/jpeg")
        self.answer(404, {"detail": "no"})

    def do_POST(self):
        body = json.loads(self.rfile.read(int(self.headers.get("Content-Length", 0))) or b"{}")
        if self.path == "/api/pair/claim":
            if body["code"] not in state["codes"]:
                return self.answer(400, {"detail": "no", "code": "pair.invalid"})
            state["codes"].discard(body["code"])
            return self.answer(200, {"id": "d", "name": body["name"], "token": TOKEN})
        if self.path == "/api/pair":
            if self.headers.get("Authorization") != "Basic " + base64.b64encode(("solo:" + PASSWORD).encode()).decode():
                return self.answer(401, {"detail": "no"})
            state["codes"].add("fresh")
            return self.answer(200, {"server": "x", "code": "fresh", "expires": 1})
        if not self.allowed():
            return self.answer(401, {"detail": "no"})
        if self.path == "/api/make":
            state["orders"].append(body)
            state["jobs"].insert(0, {"id": "0123456789ab", "kind": "make", "status": "queued", "title": body["idea"], "progress": 0.0,
                                     "detail": "", "heard": 0.0})
            return self.answer(200, {"id": "0123456789ab", "ids": ["0123456789ab"]})
        if self.path == "/api/like/suno-tagged":
            SONGS[0]["liked"] = not SONGS[0]["liked"]
            return self.answer(200, {"liked": SONGS[0]["liked"]})
        self.answer(404, {"detail": "no"})


ThreadingHTTPServer.handle_error = lambda *_: None  # connections are cut on purpose
server = ThreadingHTTPServer(("127.0.0.1", int(sys.argv[1]) if len(sys.argv) > 1 else 0), Solo)
print(server.server_address[1], os.getpid(), flush=True)
server.serve_forever()
