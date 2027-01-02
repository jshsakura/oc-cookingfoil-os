"""Synthetic fixtures only. Optional argument is GalleryTest.exe."""
import io
from pathlib import Path
import subprocess
import sys
import tempfile
from unittest.mock import patch
from zipfile import ZipFile
from PIL import Image

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"apps/image-viewer"))
from media_convert import boundaries, process, Hold


def held(fn,*args,**kwargs):
    try:
        fn(*args,**kwargs)
    except Hold:
        return
    raise AssertionError("expected hold")


def page(cover):
    image=Image.new("RGB",(96,128),"gray")
    if cover:
        image.paste("red",(0,0,20,128))
    buf=io.BytesIO()
    image.save(buf,"JPEG",progressive=True)
    return buf.getvalue()


with tempfile.TemporaryDirectory() as tmp:
    root=Path(tmp)
    book=root/"test.zip"
    cover,inside=page(True),page(False)
    lengths=[55]*30+[56]*8
    pages=[cover if i==0 else inside for n in lengths for i in range(n)]
    assert len(pages)==2098
    with ZipFile(book,"w") as z:
        for i in reversed(range(len(pages))):
            z.writestr(f"{i+1}.jpg",pages[i])
    assert "38권" in process("comic",book,38)
    assert list(root.iterdir())==[book]
    held(process,"comic",book,37,sd=root,album="Invalid")
    dest=root/"cookingfoil/photos"
    assert not list(dest.iterdir())
    scores=[.2]+[0]*9
    for seq in [scores+[0]*10, scores*3, [0]+scores*2, scores*2+[.03], scores*2+[0]*10]:
        held(boundaries,seq,2)
    held(boundaries,[0]*301,1)
    assert boundaries([0]*300,1)==[(0,300)]
    process("comic",book,38,sd=root,album="Books")
    files=sorted((dest/"Books").glob("*.cbz"))
    assert len(files)==38
    for path,n in zip(files,lengths):
        with ZipFile(path) as z:
            assert z.namelist()==[f"{i+1:04}.jpg" for i in range(n)]
            assert not z.testzip()
            with Image.open(io.BytesIO(z.read("0001.jpg"))) as im:
                assert not im.info.get("progressive") and im.getpixel((5,5))[0]>200
    held(process,"comic",book,38,sd=root,album="Books")
    print("PASS 2098 pages, 38 books, natural order, no overwrite and uncertain covers",flush=True)
    if len(sys.argv)>1:
        subprocess.run([str(Path(sys.argv[1]).resolve()),"--covers"],cwd=dest.parent,check=True,timeout=45)
    folder=root/"photo"
    child=folder/"child"
    child.mkdir(parents=True)
    exif=Image.Exif()
    exif[274]=6
    Image.new("RGB",(2400,1600),"red").save(folder/"1.jpg",exif=exif)
    (child/"2.jpg").write_bytes((folder/"1.jpg").read_bytes())
    Image.new("RGB",(2048,1000),"blue").save(child/"3.png")
    (child/"4.mp4").write_bytes(b"test")
    assert process("photo",folder).startswith("1장")
    assert "중복 1장" in process("photo",folder,recursive=True,sd=root,album="Photos")
    for i,size in enumerate([(400,600),(1024,500)],1):
        with Image.open(dest/"Photos"/f"{i:04}.jpg") as im:
            assert im.size==size and not im.getexif() and not im.info.get("progressive")
    held(process,"photo",folder,sd=folder,album="Nested")
    with patch("media_convert.MAX_BYTES",1024):
        held(process,"photo",folder,recursive=True,sd=root,album="Failure")
    assert sorted(p.name for p in dest.iterdir())==["Books","Photos"]
    print("PASS EXIF, aspect, recursion, duplicate, failure cleanup and original protection")
