"""Test book preparation without accessing user content."""
from pathlib import Path
import io
import sys
import tempfile
import subprocess
import zipfile
import pymupdf
from PIL import Image

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"apps/image-viewer"))
import prepare_book as books

with tempfile.TemporaryDirectory() as folder:
    root = Path(folder)
    image = io.BytesIO()
    Image.new("RGB",(32,64),"red").save(image,"JPEG",progressive=True)
    source = root/"large.zip"
    with zipfile.ZipFile(source,"w") as z:
        for n in range(2098,0,-1):
            z.writestr(f"{n}.jpg",image.getvalue())
        z.writestr("../skip.png",b"bad")
    assert sorted(["10","2","1"],key=books.order)==["1","2","10"]
    out = root/"photos"
    books.prepare(source,out)
    assert len(list(out.glob("*.cbz")))==7
    with zipfile.ZipFile(out/"Book-0007.cbz") as z:
        assert len(z.namelist())==298 and z.namelist()[-1]=="00002098.jpg"
        with Image.open(io.BytesIO(z.read(z.namelist()[0]))) as im:
            assert not im.info.get("progressive")
    try:
        books.prepare(source,out)
        raise AssertionError("overwrite")
    except FileExistsError:
        pass
    if len(sys.argv)>1:
        subprocess.run([Path(sys.argv[1]).resolve(),"--volumes"],cwd=root,check=True,timeout=35)
    pdf = root/"sample.pdf"
    with pymupdf.open() as doc:
        for i in range(3):
            doc.new_page().insert_text((100,100),str(i))
        doc.save(pdf)
    books.prepare(pdf,root/"rendered")
    with zipfile.ZipFile(root/"rendered/Book-0001.cbz") as z:
        assert len(z.namelist())==3
        with Image.open(io.BytesIO(z.read(z.namelist()[0]))) as im:
            assert im.width<=1024 and im.height<=2048 and not im.info.get("progressive")
    books.VOLUME_LIMIT=1500
    books.convert([lambda:b"x"*800]*3,root/"split")
    assert len(list((root/"split").glob("*.cbz")))==3
    try:
        books.convert([lambda:b"x"*800,lambda:b""],root/"broken")
        raise AssertionError("empty page accepted")
    except ValueError:
        assert not (root/"broken").exists()
    print("PASS page limit, size limit, PDF rendering, no overwrite and cleanup")
