"""Build an SD atlas from the two system Hangul subsets and a CP949 lookup."""
import struct, sys, zlib
from pathlib import Path
from PIL import ImageFont, Image, ImageDraw

root=Path(__file__).resolve().parents[2]
fonts=[ImageFont.truetype(str(root/'ui/assets'/name),22,layout_engine=ImageFont.Layout.BASIC)
       for name in ['foil_bold.otf','foil_more.ttf']]
atlas=bytearray()
for cp in [*range(32,127),*range(0xac00,0xd7a4),*range(0x2000,0x2070),*range(0x3000,0x3040)]:
    ch=chr(cp)
    im=Image.new("L",(24,24))
    if ch!=' ':
        for font in fonts:
            if font.getmask(ch).getbbox():
                x,y,r,b=font.getbbox(ch)
                ImageDraw.Draw(im).text(((24-r+x)//2-x,21-font.getmetrics()[0]),ch,font=font,fill=255)
                break
    p=im.tobytes()
    for i in range(0,len(p),4):
        atlas.append((p[i]&192)|((p[i+1]>>2)&48)|((p[i+2]>>4)&12)|(p[i+3]>>6))
for hi in range(129,255):
    for lo in range(65,255):
        s=bytes((hi,lo)).decode('cp949','replace')
        atlas.extend(struct.pack('<H',ord(s) if len(s)==1 else 0xfffd))
compressed=zlib.compress(atlas,9)
Path(sys.argv[1]).write_bytes(b'FNT1'+struct.pack('<II',len(atlas),zlib.crc32(atlas))+compressed)
print("reader atlas",len(atlas),len(compressed))
