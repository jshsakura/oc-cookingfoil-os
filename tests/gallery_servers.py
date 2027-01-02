"""Local integration test. Requires pyftpdlib, WsgiDAV, Pillow and openssl."""
import logging
import os
from pathlib import Path
import ssl
import subprocess
import sys
import tempfile
import threading
import zipfile
from wsgiref.simple_server import make_server, WSGIRequestHandler

from PIL import Image
from pyftpdlib.authorizers import DummyAuthorizer
from pyftpdlib.handlers import FTPHandler
from pyftpdlib.servers import FTPServer
from wsgidav.wsgidav_app import WsgiDAVApp


class Quiet(WSGIRequestHandler):
    def log_message(self, *args):
        pass


def serve(server, stop):
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()
    return lambda: (stop(), thread.join(timeout=3))


def main():
    logging.disable(logging.INFO)
    exe = Path(sys.argv[1]).resolve()
    importer = Path(__file__).resolve().parents[1] / "apps/image-viewer/import_photos.py"
    with tempfile.TemporaryDirectory() as folder:
        tmp = Path(folder)
        photo = tmp / "photos"
        photo.mkdir()
        (photo / "sub").mkdir()
        image = Image.new("RGB", (400, 640), "green")
        image.save(photo / "01 sample.jpg")
        image.save(photo / "sub" / "02.jpg")
        with zipfile.ZipFile(photo / "Book.cbz", "w", zipfile.ZIP_DEFLATED) as z:
            z.write(photo / "01 sample.jpg", "1.jpg")
        auth = DummyAuthorizer()
        auth.add_user("demo", "example", str(photo), perm="elr")
        auth.add_anonymous(str(photo), perm="elr")
        FTPHandler.authorizer = auth
        ftp = FTPServer(("127.0.0.1", 0), FTPHandler)
        base = "ftp://127.0.0.1:%d/" % ftp.socket.getsockname()[1]
        finish = serve(ftp, ftp.close_all)
        try:
            subprocess.run([sys.executable,"-B",importer.with_name("check_nas.py"),base],check=True,timeout=35)
            subprocess.run([exe, "--local-ftp", base], cwd=tmp, check=True, timeout=45)
            subprocess.run([sys.executable, importer, base, tmp, "--album", "ftp"], check=True, timeout=40)
            assert len(list((tmp / "cookingfoil/photos/ftp").glob("*.jpg"))) == 1
            print("PASS pyftpdlib anonymous PC import")
            if len(sys.argv)>2:
                (tmp/"imageviewer").mkdir(exist_ok=True)
                (tmp/"imageviewer/reader.bin").write_bytes(Path(sys.argv[2]).read_bytes())
                content="가나다라 테스트 문장입니다. "*400
                (photo/"Text.txt").write_text(content,encoding="utf8")
                with zipfile.ZipFile(photo/"Novel.epub","w",8) as z:
                    z.writestr("META-INF/container.xml",'<container><rootfiles><rootfile full-path="O/content.opf"/></rootfiles></container>')
                    z.writestr("O/content.opf",'<package><manifest><item id="a" href="a.xhtml" media-type="application/xhtml+xml"/></manifest><spine><itemref idref="a"/></spine></package>')
                    z.writestr("O/a.xhtml","<html><body><p>"+content+"</p></body></html>")
                subprocess.run([exe,"--remote-text",base],cwd=tmp,check=True,timeout=45)
                assert not any(p.suffix in (".epub",".txt") for p in (tmp/"imageviewer").rglob("*"))
        finally:
            finish()

        image.save(photo / "한글 파일.png")
        (tmp / "ssl.cnf").write_text("[req]\ndistinguished_name=dn\n[dn]\n")
        subprocess.run(["openssl","req","-x509","-newkey","rsa:2048","-nodes","-days","1",
                        "-config","ssl.cnf","-subj","/CN=localhost","-addext","subjectAltName=IP:127.0.0.1",
                        "-addext","basicConstraints=critical,CA:TRUE","-keyout","key.pem","-out","cert.pem"],
                       cwd=tmp, check=True, stderr=subprocess.PIPE)
        app = WsgiDAVApp({"provider_mapping":{"/":str(photo)}, "simple_dc":{"user_mapping":{"*":True}},
                          "verbose":0,"logging":{"enable":False},"dir_browser":{"enable":False}})
        with make_server("127.0.0.1", 0, app, handler_class=Quiet) as http:
            ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            ctx.load_cert_chain(tmp/"cert.pem", tmp/"key.pem")
            http.socket = ctx.wrap_socket(http.socket, server_side=True)
            finish = serve(http, http.shutdown)
            try:
                base = "https://127.0.0.1:%d/" % http.server_port
                env = dict(os.environ, SSL_CERT_FILE=str(tmp/"cert.pem"), NO_PROXY="127.0.0.1")
                subprocess.run([sys.executable,"-B",importer.with_name("check_nas.py"),base],check=True,env=env,timeout=35)
                subprocess.run([sys.executable, importer, base, tmp, "--album", "dav","--comic"],
                               check=True, env=env, timeout=45)
                assert len(list((tmp/"cookingfoil/photos/dav").glob("*.jpg")))==2
                print("PASS WsgiDAV HTTPS PC import, spaces, Korean filename and folder exclusion")
            finally:
                finish()


if __name__=="__main__":
    main()
