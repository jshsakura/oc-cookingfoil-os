"""Draws the large pictures on the sleeves of the tablet's games: python3 tools/sleeves.py
Each is 96 x 96, four bits of ink and four of its light part, as pairs of how many and what."""
import contextlib, io, runpy
from pathlib import Path

HERE = Path(__file__).parent
with contextlib.redirect_stdout(io.StringIO()):
    icons = runpy.run_path(str(HERE / 'icons.py'), run_name='sleeves')
# The order is that of Face in rust/tablet/src/juke.rs.
NAMES = ['shop']
SIDE = 96


def alpha(shape, width):
    svg = ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="#000" '
           f'stroke-width="{width}" stroke-linecap="round" stroke-linejoin="round">{shape}</svg>')
    return icons['draw'](svg, SIDE, SIDE).getchannel('A').tobytes()


out = bytearray()
for name in NAMES:
    cells = [(a >> 4) << 4 | b >> 4 for a, b in zip(alpha(icons['P'][name], 1.9), alpha(icons['SPOTS'][name], 2.1))]
    at = 0
    while at < len(cells):
        n = 1
        while n < 255 and at + n < len(cells) and cells[at + n] == cells[at]:
            n += 1
        out += bytes((n, cells[at]))
        at += n
(HERE / '../rust/tablet/src/sleeves.bin').write_bytes(out)
print(len(out), 'bytes')
