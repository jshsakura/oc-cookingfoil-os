"""Prepare numbered, baseline JPEG CBZ volumes for CookingFoil P4 from ZIP, CBZ or PDF."""
import argparse
import io
from PIL import Image
import re
import sys
from pathlib import Path
from zipfile import ZipFile, ZIP_STORED

from import_photos import album_dir, preview, FORMATS, LIMIT

VOLUME_LIMIT = 240 * 1024 * 1024
PAGE_LIMIT = 300


def order(name):
    return [int(s) if s.isascii() and s.isdecimal() and len(s)<100 else s.casefold()
            for s in re.split(r'([0-9]{1,99})', name)]


def zip_pages(book):
    entries = [p for p in book.infolist() if not p.is_dir()
               and Path(p.filename).suffix.lower() in FORMATS | {".gif"}
               and not any(i.startswith(".") or i=="__MACOSX" for i in p.filename.replace("\\","/").split("/"))]
    for info in sorted(entries, key=lambda p:order(p.filename)):
        def read(item=info):
            if item.flag_bits & 1 or item.file_size>LIMIT:
                raise ValueError("Encrypted or oversized image")
            return preview(book.read(item), True)
        yield read


def pdf_pages(book):
    if book.needs_pass:
        raise ValueError("Password-protected PDF")
    for i in range(len(book)):
        def read(page=i):
            import pymupdf
            p = book[page]
            # PDF page bounds are rounded outwards by the rasterizer.
            k = min(1023/p.rect.width, 2047/p.rect.height)
            pix = p.get_pixmap(matrix=pymupdf.Matrix(k,k), colorspace=pymupdf.csRGB, alpha=False)
            # MuPDF can emit progressive JPEG, which this tablet does not decode.
            output = io.BytesIO()
            with Image.frombytes("RGB", (pix.width,pix.height),pix.samples) as image:
                image.save(output,"JPEG",quality=90,progressive=False)
            return output.getvalue()
        yield read


def convert(pages, target=None):
    count = len(pages)
    if not count:
        raise ValueError("No pages")
    if target is None:
        for i in sorted({0,count//2,count-1}):
            data=pages[i]()
            if not 0<len(data)<=4<<20:
                raise ValueError("Invalid page size")
        print("PASS PC sample: first/middle/last. Pages:", count, "Minimum volumes:", (count+299)//300)
        return
    target.mkdir(parents=True, exist_ok=False)
    created = []
    volume = None
    try:
        for i, read in enumerate(pages, 1):
            data = read()
            if not 0<len(data)<=4<<20:
                raise ValueError("Page exceeds P4 limit")
            if volume is None or number>=PAGE_LIMIT or size+len(data)+256>VOLUME_LIMIT:
                if volume is not None:
                    volume.close()
                path = target / f"Book-{len(created)+1:04d}.cbz"
                volume = ZipFile(path, "x", compression=ZIP_STORED, allowZip64=False)
                created.append(path)
                number, size = 0, 22
            volume.writestr(f"{i:08d}.jpg", data)
            number += 1
            size += len(data)+256
        volume.close()
        total = 0
        for path in created:
            with ZipFile(path) as check:
                if len(check.infolist())>PAGE_LIMIT or path.stat().st_size>VOLUME_LIMIT or check.testzip():
                    raise ValueError("Volume verification failed")
                total += len(check.infolist())
        if total!=count:
            raise ValueError("Page count mismatch")
    except BaseException:
        if volume:
            volume.close()
        for path in created:
            path.unlink(missing_ok=True)
        if not any(target.iterdir()):
            target.rmdir()
        raise
    print("PASS conversion and CRC. Pages:", count, "Volumes:", len(created))


def prepare(source, target=None):
    if source.suffix.lower() in (".zip",".cbz"):
        with ZipFile(source) as book:
            convert(list(zip_pages(book)),target)
    elif source.suffix.lower()==".pdf":
        import pymupdf
        with pymupdf.open(source) as book:
            convert(list(pdf_pages(book)),target)
    else:
        raise ValueError("Use ZIP, CBZ or PDF")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source",type=Path)
    parser.add_argument("--sd",type=Path,help="mounted SD or existing local staging directory")
    parser.add_argument("--album",help="new folder under cookingfoil/photos")
    args = parser.parse_args()
    if (args.sd is None) != (args.album is None) or args.album=="":
        parser.error("Specify both --sd and --album, or neither for a read-only sample.")
    target=None
    if args.sd is not None:
        if not args.sd.is_dir() or str(args.sd.resolve()).startswith("\\\\"):
            parser.error("Choose a local staging folder or mounted SD.")
        target=album_dir(args.sd,args.album)
    prepare(args.source,target)


if __name__=="__main__":
    try:
        main()
    except FileExistsError:
        sys.exit("Destination exists. Select a new album.")
    except ImportError:
        sys.exit("Install Pillow and, for PDF, PyMuPDF.")
    except Exception as exc:
        sys.exit("Book preparation failed: "+type(exc).__name__)
