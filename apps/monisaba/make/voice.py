#!/usr/bin/env python3
"""Makes the recordings of the stage where a game is chosen, with Supertonic 3:  voice.py <folder with its model>"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "monipath/make"))
from speak import record

LINES = {"hello": ("moni", "안녕! 모니랑 사바랑 신나게 놀자!"), "choose": ("saba", "무슨 놀이 할까? 하나 골라 봐.")}
record(Path(__file__).resolve().parents[1] / "voice", LINES, {"moni": "F3", "saba": "F1"}, sys.argv[1])
