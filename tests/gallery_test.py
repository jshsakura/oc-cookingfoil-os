import zipfile
import subprocess,sys,tempfile,socket,socketserver,threading
from pathlib import Path
from PIL import Image
class Album(socketserver.StreamRequestHandler):
    def handle(self):
        self.request.settimeout(5)
        with socket.socket() as data:
            data.bind(("127.0.0.1",0))
            data.listen()
            data.settimeout(5)
            port=data.getsockname()[1]
            self.wfile.write(b"220 test album\r\n")
            for request,reply in [
                ("USER demo","331 password"),("PASS example","230 OK"),
                ("TYPE I","200 binary"),("CWD /photos","250 OK"),
                ("PASV",f"227 Passive (127,0,0,1,{port//256},{port%256})")]:
                line=self.rfile.readline().decode().strip()
                if line=="SIZE book.cbz":
                    self.wfile.write(("213 %d\r\n"%(folder.parent/"book.cbz").stat().st_size).encode())
                    line=self.rfile.readline().decode().strip()
                assert line==request
                self.wfile.write((reply+"\r\n").encode())
            if self.server.legacy:
                with data.accept()[0]:
                    assert self.rfile.readline().strip()==b"MLSD"
                    self.wfile.write(b"502 unsupported\r\n")
                assert self.rfile.readline().strip()==b"PASV"
                self.wfile.write((reply+"\r\n").encode())
                self.server.legacy=False
            with data.accept()[0] as sock:
                cmd=self.rfile.readline().decode().strip()
                offset=0
                if cmd.startswith("REST "):
                    offset=int(cmd[5:])
                    self.wfile.write(b"350 OK\r\n")
                    cmd=self.rfile.readline().decode().strip()
                assert cmd in ("MLSD","NLST","RETR a.JPG","RETR b.jpeg","RETR book.cbz")
                self.wfile.write(b"150 opening\r\n")
                payload=b"a.JPG\r\nb.jpeg\r\n" if cmd=="NLST" else b"type=file; book.cbz\r\ntype=dir; trips\r\ntype=file; a.JPG\r\nb.jpeg\r\n.hidden.jpg\r\nbad/name.jpg\r\nignore.bin\r\n" if cmd=="MLSD" else (folder.parent/"book.cbz" if cmd=="RETR book.cbz" else folder/cmd[5:]).read_bytes()
                sock.sendall(payload[offset:])
            self.wfile.write(b"226 sent\r\n")
with tempfile.TemporaryDirectory() as t:
    folder=Path(t)/"photos"
    folder.mkdir()
    im=Image.new("RGB",(401,201),"red")
    im.paste("blue",(200,0,401,201))
    im.save(folder/"a.JPG")
    (folder/"trips").mkdir()
    for f in ("x.jpg","z.jpg"): im.save(folder/"trips"/f)
    exif=im.getexif()
    exif[274]=6
    im.save(folder/"b.jpeg",exif=exif)
    im.save(folder/"c.jpg",progressive=True)
    (folder/"d.jpg").write_bytes(b"damaged")
    (folder/".hidden.jpg").write_bytes(b"ignored")
    for ext in ["png","gif","bmp"]:
        im.save(folder/("test."+ext))
    Image.new("RGB",(2000,1800),"yellow").save(folder/"large.png")
    with zipfile.ZipFile(Path(t)/"book.cbz","w") as z:
        z.write(folder/"b.jpeg","story/10.jpg",zipfile.ZIP_STORED)
        z.write(folder/"test.png","story/2.png",zipfile.ZIP_DEFLATED)
        z.write(folder/"a.JPG","story/1.jpg",zipfile.ZIP_DEFLATED)
        z.writestr("../bad.jpg",b"ignore")
        z.writestr("padding.dat",bytes(90000))
        z.comment=b"example"
    with socketserver.ThreadingTCPServer(("127.0.0.1",0),Album) as server:
        server.legacy=True
        threading.Thread(target=server.serve_forever,daemon=True).start()
        try:
            subprocess.run([str(Path(sys.argv[1]).resolve()),f"ftp://127.0.0.1:{server.server_address[1]}/photos"],cwd=t,check=True,timeout=30)
        finally:
            server.shutdown()
