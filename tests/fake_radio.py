#!/usr/bin/env python3
"""Radio stations for tests/stream_test.c: fake_radio.py <the files of tests> [address]. Prints its two ports; the second is the
station's own server, which the first only names. What was asked for goes to standard error, one path a line."""
import sys, threading, time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

HERE = Path(sys.argv[1])
MP3, AAC, TS, MP4 = ((HERE / n).read_bytes() for n in ("tone.mp3", "tone.aac", "tone_aac.ts", "tone_aac.mp4"))
if MP3[:3] == b"ID3":
    MP3 = MP3[10 + sum((b & 127) << 7 * (3 - i) for i, b in enumerate(MP3[6:10])):]
HEAD = MP4[:MP4.index(b"moof") - 4]
BODY = MP4[len(HEAD):]
ME = sys.argv[2] if len(sys.argv) > 2 else "127.0.0.1"  # the address of this computer, for a board
LONG, TOKEN = {"ts": 1.2, "m4s": 1.32}, "token=" + "t0k3n" * 48
began = time.time()
tries = {}


class Radio(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *_):
        pass

    def give(self, data, kind="text/plain", status=200, **more):
        self.send_response(status)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(data)))
        for k, v in more.items():
            self.send_header(k, v)
        self.end_headers()
        self.wfile.write(data)

    def endless(self, data, most=1 << 40):
        """At the pace of a station, with three seconds at once to begin with."""
        self.send_response(200)
        self.send_header("Connection", "close")
        self.end_headers()
        self.close_connection = True
        pace, sent, start = 20000, 0, time.time()
        while sent < most:
            if sent > pace * (time.time() - start + 3):
                time.sleep(0.02)
                continue
            at = sent % len(data)
            self.wfile.write(data[at:at + 1000])
            sent += len(data[at:at + 1000])

    def do_GET(self):
        path, _, query = self.path.partition("?")
        print(path, file=sys.stderr, flush=True)
        n = tries[path] = tries.get(path, 0) + 1
        there = f"http://{ME}:{two}"
        try:
            if path == "/live.mp3":
                self.endless(MP3)
            elif path == "/live.aac":
                self.endless(AAC)
            elif path == "/drops.mp3":  # hangs up every five seconds' worth
                self.endless(MP3, 100000)
            elif path == "/file.mp3":
                self.give(MP3, "audio/mpeg")
            elif path == "/list.pls":
                self.give(f"[playlist]\nNumberOfEntries=1\nFile1={there}/hls/master.m3u8?{TOKEN}\n".encode())
            elif path == "/stolen.pls":
                self.give(b"nothing here\n")
            elif path == "/mp4.m3u":
                self.give(f"#EXTM3U\n#EXTINF:-1,One\n{there}/mp4/live.m3u8?{TOKEN}\n".encode())
            elif path == "/away":  # to a name of the home
                self.give(b"", status=302, Location=f"http://localhost:{two}/live.mp3")
            elif path == "/on":
                self.give(b"", status=302, Location=f"{there}/live.mp3?{TOKEN}")
            elif path == "/page":
                self.give(b"<!DOCTYPE html><html><body>Sorry" + b" " * 9000, "text/html")
            elif path == "/hls/master.m3u8" and TOKEN in query:
                self.give(b'#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=146000,CODECS="mp4a.40.2"\nlow/live.m3u8?' + TOKEN.encode() + b"\n")
            elif path in ("/hls/low/live.m3u8", "/mp4/live.m3u8") and TOKEN in query:
                kind = "ts" if "hls" in path else "m4s"
                now = int((time.time() - began) / LONG[kind]) + 1000
                lines = ["#EXTM3U", "#EXT-X-TARGETDURATION:2", f"#EXT-X-MEDIA-SEQUENCE:{now - 8}"]
                if kind == "m4s":
                    lines.append('#EXT-X-MAP:URI="init.mp4"')
                lines += [f"#EXTINF:{LONG[kind]},\n{i}.{kind}?{TOKEN}" for i in range(now - 8, now)]
                self.give("\n".join(lines).encode() + b"\n")
            elif path.endswith(".ts") and TOKEN in query:
                self.give(TS, "video/mp2t") if int(path.split("/")[-1][:-3]) % 13 else self.give(b"gone", status=404)
            elif path == "/mp4/init.mp4":
                self.give(HEAD)
            elif path.endswith(".m4s"):
                self.give(BODY)
            else:
                self.give(b"no", status=403)
        except (BrokenPipeError, ConnectionResetError):
            print("left", path, file=sys.stderr, flush=True)
            self.close_connection = True


servers = [ThreadingHTTPServer((ME, 0), Radio) for _ in range(2)]
one, two = (s.server_port for s in servers)
threading.Thread(target=servers[1].serve_forever, daemon=True).start()
print(one, two, flush=True)
servers[0].serve_forever()
