"""Layout plain text and unencrypted, text-based EPUB spine items offline."""
from functools import lru_cache
import io
import os
from pathlib import Path
import posixpath
from urllib.parse import unquote
from xml.etree import ElementTree as ET
from zipfile import ZipFile, ZIP_STORED
from PIL import Image, ImageDraw, ImageFont

LIMIT = 16 << 20


def decode(data):
    if data.startswith((b"\xff\xfe", b"\xfe\xff")):
        return data.decode("utf-16")
    try:
        return data.decode("utf-8-sig")
    except UnicodeDecodeError:
        return data.decode("cp949")


def chapters(path):
    if path.suffix.lower() == ".txt":
        if path.stat().st_size > LIMIT:
            raise ValueError("TXT 파일이 16 MiB를 넘습니다.")
        yield decode(path.read_bytes())
        return
    if path.suffix.lower() != ".epub":
        raise ValueError("TXT 또는 EPUB을 선택하세요.")
    with ZipFile(path) as z:
        remaining = LIMIT
        def xml(name):
            nonlocal remaining
            info = z.getinfo(name)
            if info.flag_bits & 1 or info.file_size > remaining:
                raise ValueError("암호화 또는 16 MiB 본문 제한을 확인하세요.")
            remaining -= info.file_size
            data = z.read(info)
            if b"<!ENTITY" in data.replace(b"\0", b"").upper():
                raise ValueError("사용자 정의 XML 엔티티를 지원하지 않습니다.")
            return ET.fromstring(data)
        root = xml("META-INF/container.xml").find(".//{*}rootfile")
        if root is None:
            raise ValueError("EPUB 목차가 없습니다.")
        opf = root.attrib["full-path"]
        package = xml(opf)
        manifest = {item.attrib["id"]: item for item in package.findall("./{*}manifest/{*}item")}
        for part in package.findall("./{*}spine/{*}itemref"):
            item = manifest[part.attrib["idref"]]
            if item.get("media-type") not in ("application/xhtml+xml","text/html"):
                raise ValueError("텍스트 중심 EPUB만 지원합니다.")
            name = posixpath.normpath(posixpath.join(posixpath.dirname(opf),unquote(item.attrib["href"].split("#")[0])))
            body = xml(name).find(".//{*}body")
            if body is None:
                raise ValueError("EPUB 본문을 찾을 수 없습니다.")
            chunks = []
            def visit(node):
                tag = node.tag.split("}")[-1]
                if tag in ("style","script","svg"):
                    return
                if node.text:
                    chunks.append(node.text)
                for child in node:
                    visit(child)
                    if child.tail:
                        chunks.append(child.tail)
                if tag in ("p","div","h1","h2","h3","h4","br","li","section"):
                    chunks.append("\n")
            visit(body)
            yield "".join(chunks)


def pages(path, size):
    if size not in (22, 26, 30, 34):
        raise ValueError("글자 크기는 22, 26, 30, 34 중에서 선택하세요.")
    font = ImageFont.truetype(str(Path(os.environ.get("WINDIR","C:/Windows"))/"Fonts/malgun.ttf"), size,
                              layout_engine=ImageFont.Layout.BASIC)
    spacing = size * 3 // 2
    capacity = 536 // spacing
    lines = []

    @lru_cache(4096)
    def width(ch):
        return font.getlength(ch)

    def paint():
        page = Image.new("RGB",(1024,600),(248,246,237))
        draw = ImageDraw.Draw(page)
        for i,line in enumerate(lines):
            draw.text((40,30+i*spacing),line,font=font,fill=(30,35,41))
        buf = io.BytesIO()
        page.save(buf,"JPEG",quality=91,subsampling=0)
        lines.clear()
        return buf.getvalue()

    for text in chapters(path):
        if "\0" in text:
            raise ValueError("텍스트 인코딩을 확인하세요.")
        for paragraph in text.splitlines():
            line = ""
            used = 0
            for ch in " ".join(paragraph.split()):
                advance = width(ch)
                if used + advance > 940 or len(line)>=256:
                    lines.append(line)
                    if len(lines)==capacity:
                        yield paint()
                    line,used = "",0
                if ch==" " and not line:
                    continue
                line += ch
                used += advance
            if line:
                lines.append(line)
                if len(lines)==capacity:
                    yield paint()
    if lines:
        yield paint()


def convert(path, size, dest, notify):
    from contextlib import nullcontext
    filename = dest/"Book.cbz" if dest else None
    total = count = 0
    with ZipFile(filename,"x",ZIP_STORED) if dest else nullcontext() as output:
        for count,data in enumerate(pages(path,size),1):
            total += len(data)+128
            if count>300 or total+128>240<<20:
                raise ValueError("한 권 300쪽 또는 240 MiB를 넘습니다. 원문을 권별로 나눠 주세요.")
            if output:
                output.writestr(f"{count:04}.jpg",data)
            notify(f"소설 조판  {count}쪽")
    if not count:
        raise ValueError("읽을 수 있는 본문이 없습니다.")
    if dest:
        with ZipFile(filename) as book:
            if book.testzip() or len(book.infolist())!=count:
                raise ValueError("소설 파일 확인에 실패했습니다.")
    return f"소설 1권 · {count}쪽 · {size}px · {total/(1<<20):.1f} MiB"
