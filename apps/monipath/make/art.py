#!/usr/bin/env python3
"""Makes every picture of apps/monipath:  art.py <folder of the 3D cat pages> <chromium headless shell>

  uv run --with playwright --with pillow apps/monipath/make/art.py ...

Moni and Saba are taken from their own 3D models; the pages are only read. The words are Noto Color Emoji
(SIL Open Font License) with the outline of the cats. The meadow and the buttons are drawn here.
"""
import base64, functools, http.server, io, math, random, sys, threading
from pathlib import Path

from PIL import Image, ImageChops, ImageFilter, ImageStat
from playwright.sync_api import sync_playwright

OUT = Path(__file__).resolve().parents[1] / "art"
INK = "#1c1a1c"
WORDS = "🎒🦋🐿️📻🧢🍌🦁🥛🚗🧀🐘🐰🍇🦛🍦⚾🍢🦊🦆🪀☂️🦄🎵🦷"

CATS = '''<!doctype html><script type="importmap">{"imports":{"three":"./vendor/three-0.187.0/build/three.module.js",
"three/addons/":"./vendor/three-0.187.0/examples/jsm/"}}</script><script type="module">
import * as THREE from 'three';
import { CAT_LOOKS, SHARED_GEAR } from './looks.js';
import { weighCat, baseWeightOf } from './constitution.js';
import { createActor } from './actor.js';
import { loadMotion } from './motion.js';
import { preloadArtHeads } from './artHead.js';
import { createStage } from './stage.js';
const [motion] = await Promise.all([loadMotion(), preloadArtHeads()]);
const canvas = document.createElement('canvas');
const { renderer, scene } = createStage(canvas);
renderer.setPixelRatio(1);
renderer.setSize(720, 720, false);
scene.background = null;
const lasts = (name) => { for (const m of motion) for (const c of m.clips) if (c.name === name) return c.duration; return 2; };
window.bake = (cat, pose, clip, expression, turn, count, still, pace) => {
  const outfit = cat === 'moni' ? { cap: true, necklace: true } : { glasses: true };
  const actor = createActor(weighCat(cat, CAT_LOOKS[cat], baseWeightOf(cat)), motion, { pose, expression, outfit });
  actor.root.traverse((node) => { node.frustumCulled = false; });
  actor.root.rotation.y = turn;
  scene.add(actor.root);
  const camera = new THREE.OrthographicCamera(-3.1, 3.1, 3.1, -3.1, 0.1, 100);
  camera.layers.enableAll();
  camera.position.set(0, 2.95, 30);
  camera.lookAt(0, 2.7, 0);
  // The legs go by the way that is made, so a cat that walks does walk, and the camera beside it.
  const lap = pace ? count / 30 : lasts(clip), from = pace ? 2 : still.length ? Math.max(1, lap * still[0]) : still ? 1.4 : Math.max(1, Math.ceil(1 / lap)) * lap, shots = [];
  let now = 0;
  for (let i = 0; i < count; i += 1) {
    const until = from + (still.length ? still[1] : lap / count) * i;
    while (now < until - 1e-6) { const next = Math.min(until, now + 1 / 30), way = (next - now) * pace; now = next;
      actor.root.position.x += Math.sin(turn) * way; actor.root.position.z += Math.cos(turn) * way; actor.update(now); }
    camera.position.x = actor.root.position.x; camera.position.z = actor.root.position.z + 30;
    actor.root.updateMatrixWorld(true);
    renderer.setClearColor(0x000000, 0);
    renderer.render(scene, camera);
    shots.push(canvas.toDataURL('image/png'));
  }
  scene.remove(actor.root);
  return shots;
};
window.ready = true;
</script>'''

# (cat, [(pose, clip, face, turned, pictures, one moment only)], height of a standing cat on the glass)
SHEETS = {
    "moni": ("moni", [("walking", "Walk_Loop", "calm", 1.0, 10, False), ("standing", "Idle_Loop", "calm", 0.3, 6, False),
                      ("cheering", "Dance", "happy", 0.2, 12, False), ("standing", "Idle_Loop", "surprised", 0.3, 1, True)], 128),
    "monibig": ("moni", [("waving", "Wave", "calm", 0.35, 14, False)], 270),
    "saba": ("saba", [("standing", "Idle_Loop", "calm", -0.35, 6, False), ("cheering", "Dance", "happy", -0.2, 12, False),
                      ("waving", "Wave", "calm", -0.35, 14, False)], 214),
}
# Every cat has dances of its own: a tenth of a second between two pictures, and played to and fro.
for name, cat, turn, high, dances in (
        ("md", "moni", 0.2, 204, [("charleston", "Dance Charleston", 0), ("bodyRoll", "Dance Body Roll", 0), ("dab", "Dab", .2), ("jumpingJacks", "Jumping Jacks", 0)]),
        ("sd", "saba", -0.2, 186, [("hipDance", "Dance Reach Hip", 0), ("clapping", "Clapping", 0), ("armPump", "Dance_Arm_Pump", 0), ("hooray", "Cheering_Two_Hands", .1)])):
    for i, (pose, clip, begins) in enumerate(dances):
        SHEETS[f"{name}{i}"] = (cat, [(pose, clip, "happy", turn, 15, [begins, .1])], high)
