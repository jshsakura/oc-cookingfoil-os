"""Copy screen-sized JPEG previews from one folder into an SD photo library."""
import argparse
import base64
import ftplib
import getpass
import hashlib
import io
import ntpath
from pathlib import Path, PureWindowsPath
import ssl
import urllib.parse as url
import urllib.request as http
import xml.etree.ElementTree as ET
from PIL import Image, ImageOps

LIMIT = 32 << 20
FORMATS = {".jpg", ".jpeg", ".png", ".webp", ".bmp"}
Image.MAX_IMAGE_PIXELS = 32_000_000


def supported(name):
    return (name and not name.startswith(".") and not any(c in name for c in "/\\:\r\n")
            and Path(name).suffix.lower() in FORMATS)


def limited(stream, limit=LIMIT):
    data = stream.read(limit + 1)
    if len(data) > limit:
        raise ValueError("size limit exceeded")
    return data


class NoRedirect(http.HTTPRedirectHandler):
    def redirect_request(self, *args):
        return None


def dav_names(base, xml):
    if b"<!DOCTYPE" in xml.upper() or b"\x00" in xml:
        raise ValueError("invalid XML")
    root = ET.fromstring(xml)
    if root.tag != "{DAV:}multistatus":
        raise ValueError("not a DAV listing")
    parent = url.urlsplit(base)
    prefix = url.unquote(parent.path)
    for item in root.findall("{DAV:}response"):
        href = item.findtext("{DAV:}href")
        if not href or item.find(".//{DAV:}collection") is not None:
            continue
        child = url.urlsplit(url.urljoin(base, href))
        if (child.scheme, child.netloc) != (parent.scheme, parent.netloc) or child.query or child.fragment:
            continue
        path = url.unquote(child.path)
        if path.startswith(prefix) and supported(path[len(prefix):]):
            yield path[len(prefix):]


def dav(base, user, password):
    opener = http.build_opener(NoRedirect)
    def fetch(target, listing=False):
        headers = {}
        if user:
            token = base64.b64encode((user+":"+password).encode()).decode()
            headers["Authorization"] = "Basic "+token
        if listing:
            headers.update({"Depth":"1", "Content-Type":"application/xml"})
        body = b'<propfind xmlns="DAV:"><prop><resourcetype/></prop></propfind>' if listing else None
        req = http.Request(target, body, headers, method="PROPFIND" if listing else "GET")
        with opener.open(req, timeout=20) as response:
            if response.status != (207 if listing else 200):
                raise ValueError("unexpected DAV response")
            return limited(response, (4 << 20) if listing else LIMIT)
    for name in sorted(set(dav_names(base, fetch(base, True)))):
        yield name, lambda n=name: fetch(base+url.quote(n,safe=""))


def ftp(parts, user, password):
    secure = parts.scheme == "ftps"
    client = ftplib.FTP_TLS(context=ssl.create_default_context()) if secure else ftplib.FTP()
    with client:
        client.connect(parts.hostname, parts.port or 21, timeout=20)
        client.login(user or "anonymous", password)
        if secure:
            client.prot_p()
        client.cwd(url.unquote(parts.path or "/"))
        def fetch(name):
            buf = io.BytesIO()
            def write(block):
                if buf.tell()+len(block)>LIMIT:
                    raise ValueError("size limit exceeded")
                buf.write(block)
            client.retrbinary("RETR "+name, write)
            return buf.getvalue()
        for item in sorted(client.nlst()):
            name = item.split("/")[-1]
            if supported(name):
                yield name, lambda n=name: fetch(n)


def local(folder):
    def read(path):
        with path.open("rb") as f:
            return limited(f)
    for p in sorted(folder.iterdir()):
        if supported(p.name) and p.is_file() and not p.is_symlink():
            yield p.name, lambda path=p: read(path)


