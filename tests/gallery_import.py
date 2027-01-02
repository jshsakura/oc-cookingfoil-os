from pathlib import Path
import sys, tempfile, io
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"apps"/"image-viewer"))
import import_photos as v

base="https://nas.example/photos/"
items=["/photos/","/photos/a%20b.jpg","https://other.example/b.jpg","/photos/sub/one.png","/photos/%2E%2E%2Fe.jpg","/private/a.jpg"]
xml=('<multistatus xmlns="DAV:">'+''.join('<response><href>'+p+'</href></response>' for p in items)+'</multistatus>').encode()
assert list(v.dav_names(base,xml))==["a b.jpg"]
with tempfile.TemporaryDirectory() as tmp:
    root=Path(tmp)
    src=root/"src"
    src.mkdir()
    target=root/"photos"
    v.Image.new("RGB",(2000,1000),"green").save(src/"a.png")
    assert not v.copy_photos(v.local(src),target)
    photo=next(target.glob("*.jpg"))
    with v.Image.open(photo) as im:
        assert im.size==(1024,512) and not im.info.get("progressive")
    original=photo.read_bytes()
    class MockDAV:
        def open(self,req,timeout):
            assert req.get_header("Authorization").startswith("Basic ")
            listing=req.method=="PROPFIND"
            if listing:
                assert req.get_header("Depth")=="1"
            else:
                assert req.full_url==base+"a%20b.jpg"
            buf=io.BytesIO(xml if listing else (src/"a.png").read_bytes())
            buf.status=207 if listing else 200
            return buf
    with patch.object(v.http,"build_opener",return_value=MockDAV()):
        assert not v.copy_photos(v.dav(base,"test","fixture"),target)
    assert photo.read_bytes()==original and len(list(target.iterdir()))==1
    with patch.object(v.ftplib,"FTP_TLS") as ftps:
        client=ftps.return_value
        client.nlst.return_value=["a.png","ignore.txt"]
        client.retrbinary.side_effect=lambda cmd,cb:cb((src/"a.png").read_bytes())
        assert not v.copy_photos(v.ftp(v.url.urlsplit("ftps://example.org/album"),"test","fixture"),target)
        client.prot_p.assert_called_once()
print("PASS local, mock DAV and FTPS, origin and folder filtering, scaling, duplicate preservation")

with tempfile.TemporaryDirectory() as tmp:
    sd=Path(tmp)
    book=v.album_dir(sd,"Books/Volume 1")
    assert book==sd.resolve()/"cookingfoil"/"photos"/"Books"/"Volume 1"
    for bad in ["../book","C:/tmp","/web","Books//bad","Books/..","NUL","Books:ads"]:
        try: v.album_dir(sd,bad)
        except ValueError: continue
        raise AssertionError(bad)
    buf=io.BytesIO()
    v.Image.new("RGB",(1200,1920),"red").save(buf,"PNG")
    pages=[(str(i)+".png",buf.getvalue) for i in (1,2,10)]
    assert not v.copy_photos(pages,book,True)
    assert not v.copy_photos(pages,book,True)
    assert len(list(book.glob("*.jpg")))==3
    with v.Image.open(next(book.glob("2-*.jpg"))) as im: assert im.size==(1024,1638)
    print("PASS NAS-to-SD nested album, repeated pages, portrait resolution and path checks")
