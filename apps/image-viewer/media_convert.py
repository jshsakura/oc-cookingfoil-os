"""Local/SMB source to P4 media. A dry run never creates output."""
from pathlib import Path
from zipfile import ZipFile, ZIP_STORED
from statistics import median
import hashlib
import io
import re
import tempfile
from PIL import Image, ImageChops
from import_photos import album_dir, limited, preview, supported, LIMIT

MAX_BYTES = 240 << 20
MAX_ITEMS = 300


class Hold(Exception):
    """No safe output plan for this input."""


def natural(name):
    return [int(p) if i%2 else p.casefold()
            for i,p in enumerate(re.split(r"([0-9]{1,99})",name))]


def colored(data):
    with Image.open(io.BytesIO(data)) as image:
        if image.width * image.height > 32_000_000:
            raise Hold("이미지 한 장이 3,200만 화소를 넘습니다.")
        image.draft("RGB",(120,86))
        image.thumbnail((180,180))
        r,g,b=image.convert("RGB").split()
        hi=ImageChops.lighter(ImageChops.lighter(r,g),b)
        lo=ImageChops.darker(ImageChops.darker(r,g),b)
        hist=ImageChops.subtract(hi,lo).histogram()
        return sum(hist[45:])/sum(hist)


def boundaries(scores,expected):
    if not 1<=expected<=MAX_ITEMS:
        raise Hold("권수는 1~300 사이로 입력하세요.")
    if expected==1:
        starts=[0]
    else:
        starts=[i for i,s in enumerate(scores) if s>=.08]
        if len(starts)!=expected or starts[0]!=0 or any(.01<=s<.08 for s in scores):
            raise Hold(f"표지 후보 {len(starts)}개입니다. 첫 장, 예상 권수 또는 색상 구분이 불확실합니다.")
    ends=starts[1:]+[len(scores)]
    sizes=[b-a for a,b in zip(starts,ends)]
    if min(sizes)<1 or max(sizes)>MAX_ITEMS:
        raise Hold("각 권은 1~300장이어야 합니다.")
    typical=median(sizes)
    if expected>1 and any(n<8 or abs(n-typical)>typical*.30 for n in sizes):
        raise Hold("표지 간격이 일정하지 않아 분권을 보류합니다.")
    return list(zip(starts,ends))


def check_jpeg(data):
    if not 0<len(data)<=4<<20:
        raise Hold("변환한 페이지 한 장이 4 MiB를 초과합니다.")
    with Image.open(io.BytesIO(data)) as im:
        if im.format!="JPEG" or im.info.get("progressive") or im.width>1024 or im.height>2048:
            raise Hold("변환한 JPEG 형식을 확인하세요.")
        im.verify()


def comics(source,expected,dest,notify):
    with ZipFile(source) as book:
        for item in book.infolist():
            name = Path(item.filename)
            if name.suffix.lower() in {".ppm",".pbm",".pgm",".qoi",".ico",".jp2",".psd",".avif",".heic",".heif",".tif",".tiff",".jxl",".pdf"}:
                raise Hold("지원하지 않는 페이지 형식이 섞여 있습니다.")
        entries=sorted([item for item in book.infolist() if not item.is_dir()
                        and not any(p.startswith(".") or p=="__MACOSX" for p in item.filename.replace("\\","/").split("/"))
                        and (supported(Path(item.filename).name) or item.filename.lower().endswith(".gif"))],
                       key=lambda item:natural(item.filename))
        if not entries or len(entries)>expected*MAX_ITEMS:
            raise Hold("지원 이미지가 없거나 예상 권수의 페이지 한도를 넘습니다.")
        if len({e.filename.casefold() for e in entries})!=len(entries):
            raise Hold("같은 이름의 페이지가 있습니다.")
        if any(natural(a.filename)==natural(b.filename) for a,b in zip(entries,entries[1:])):
            raise Hold("페이지 번호가 중복되어 순서를 결정할 수 없습니다.")
        def read(item):
            if item.flag_bits&1 or not 0<item.file_size<=LIMIT:
                raise Hold("암호화되었거나 32 MiB를 초과한 페이지가 있습니다.")
            return book.read(item)
        scores=[]
        for i,item in enumerate(entries,1):
            scores.append(colored(read(item)))
            if i%20==0 or i==len(entries):
                notify(f"표지 분석  {i} / {len(entries)}")
        ranges=boundaries(scores,expected)
        msg=f"{len(entries):,}장 · {len(ranges)}권"
        if dest is None:
            return msg+"  |  권별 장수  "+", ".join(str(b-a) for a,b in ranges)
        for number,(a,b) in enumerate(ranges,1):
            path=dest/f"Vol-{number:03}.cbz"
            notify(f"만화 변환  {number} / {len(ranges)}권")
            with ZipFile(path,"x",ZIP_STORED,allowZip64=False) as out:
                for i in range(a,b):
                    data=preview(read(entries[i]),True)
                    check_jpeg(data)
                    out.writestr(f"{i-a+1:04}.jpg",data)
                    if out.fp.tell()+65536>MAX_BYTES:
                        raise Hold("한 권이 240 MiB를 초과합니다.")
            with ZipFile(path) as check:
                if len(check.infolist())!=b-a or check.testzip() or path.stat().st_size>MAX_BYTES:
                    raise Hold("출력 CBZ 검증에 실패했습니다.")
        return msg+" · CBZ 검사 완료"


