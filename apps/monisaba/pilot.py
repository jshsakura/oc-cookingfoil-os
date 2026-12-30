"""Runs an app that plays by itself (pilot.h) on the player of monipath/make/player.c, and gives back what it kept."""
import json, os, subprocess, sys, tempfile, time
from pathlib import Path


def run(folder, argv):
    """argv: <player> <folder for pictures> lying|standing [pictures of play] [a photograph every so many]. Returns (code, said, kept, pictures)."""
    player, out, way = argv[0], Path(argv[1]), argv[2]
    count, every = int(argv[3]) if len(argv) > 3 else 40000, int(argv[4]) if len(argv) > 4 else 0
    W, H = (1024, 600) if way == "lying" else (600, 1024)
    out.mkdir(parents=True, exist_ok=True)
    spec = json.loads((folder / "foil.json").read_text())
    names = [n for part in ("letters", "pictures", "pieces") for n in spec[part]]
    if twice := {n for n in names if names.count(n) > 1}:
        sys.exit(f"one name for two things in foil.json: {twice}")
    here = lambda f: str((folder / f).resolve())
    spec["sources"], spec["flags"] = [here(s) for s in spec["sources"]], spec["flags"] + [f"-DPILOT={os.environ.get('SEED') or int(time.time())}u"] + (["-DWHOLE"] if "WHOLE" in os.environ else [])
    for v in spec["letters"].values():
        v["font"] = here(v["font"])
    for v in spec["pictures"].values():
        v["file"] = here(v["file"])
    spec["pieces"] = {k: here(v) for k, v in spec["pieces"].items()}
    spec["parts"] = {k: here(v) for k, v in spec.get("parts", {}).items()}
    with tempfile.TemporaryDirectory() as tmp:
        Path(tmp, "foil.json").write_text(json.dumps(spec))
        app = f"{tmp}/pilot.foil"
        subprocess.run(["uv", "run", "-q", "--with", "pillow", "python", str(Path(__file__).resolve().parents[2] / "tools/foil/build.py"), tmp, app], check=True, stdout=subprocess.DEVNULL)
        script = []
        for i in range(count // (every or count)):
            script += [f"- {every or count}"] + ([f"shot {way}-{i:04}"] if every else [])
        script += [f"turn {H} {W}", "- 300", f"turn {W} {H}", "- 300", "mark all"]
        r = subprocess.run([player, app, f"{tmp}/save", str(W), str(H), str(out)], input="\n".join(script) + "\n", text=True, capture_output=True)
        saved = [f for f in Path(tmp).iterdir() if f.name.startswith("save")]
        said = r.stdout + r.stderr
        print(way, said.strip()[-700:])
        return r.returncode, said, saved[0].read_bytes() if saved else b"", count
