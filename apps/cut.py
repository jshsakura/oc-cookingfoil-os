"""Cuts what paint.py drew: off its plain ground, down to few colours, into sheets."""
import numpy as np
from PIL import Image, ImageDraw, ImageFilter
from scipy import ndimage

INK = (28, 26, 28)


def cut(im, far=95):
    """Without its plain ground; the rim that is mixed with the ground becomes ink, as the outline is."""
    a = np.asarray(im.convert("RGB")).astype(int)
    ground = np.median(np.concatenate([a[:8].reshape(-1, 3), a[-8:].reshape(-1, 3)]), axis=0)
    off = np.abs(a - ground).sum(axis=2) > far
    parts, n = ndimage.label(off)
    size = ndimage.sum(off, parts, range(1, n + 1))
    keep = np.isin(parts, [i + 1 for i, s in enumerate(size) if s > 400])
    # Mixed with the ground: near it, and of its hue rather than dark or light.
    rim = keep & ndimage.binary_dilation(~keep, iterations=4)
    lean = (a - a.mean(axis=2, keepdims=True)) @ (ground - ground.mean()) / (np.linalg.norm(ground - ground.mean()) + 1)
    b = a.copy()
    b[rim & (lean > 12)] = INK
    return Image.fromarray(np.dstack([b, keep * 255]).astype("uint8"), "RGBA")


def few(im, n):
    """At most n colours, chosen by a better hand than the packer's, and a rim of ink in five steps."""
    a = im.getchannel("A").point(lambda v: min(255, round(v / 51) * 51))
    q = im.convert("RGB").quantize(n, method=Image.Quantize.MEDIANCUT, kmeans=2, dither=Image.Dither.NONE).convert("RGB")
    ink = Image.new("RGB", im.size, INK)
    q = Image.composite(q, ink, a.point(lambda v: 255 if v == 255 else 0))
    q.putalpha(a)
    clear = Image.new("RGBA", im.size, (0, 0, 0, 0))
    return Image.composite(q, clear, a.point(lambda v: 255 if v else 0))


def cloth(w, h, k=3):
    """Where the snacks lie."""
    im = Image.new("RGBA", (w * k, (h + 6) * k))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle((0, 6 * k, w * k - 1, (h + 6) * k - 1), 22 * k, fill="#d99c58")
    d.rounded_rectangle((0, 0, w * k - 1, h * k - 1), 22 * k, fill=INK)
    m, checks, s = Image.new("L", im.size), Image.new("RGBA", im.size, "#fff6e6"), 24 * k
    ImageDraw.Draw(m).rounded_rectangle((4 * k, 4 * k, (w - 4) * k, (h - 4) * k), 18 * k, fill=255)
    c = ImageDraw.Draw(checks)
    for i in range(im.width // s + 1):
        for j in range(im.height // s + 1):
            if i % 2 or j % 2:
                c.rectangle((i * s, j * s, i * s + s - 1, j * s + s - 1), fill="#ffb3c8" if i % 2 and j % 2 else "#ffdbe4")
    im.paste(checks, (0, 0), m)
    return im.resize((w, h + 6), Image.LANCZOS)


def plain(im):
    """The small stains of the model go, the lines stay."""
    im = im.filter(ImageFilter.MedianFilter(3))
    return im.quantize(200, method=Image.Quantize.MEDIANCUT, kmeans=2, dither=Image.Dither.NONE).convert("RGB")


def things(im, count):
    """The separate things on a sheet, from left to right, row by row."""
    im = cut(im)
    solid = ndimage.binary_dilation(np.asarray(im)[..., 3] > 0, iterations=6)
    parts, n = ndimage.label(solid)
    boxes = sorted(ndimage.find_objects(parts), key=lambda b: -(b[0].stop - b[0].start) * (b[1].stop - b[1].start))[:count]
    boxes.sort(key=lambda b: (round((b[0].start + b[0].stop) / 2 / im.height * 2 - .5), b[1].start))
    return [im.crop((b[1].start + 5, b[0].start + 5, b[1].stop - 5, b[0].stop - 5)) for b in boxes]


def fit(im, w, h, n=None):
    im = im.copy()
    k = min(w / im.width, h / im.height)
    im = im.resize((round(im.width * k), round(im.height * k)), Image.LANCZOS)
    cell = Image.new("RGBA", (w, h))
    cell.paste(im, ((w - im.width) // 2, h - im.height if n else (h - im.height) // 2))
    return cell