def photos(source,recursive,dest,notify):
    def walk(folder,level):
        for p in sorted(folder.iterdir(),key=lambda x:natural(x.name)):
            if p.name.startswith((".","@","#")) or p.is_symlink() or (hasattr(p,"is_junction") and p.is_junction()):
                continue
            if recursive and p.is_dir():
                if level>=12:
                    raise Hold("하위 폴더가 12단계를 넘습니다.")
                yield from walk(p,level+1)
            elif p.is_file() and supported(p.name):
                yield p
    files=list(walk(source,0))
    if not files:
        raise Hold("사진이 없습니다. JPG, PNG, BMP, WebP를 지원합니다.")
    unique=set()
    total=0
    for i,p in enumerate(files,1):
        notify(f"사진 자동 축소  {i} / {len(files)}")
        with p.open("rb") as f:
            data=preview(limited(f))
        check_jpeg(data)
        digest=hashlib.sha256(data).digest()
        if digest in unique:
            continue
        unique.add(digest)
        total+=len(data)
        if len(unique)>MAX_ITEMS or total>MAX_BYTES:
            raise Hold("앨범 하나는 300장, 240 MiB 이내로 나누세요.")
        if dest:
            with (dest/f"{len(unique):04}.jpg").open("xb") as f:
                f.write(data)
    return f"{len(unique)}장 · 중복 {len(files)-len(unique)}장 · {total/(1<<20):.2f} MiB"


def process(mode,source,expected=1,recursive=False,sd=None,album="",notify=lambda msg:None,font_size=26):
    if not str(source).strip() or (sd is not None and not str(sd).strip()):
        raise Hold("경로를 지정하세요.")
    if mode=="comic" and not 1<=expected<=MAX_ITEMS:
        raise Hold("권수는 1~300 사이로 입력하세요.")
    source=Path(source)
    if mode not in ("comic","photo","novel") or not ((mode in ("comic","novel") and source.is_file()) or (mode=="photo" and source.is_dir())):
        raise Hold("원본 파일 또는 폴더를 확인하세요.")
    def run(dest):
        if mode=="novel":
            from novel import convert
            try:
                return convert(source,font_size,dest,notify)
            except ValueError as exc:
                raise Hold(str(exc)) from exc
        return comics(source,expected,dest,notify) if mode=="comic" else photos(source,recursive,dest,notify)
    if sd is None:
        return run(None)
    root=Path(sd).resolve()
    if not root.is_dir() or not album.strip():
        raise Hold("PC, NAS 또는 SD의 출력 위치와 새 앨범 이름을 지정하세요.")
    target=album_dir(root,album)
    if mode!="photo" and len(target.relative_to(root/"cookingfoil"/"photos").parts)>11:
        raise Hold("책을 담을 폴더는 11단계까지만 허용합니다.")
    if target.exists() or target.is_symlink() or target.is_relative_to(source.resolve()):
        raise Hold("기존 폴더와 원본 내부에는 저장하지 않습니다. 새 앨범을 선택하세요.")
    target.parent.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(dir=target.parent,prefix=".p4-") as tmp:
        stage=Path(tmp)/"media"
        stage.mkdir()
        message=run(stage)
        if target.exists():
            raise Hold("같은 이름의 폴더가 생성되어 작업을 중단합니다.")
        stage.rename(target)
    return message