PACE = 3.2  # how far a second; the cat is about 5 high


class Quiet(http.server.SimpleHTTPRequestHandler):
    def log_message(self, *_):
        pass


def picture(url):
    return Image.open(io.BytesIO(base64.b64decode(url.split(",")[1]))).convert("RGBA")


def once_round(made, count):
    """Two steps out of a long walk: from a picture to the one that is most like it again."""
    small = [m.crop((0, 380, 720, 580)).resize((180, 50)).convert("RGBA") for m in made]
    apart = lambda a, b: sum(ImageStat.Stat(ImageChops.difference(a, b)).sum)
    lap = min(range(12, 40), key=lambda n: sum(apart(small[i], small[i + n]) for i in range(0, 20, 4)))
    print("steps go round in", lap, "pictures")
    return [made[round(i * lap / count)] for i in range(count)]


def cats(browser, pages, only):
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(Quiet, directory=str(pages)))
    threading.Thread(target=server.serve_forever, daemon=True).start()
    page = browser.new_page()
    page.on("pageerror", lambda e: print("page:", e, file=sys.stderr))
    page.route("**/__bake.html", lambda r: r.fulfill(body=CATS, content_type="text/html"))
    page.goto(f"http://127.0.0.1:{server.server_port}/__bake.html")
    page.wait_for_function("window.ready", timeout=60000)
    for name, (cat, moves, high) in SHEETS.items():
        if only and not name.startswith(tuple(only)):
            continue
        shots = []
        for pose, clip, face, turn, count, still in moves:
            pace = PACE if pose == "walking" else 0
            made = [picture(u) for u in page.evaluate("(a) => window.bake(...a)", [cat, pose, clip, face, turn, 60 if pace else count, still, pace])]
            shots += once_round(made, count) if pace else made
        boxes = [s.getbbox() for s in shots]
        tall = sorted(b[3] - b[1] for b in boxes)[len(boxes) // 2]
        scale = high / tall
        x0, y0, x1, y1 = min(b[0] for b in boxes), min(b[1] for b in boxes), max(b[2] for b in boxes), max(b[3] for b in boxes)
        half = max(360 - x0, x1 - 360)
        w, h = 2 * math.ceil(half * scale + 1), math.ceil((y1 - y0) * scale + 2)
        sheet = Image.new("RGBA", (w * len(shots), h))
        for i, s in enumerate(shots):
            cut = s.crop((360 - round(w / scale / 2), y1 - round(h / scale), 360 + round(w / scale / 2), y1)).resize((w, h), Image.LANCZOS)
            sheet.paste(cut, (i * w, 0))
        sheet.save(OUT / f"{name}.png")
        print(f'"{name}": {{"file": "art/{name}.png", "cell": [{w}, {h}]}}')


def flower(x, y, c, s=1.0):
    dots = "".join(f'<circle cx="{x + 7 * s * math.cos(a):.1f}" cy="{y + 7 * s * math.sin(a):.1f}" r="{5.4 * s:.1f}" fill="{c}"/>' for a in [i * 1.2566 for i in range(5)])
    return f'<path d="M{x} {y}v{24 * s}" stroke="#4f9a48" stroke-width="4"/>{dots}<circle cx="{x}" cy="{y}" r="{4.6 * s}" fill="#ffd23e"/>'


def tree(x, y, s):
    return (f'<g transform="translate({x} {y}) scale({s})" stroke="{INK}" stroke-width="6" stroke-linejoin="round">'
            '<path d="M-13 0L-9 -70H9L13 0Z" fill="#a8703f"/>'
            '<path d="M0 -190C40 -196 62 -166 56 -140C84 -122 76 -76 40 -70C22 -52 -22 -52 -40 -70C-76 -76 -84 -122 -56 -140C-62 -166 -40 -196 0 -190Z" fill="#69b95a"/></g>'
            f'<g transform="translate({x} {y}) scale({s})"><path d="M-34 -152C-28 -170 -12 -176 2 -174" stroke="#9bd980" stroke-width="10" fill="none" stroke-linecap="round"/></g>')


def cloud(x, y, s):
    return f'<path transform="translate({x} {y}) scale({s})" d="M-70 20C-100 20 -100 -16 -68 -18C-64 -50 -14 -58 0 -30C22 -48 60 -34 56 -8C90 -8 90 20 62 20Z" fill="#fff"/>'


def meadow(w, h):
    random.seed(7)
    far, close = h * 0.52, h * 0.70
    s = f'<rect width="{w}" height="{h}" fill="#bfe8f7"/><rect y="{h * .30}" width="{w}" height="{h}" fill="#d3f0f8"/>'
    s += cloud(w * .30, h * .13, 1) + cloud(w * .86, h * .10, 1.15) + cloud(w * .60, h * .24, .7)
    s += f'<path d="M0 {far}C{w * .2} {far - 90} {w * .36} {far - 60} {w * .52} {far}C{w * .7} {far - 80} {w * .9} {far - 70} {w} {far - 10}V{h}H0Z" fill="#aede8c"/>'
    s += tree(w * .06, far + 26, .8) + tree(w * .95, far + 30, .95) + tree(w * .62, far + 12, .55)
    s += f'<path d="M0 {close}C{w * .3} {close - 50} {w * .7} {close + 30} {w} {close - 26}V{h}H0Z" fill="#8fd071"/>'
    for _ in range(int(w * h / 17000)):
        x, y = random.randint(10, w - 10), random.randint(int(close + 30), h - 16)
        s += f'<path d="M{x} {y}l-6 -13M{x} {y}l0 -17M{x} {y}l6 -13" stroke="#6db653" stroke-width="4" stroke-linecap="round"/>'
    for c in ("#ff8fb4", "#ffffff", "#ff9d5c", "#ffffff", "#ff8fb4", "#c49bff", "#ff9d5c", "#ffffff"):
        s += flower(random.randint(20, w - 20), random.randint(int(close + 40), h - 40), c, 1.2)
    return f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" style="display:block">{s}</svg>'


def button(shape, fill):
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="96" height="100"><circle cx="48" cy="54" r="42" fill="{INK}"/>'
            f'<circle cx="48" cy="48" r="42" fill="{fill}" stroke="{INK}" stroke-width="6"/>'
            f'<g fill="#fff" stroke="{INK}" stroke-width="5" stroke-linejoin="round" stroke-linecap="round">{shape}</g></svg>')


