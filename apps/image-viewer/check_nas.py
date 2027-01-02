"""Read one supported image into memory without changing the source or SD."""
import argparse
import getpass
from pathlib import Path
import sys
import urllib.parse as url
from import_photos import local, dav, ftp, preview


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", help="local folder, mounted share, https://, ftp:// or ftps://")
    parser.add_argument("--user", default="")
    args = parser.parse_args()
    if "://" not in args.source:
        if args.user:
            parser.error("Use the signed-in Windows account for shared folders.")
        source = local(Path(args.source))
    else:
        parts = url.urlsplit(args.source)
        if (parts.scheme not in ("https","ftp","ftps") or not parts.hostname or
                parts.username is not None or parts.query or parts.fragment):
            parser.error("Provide a folder URL without credentials, tokens or fragments.")
        if parts.scheme == "ftp" and args.user:
            parser.error("Use HTTPS or FTPS for password authentication on PC.")
        password = getpass.getpass("Password: ") if args.user else ""
        source = (dav(args.source.rstrip("/")+"/",args.user,password)
                  if parts.scheme=="https" else ftp(parts,args.user,password))
    try:
        sample = next(source,None)
        if not sample:
            if "://" not in args.source:
                from prepare_book import prepare
                for path in Path(args.source).iterdir():
                    if path.suffix.lower() in (".zip",".cbz",".pdf") and not path.is_symlink() and path.is_file():
                        prepare(path)
                        return
            sys.exit("No supported image directly in this folder.")
        _, read = sample
        data = read()
        preview(data)
        print("PASS PC listing, read and conversion of one image. No SD writes.")
    finally:
        source.close()


if __name__=="__main__":
    try:
        main()
    except Exception as exc:
        sys.exit("FAIL PC folder check: "+type(exc).__name__)