def album_dir(sd,album):
    root=sd.resolve()
    target=root/"cookingfoil"/"photos"
    if album:
        parts=album.replace("\\","/").split("/")
        if len(parts)>12 or len(album.encode("utf8"))>460:
            raise ValueError("Album path too long")
        for part in parts:
            if (not part or part.startswith(".") or part.endswith((" ","."))
                or len(part.encode("utf8"))>98 or (ntpath.isreserved(part) if hasattr(ntpath,"isreserved") else PureWindowsPath(part).is_reserved())
                or any(c in '<>:"|?*' or ord(c)<32 for c in part)):
                raise ValueError("Invalid album folder")
            target/=part
    if not target.resolve().is_relative_to(root) or target.resolve()!=target:
        raise ValueError("Album path outside SD or redirected")
    return target


def preview(data,comic=False):
    box=(1024,2048) if comic else (1024,600)
    with Image.open(io.BytesIO(data)) as im:
        if im.width*im.height > Image.MAX_IMAGE_PIXELS:
            raise ValueError("pixel limit exceeded")
        im.draft("RGB", box)
        im = ImageOps.exif_transpose(im)
        im.thumbnail(box, Image.Resampling.LANCZOS)
        buf = io.BytesIO()
        im.convert("RGB").save(buf,"JPEG",quality=90,progressive=False)
        return buf.getvalue()


def copy_photos(source, target, comic=False):
    target.mkdir(parents=True,exist_ok=True)
    count = sum(p.suffix.lower() in (".jpg",".jpeg") for p in target.iterdir())
    added = skipped = errors = 0
    for name, read in source:
        if count >= 300:
            print("사진 300장 한도에 도달했습니다.")
            break
        try:
            data = preview(read(),comic)
        except (ValueError, OSError, Image.DecompressionBombError) as exc:
            print("건너뜀", name, type(exc).__name__)
            errors += 1
            continue
        if comic:
            # Preserve numeric page order and repeated artwork under distinct names.
            stem="".join(c if c.isalnum() or c in " -_" else "_" for c in Path(name).stem)
            stem=stem.encode("utf8")[:72].decode("utf8","ignore")
            key=hashlib.sha256(name.encode("utf8")).hexdigest()[:12]
            dest=target/(stem+"-"+key+".jpg")
        else:
            dest=target/("view-"+hashlib.sha256(data).hexdigest()[:24]+".jpg")
        try:
            f = dest.open("xb")
        except FileExistsError:
            if comic and (dest.is_symlink() or not dest.is_file() or dest.stat().st_size!=len(data) or dest.read_bytes()!=data):
                print("기존 페이지 유지",name)
                errors+=1
                continue
            skipped += 1
            continue
        try:
            with f:
                f.write(data)
        except OSError:
            dest.unlink(missing_ok=True)
            raise
        added += 1
        count += 1
    print(f"추가 {added}장, 중복 {skipped}장, 오류 {errors}장")
    return errors


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source")
    parser.add_argument("sd",type=Path)
    parser.add_argument("--user",default="")
    parser.add_argument("--album",default="",help="SD photos 하위 경로, 예: Family/Trips")
    parser.add_argument("--comic",action="store_true",help="페이지 순서와 세로 해상도 유지")
    args = parser.parse_args()
    if args.comic and not args.album:
        parser.error("--comic requires --album")
    try:
        target=album_dir(args.sd,args.album)
    except ValueError as e:
        parser.error(str(e))
    if not args.sd.is_dir():
        parser.error("SD root must already exist")
    if "://" in args.source:
        parts = url.urlsplit(args.source)
        if (not parts.hostname or parts.username is not None or parts.query or parts.fragment
                or parts.scheme not in ("https","ftp","ftps")):
            parser.error("Use a folder URL without credentials or query parameters")
        if parts.scheme=="ftp" and args.user:
            parser.error("For login use explicit FTPS or HTTPS WebDAV. FTP is anonymous only.")
        password = getpass.getpass("NAS password: ") if args.user else ""
        source = (dav(args.source.rstrip("/")+"/",args.user,password)
                  if parts.scheme=="https" else ftp(parts,args.user,password))
    else:
        source = local(Path(args.source))
    try:
        return int(bool(copy_photos(source,target,args.comic)))
    finally:
        source.close()


if __name__=="__main__":
    raise SystemExit(main())
