"""Speaks a list of lines with Supertonic 3 and keeps them as 16 kHz mono IMA ADPCM, as docs/FOIL.md asks. Needs ffmpeg."""
import subprocess, sys
from pathlib import Path

import numpy as np
from supertonic import TTS

RATE = 16000


def ffmpeg(data, *how):
    return subprocess.run(["ffmpeg", "-loglevel", "error", *how], input=data, capture_output=True, check=True).stdout


def spoken(tts, style, text):
    """What is said, without the silence before and after. A letter or a word alone is said slowly."""
    alone = " " not in text and not text.endswith("!")
    # A single syllable comes out too short now and then: once more, and slower.
    for speed in (0.7, 0.6, 0.5) if alone else (0.9,):
        wav, _ = tts.synthesize(text=text + ("." if alone else ""), voice_style=style, total_steps=10, speed=speed, lang="ko")
        wav = np.asarray(wav, "<f4").squeeze()
        n = tts.sample_rate // 100
        loud = np.sqrt((wav[:len(wav) // n * n].reshape(-1, n) ** 2).mean(1))
        on = np.flatnonzero(loud > loud.max() * 0.02)
        wav = wav[max(0, on[0] - 4) * n:(on[-1] + 9) * n]
        if len(wav) / tts.sample_rate >= 0.3:
            return wav
    sys.exit(f"{text}: only {len(wav) / tts.sample_rate:.2f} s, something was cut off")


def record(out, lines, voices, model, only=()):
    """lines: {name: (who, text, ...)}, voices: {who: a voice of the model}. only: names, or the letters before the numbers of a deck."""
    tts = TTS(model_dir=Path(model) / "model", auto_download=False, intra_op_num_threads=4)
    style = {who: tts.get_voice_style(voice_name=v) for who, v in voices.items()}
    out.mkdir(exist_ok=True)
    for name, (who, *texts) in lines.items():
        if only and name not in only and name.rstrip("0123456789") not in only:
            continue
        rest = np.zeros(int(tts.sample_rate * 0.3), "<f4")
        wav = np.concatenate([p for t in texts for p in (spoken(tts, style[who], t), rest)][:-1])
        wav = wav * min(0.89 / np.abs(wav).max(), 0.13 / np.sqrt((wav ** 2).mean()))
        ffmpeg(wav.astype("<f4").tobytes(), "-y", "-f", "f32le", "-ar", str(tts.sample_rate), "-ac", "1", "-i", "-", "-ar", str(RATE), "-c:a", "adpcm_ima_wav",
               "-map_metadata", "-1", "-fflags", "+bitexact", str(out / f"{name}.wav"))
        print(name, *texts, round(len(wav) / tts.sample_rate, 2), flush=True)
