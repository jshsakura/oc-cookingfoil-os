"""A site with news for feed_test.c: a page that names its feed, a feed that moved, one that is slow to exist, and pictures."""
import io
import os
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
PICTURE = io.BytesIO()
Image.open(os.path.join(HERE, "cover.jpg")).save(PICTURE, "WEBP")
WEBP = PICTURE.getvalue()
asked = {}

def item(n, base):
    return f"""<item><title><![CDATA[글 {n}]]></title><link>{base}/{n}/</link><pubDate>Sun, {27 - n:02d} Dec 2026 06:00:00 GMT</pubDate>
<description>요약 {n}</description><media:content url="{base}/content/images/2026/12/{n}.webp" medium="image"/>
<content:encoded><![CDATA[<p>본문 {n}</p>{'<p>길게</p>' * 2000}]]></content:encoded></item>"""

class Site(BaseHTTPRequestHandler):
    def log_message(self, *_):
        pass

    def send(self, status, kind, body, **more):
        self.send_response(status)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(body)))
        for k, v in more.items():
            self.send_header(k, v)
        self.end_headers()
        try:
            self.wfile.write(body)
        except (BrokenPipeError, ConnectionResetError):
            pass

    def do_GET(self):
        base = f"http://127.0.0.1:{self.server.server_port}"
        asked[self.path] = asked.get(self.path, 0) + 1
        if self.path == "/":
            return self.send(200, "text/html", b'<html><head><link rel="alternate" type="application/rss+xml" href="/old/rss/"></head></html>')
        if self.path == "/old/rss/":
            return self.send(301, "text/plain", b"", Location="/rss/")
        if self.path == "/loop":
            return self.send(302, "text/plain", b"", Location="/loop")
        if self.path == "/plain":
            return self.send(200, "text/html", b"<html><p>nothing here</p></html>")
        if self.path == "/flaky" and asked[self.path] == 1:
            return self.send(503, "text/plain", b"later")
        if self.path in ("/rss/", "/flaky"):
            body = "<?xml version='1.0'?><rss><channel><title>가짜 신문</title>" + "".join(item(n, base) for n in range(1, 26)) + "</channel></rss>"
            return self.send(200, "application/rss+xml", body.encode())
        if self.path == "/content/images/size/w300/2026/12/1.webp":
            return self.send(200, "image/webp", WEBP)
        self.send(404, "text/plain", b"no")

server = ThreadingHTTPServer(("127.0.0.1", 0), Site)
print(server.server_port, flush=True)
server.serve_forever()
