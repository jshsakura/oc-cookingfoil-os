"""Build the read-only SD viewer bundle and its matching local allowlist entry."""
from pathlib import Path
import hashlib, json, struct, sys, zipfile, zlib

app=Path(sys.argv[1]).read_bytes()
if app[:8]!=b'FOILAPP1':
    raise ValueError("Expected a Foil app")
pieces={}
for i in range(struct.unpack_from('<H',app,8)[0]):
    name,start,n,size=struct.unpack_from('<20sIII',app,12+32*i)
    data=app[start:start+n]
    data=data if size==n else zlib.decompress(data)
    if len(data)!=size:
        raise ValueError("Truncated piece")
    pieces[name.rstrip(bytes(1))]=data
if json.loads(pieces[b'app.json'])['id']!='image-viewer':
    raise ValueError("Wrong application")
font=Path(sys.argv[3] if len(sys.argv)>3 else Path(sys.argv[1]).with_name('reader.bin')).read_bytes()
if font[:4]!=b'FNT1' or len(font)>800000:raise ValueError('reader.bin')
atlas=zlib.decompress(font[12:])
if struct.unpack_from('<II',font,4)!=(len(atlas),zlib.crc32(atlas)):raise ValueError('font CRC')
with zipfile.ZipFile(sys.argv[2],'w',zipfile.ZIP_DEFLATED) as out:
    out.writestr('cookingfoil/games/ImageViewer.foil',app)
    out.writestr('cookingfoil/config/image-viewer.sha',hashlib.sha256(pieces[b'app.wasm']).digest())
    out.writestr('cookingfoil/imageviewer/reader.bin',font)
    out.writestr('cookingfoil/photos/',b'')