BUTTONS = [
    button('<path d="M48 22L74 46H67V70H29V46H22Z"/><path d="M42 70V56H54V70" fill="#1c1a1c"/>', "#7cc4f0"),
    button('<path d="M22 40H34L50 26V70L34 56H22Z"/><path d="M60 38Q67 48 60 58M68 31Q79 48 68 65" fill="none"/>', "#ffc93c"),
    button('<path d="M24 40H48V25L74 48L48 71V56H24Z"/>', "#ff8a5c"),
    button('<path d="M66 34A23 23 0 1 0 71 52" fill="none" stroke="#1c1a1c" stroke-width="15"/><path d="M66 34A23 23 0 1 0 71 52" fill="none" stroke="#fff" stroke-width="7"/><path d="M56 42L80 44L76 21Z"/>', "#8ed36f"),
]


def shot(page, html, w, h):
    page.set_viewport_size({"width": w, "height": h})
    page.set_content(f'<style>*{{margin:0}}body{{background:transparent;overflow:hidden}}</style>{html}')
    return Image.open(io.BytesIO(page.screenshot(omit_background=True))).convert("RGBA")


def outlined(im, thick):
    """The dark line that the cats have, round any picture."""
    alpha = im.getchannel("A").point(lambda v: 255 if v > 90 else 0)
    for _ in range(thick):
        alpha = alpha.filter(ImageFilter.MaxFilter(3)) if _ % 2 else alpha.filter(ImageFilter.GaussianBlur(1.2)).point(lambda v: 255 if v > 24 else 0)
    line = Image.new("RGBA", im.size, INK)
    line.putalpha(alpha.filter(ImageFilter.GaussianBlur(0.8)))
    return Image.alpha_composite(line, im)


def emoji(page, c, size, box, thick):
    im = shot(page, f'<div style="width:{box * 2}px;height:{box * 2}px;display:grid;place-items:center;font:{size}px/1 Noto Color Emoji">{c}</div>', box * 2, box * 2)
    im = im.crop(im.getbbox())
    im.thumbnail((box - thick * 2 - 4,) * 2, Image.LANCZOS)
    out = Image.new("RGBA", (box, box))
    out.paste(im, ((box - im.width) // 2, (box - im.height) // 2))
    return outlined(out, thick)


def words():
    out, i = [], 0
    while i < len(WORDS):
        n = 2 if WORDS[i + 1:i + 2] == "\ufe0f" else 1
        out.append(WORDS[i:i + n])
        i += n
    return out


def drawn(browser):
    page = browser.new_page()
    for name, w, h in (("lying", 1024, 600), ("standing", 600, 1024)):
        shot(page, meadow(w, h), w, h).save(OUT / f"{name}.png")
    sheet = Image.new("RGBA", (96 * len(BUTTONS), 100))
    for i, b in enumerate(BUTTONS):
        sheet.paste(shot(page, b, 96, 100), (96 * i, 0))
    sheet.save(OUT / "button.png")
    list_ = words()
    assert len(list_) == 24, len(list_)
    for i, c in enumerate(list_):
        emoji(page, c, 260, 230, 5).save(OUT / f"w{i}.png")
    emoji(page, "🐟", 60, 48, 3).save(OUT / "fish.png")


def main():
    OUT.mkdir(exist_ok=True)
    with sync_playwright() as p:
        browser = p.chromium.launch(executable_path=sys.argv[2], args=["--use-gl=angle", "--use-angle=swiftshader", "--enable-unsafe-swiftshader"])
        if "cats" not in sys.argv[3:]:
            drawn(browser)
        cats(browser, Path(sys.argv[1]), [a for a in sys.argv[3:] if a != "cats"])
        browser.close()


if __name__ == "__main__":
    main()
