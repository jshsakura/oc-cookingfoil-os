import sys, tempfile, subprocess, io
from pathlib import Path
from zipfile import ZipFile
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"apps/image-viewer"))
from media_convert import process, Hold
from novel import chapters
from PIL import Image

with tempfile.TemporaryDirectory() as tmp:
    root=Path(tmp)
    txt=root/"book.txt"
    original="첫 번째 문장입니다. 오늘은 맑습니다.\n"*25
    for codec in ("utf-16","utf-8-sig","cp949"):
        txt.write_bytes(original.encode(codec))
        assert list(chapters(txt))==[original]
        assert "1권" in process("novel",txt,font_size=22)
    assert not (root/"cookingfoil").exists()
    epub=root/"test.epub"
    with ZipFile(epub,"w") as z:
        z.writestr("META-INF/container.xml",'<container><rootfiles><rootfile full-path="O/content.opf"/></rootfiles></container>')
        z.writestr("O/content.opf",'<package><manifest><item id="a" href="a.xhtml" media-type="application/xhtml+xml"/><item id="b" href="b.xhtml" media-type="application/xhtml+xml"/></manifest><spine><itemref idref="b"/><itemref idref="a"/></spine></package>')
        for letter in "ab":
            z.writestr("O/"+letter+".xhtml",'<html xmlns="http://www.w3.org/1999/xhtml"><body><h1>'+letter+'</h1><p>'+original+'</p></body></html>')
    assert [t[0] for t in chapters(epub)]==["b","a"]
    process("novel",epub,sd=root,album="Reading",font_size=30)
    folder=root/"cookingfoil"
    with ZipFile(folder/"photos/Reading/Book.cbz") as z:
        assert len(z.namelist())==5 and not z.testzip()
        for name in z.namelist():
            with Image.open(io.BytesIO(z.read(name))) as im:
                assert im.size==(1024,600) and im.getextrema()[0][0]<60
    for ext in ("cfz","zip"):
        (folder/"photos/Reading"/("Copy."+ext)).write_bytes((folder/"photos/Reading/Book.cbz").read_bytes())
    if len(sys.argv)>1:
        subprocess.run([Path(sys.argv[1]).resolve(),"--novels"],cwd=folder,check=True)
    if len(sys.argv)>1:
        check=root/"limits"/"photos"
        check.mkdir(parents=True)
        with ZipFile(check/"a.cbz","w") as z:
            for n in range(301):z.writestr(f"{n}.jpg",b"test")
        with (check/"b.zip").open("wb") as f:f.truncate((256<<20)+1)
        subprocess.run([Path(sys.argv[1]).resolve(),"--limit"],cwd=check.parent,check=True)
    for file in [txt,epub]:
        try:process("novel",file,sd=root,album="/".join(["A"]*12))
        except Hold:pass
        else:raise AssertionError("depth")
    if len(sys.argv)>2:
        test=root/"direct"
        (test/"photos").mkdir(parents=True)
        (test/"imageviewer").mkdir()
        (test/"imageviewer/reader.bin").write_bytes(Path(sys.argv[2]).read_bytes())
        for i,encoding in enumerate(("cp949","utf-8","utf-16","utf-8-sig")):
            (test/f"photos/{i}.txt").write_bytes(("가나다라마바사 테스트 원본입니다.\\n"*60).encode(encoding))
        with ZipFile(test/"photos/4.epub","w",8) as z, ZipFile(epub) as src:
            for name in src.namelist():
                z.writestr(name,src.read(name).replace(b"<h1>b", "<h1>가".encode()))
        subprocess.run([Path(sys.argv[1]).resolve(),"--reader"],cwd=test,check=True)
    print("PASS TXT UTF-16/UTF-8/CP949, EPUB spine, CBZ pages, no-write analysis, depth limit")

with tempfile.TemporaryDirectory() as tmp:
    photos=Path(tmp)/"photos"
    photos.mkdir()
    for i in range(1,901): (photos/f"{i}.jpg").touch()
    subprocess.run([str(Path(sys.argv[1]).resolve()),"--many"],cwd=tmp,check=True)
