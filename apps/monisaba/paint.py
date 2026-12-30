"""Draws pictures in the manner of Moni and Saba with FLUX.2 klein 9B on the ComfyUI of this house.

    from paint import draw
    draw(prompt, (w, h), seed, refs=[Image, ...])     # gives a PIL image; the refs are image 1, 2, ... of the prompt
"""
import io, json, time, urllib.request, uuid
from pathlib import Path

from PIL import Image

BASE = "http://127.0.0.1:30320"
ART = Path(__file__).resolve().parent / "monipath/art"


def cats():
    """Moni and Saba side by side on white: what the drawings are to look like."""
    im = Image.new("RGBA", (560, 440), "white")
    for name, size, x in (("monibig", (174, 276), 50), ("saba", (184, 223), 300)):
        cat = Image.open(ART / f"{name}.png").convert("RGBA").crop((0, 0, *size))
        cat = cat.resize((int(size[0] * 1.35), int(size[1] * 1.35)), Image.LANCZOS)
        im.alpha_composite(cat, (x, 420 - cat.height))
    return im.convert("RGB")


def _ask(path, data=None, kind="application/json"):
    with urllib.request.urlopen(urllib.request.Request(BASE + path, data, {"Content-Type": kind} if data else {})) as r:
        return r.read()


def _upload(im):
    b, line = io.BytesIO(), uuid.uuid4().hex
    im.convert("RGB").save(b, "PNG")
    body = (f'--{line}\r\nContent-Disposition: form-data; name="image"; filename="foil-{line}.png"\r\nContent-Type: image/png\r\n\r\n'.encode() + b.getvalue()
            + f"\r\n--{line}--\r\n".encode())
    return json.loads(_ask("/upload/image", body, f"multipart/form-data; boundary={line}"))["name"]


def draw(prompt, size, seed, refs=(), steps=4, area=.5):
    w, h = size
    g = {"1": ("UnetLoaderGGUF", {"unet_name": "flux-2-klein-9b-Q4_K_M.gguf"}), "2": ("CLIPLoader", {"clip_name": "qwen_3_8b_fp4mixed.safetensors", "type": "flux2"}),
         "3": ("VAELoader", {"vae_name": "flux2-vae.safetensors"}), "4": ("CLIPTextEncode", {"clip": ["2", 0], "text": prompt}),
         "5": ("ConditioningZeroOut", {"conditioning": ["4", 0]})}
    pos = ["4", 0]
    for i, ref in enumerate(refs):
        a = 10 + i * 5
        g[f"{a}"] = ("LoadImage", {"image": _upload(ref)})
        g[f"{a + 1}"] = ("ImageScaleToTotalPixels", {"image": [f"{a}", 0], "upscale_method": "lanczos", "megapixels": area, "resolution_steps": 16})
        g[f"{a + 2}"] = ("VAEEncode", {"pixels": [f"{a + 1}", 0], "vae": ["3", 0]})
        g[f"{a + 3}"] = ("ReferenceLatent", {"conditioning": pos, "latent": [f"{a + 2}", 0]})
        pos = [f"{a + 3}", 0]
    g |= {"40": ("EmptyFlux2LatentImage", {"width": w, "height": h, "batch_size": 1}), "41": ("Flux2Scheduler", {"steps": steps, "width": w, "height": h}),
          "42": ("KSamplerSelect", {"sampler_name": "euler"}), "43": ("RandomNoise", {"noise_seed": seed}),
          "44": ("CFGGuider", {"model": ["1", 0], "positive": pos, "negative": ["5", 0], "cfg": 1.0}),
          "45": ("SamplerCustomAdvanced", {"noise": ["43", 0], "guider": ["44", 0], "sampler": ["42", 0], "sigmas": ["41", 0], "latent_image": ["40", 0]}),
          "46": ("VAEDecode", {"samples": ["45", 0], "vae": ["3", 0]}), "47": ("PreviewImage", {"images": ["46", 0]})}
    g = {k: {"class_type": c, "inputs": i} for k, (c, i) in g.items()}
    pid = json.loads(_ask("/prompt", json.dumps({"prompt": g}).encode()))["prompt_id"]
    while not (h := json.loads(_ask(f"/history/{pid}"))):
        time.sleep(1)
    found = [i for o in h[pid]["outputs"].values() for i in o.get("images", [])]
    if not found:
        raise RuntimeError(json.dumps(h[pid]["status"])[-900:])
    f = found[0]
    return Image.open(io.BytesIO(_ask(f"/view?filename={f['filename']}&subfolder={f['subfolder']}&type={f['type']}"))).convert("RGB")
