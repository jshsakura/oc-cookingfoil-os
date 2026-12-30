#!/usr/bin/env python3
"""Asks the model of this house for the words and the places of the letter road and the letter lab:  draw.py <folder> [name ...]

  uv run --with pillow apps/monisaba/monimix/make/draw.py ...      then the counter.py of both apps cut them out

It goes by drawings of the snack shop (food1, ly3), so apps/monisaba/sabashop/make/draw.py comes first. What is there stays.
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from PIL import Image

from paint import draw

SHEET = "A neat sheet of {} with wide gaps between them, each in the same drawing style as the strawberry and the apple in image 1: thick bold even black ink outline, flat bright colors with one soft shade tone, cute, on a perfectly flat plain bright {} background. {} No text, no letters."
# name: (ground, what is on it), six of them each
WORDS = {
    'wa': ('magenta', 'A red school backpack; a blue butterfly; a brown squirrel holding an acorn; an old wooden radio; a yellow baseball cap; a peeled banana.'),
    'wb': ('magenta', 'A sitting friendly lion; a glass of milk; a small red car; a wedge of yellow cheese; a cute grey elephant; a white rabbit.'),
    'wc': ('magenta', 'A bunch of purple grapes; a cute grey blue hippo; a strawberry ice cream cone; a white baseball with red seams; a green turtle; an orange fox.'),
    'wd': ('magenta', 'A yellow duck; a red yo-yo with its string; a blue open umbrella; a white unicorn head with a pink mane; one big black music note; a clean white tooth.'),
    'we': ('blue', 'A green steam train engine; a round green tree; a slice of pizza; a yellow bus; a brown spider with eight legs, cute; a pair of black dress shoes.'),
    'wf': ('magenta', 'A spiral seashell; a green cucumber; a big blue ocean wave; a cup of coffee with steam; a ripe red tomato; a purple eggplant.'),
    'wg': ('green', 'A black grand piano; a wooden skewer with three Korean fish cakes; a goldfish; a golden star; a pair of blue sneakers; a red mailbox.'),
}
PLACE = 'Same drawing style as image 1: clean even black ink outlines, flat bright colors with one soft shade tone, simple rounded cozy shapes. A new place, not the shop of image 1. No characters, no animals, no text, no letters, no numbers. '
PLACES = {
    'meadow': "Children's game background seen from above at an angle: a big smooth empty pale sandy clearing with rounded edges fills almost the whole picture, around it only along the outer edges green grass, round bushes, flowers, small mushrooms and pebbles.",
    'river': "Children's game background seen from the side: a calm clear blue river fills the lower two thirds, the middle empty, green banks and reeds at the far left and right edges, soft hills and blue sky with clouds above.",
    'road': "Children's game background seen straight from the front: a sunny green hill meadow with a winding sandy path, a wooden sign without writing, trees and flowers at the far left and right edges, blue sky with clouds; the middle is calm and empty.",
    'lab': "Children's game background seen straight from the front: a cute colorful science laboratory, lilac wall, shelves with glass flasks with bright liquids and small machines only at the far left and right edges, a wide empty light table top fills the lower half, the middle of the wall is calm and empty.",
    'station': "Children's game background seen straight from the side: a sunny little train station platform, railway tracks run straight across the whole width in the lower third, a small station house at the far left edge, trees at the far right edge, blue sky, the middle is empty.",
    'stage': "Children's game background seen straight from the front: a cheerful small theater stage with red curtains at the left and right edges, a wide empty wooden floor in the lower half, soft violet wall with golden stars and round lights, the middle is empty.",
}
SIX = "six separate objects, two rows of three,"
# name: (words, size, seed, what it is to look like)
WORK = {n: (SHEET.format(SIX, *v), (960, 640), 2, "food1") for n, v in WORDS.items()}
WORK |= {f"{n}-{way}": (PLACE + picture + words, size, 2, "ly3") for n, words in PLACES.items() for way, picture, size in (("wide", "Wide picture. ", (1024, 608)), ("tall", "Tall picture. ", (608, 1024)))}
WORK |= {
    "wh": (SHEET.format("two separate objects, in one row,", "green", "An ice cream cone with two smooth round scoops, one pink and one white, on a brown waffle cone; a hot Korean fish cake snack: one long flat light brown wavy folded fish cake strip threaded on a long wooden skewer."), (960, 512), 4, "food1"),
    "station-tall": (PLACE + "Tall picture. Exactly the same place as image 1 made into a tall picture: much more blue sky with clouds above, the small station house at the left edge, a tree at the right edge, the railway tracks run perfectly straight and horizontal from the left edge to the right edge, seen from the side, below them a wide empty flat light sandy ground fills the lower third.", (608, 1024), 3, "station-wide"),
    "pot": (SHEET.format("one single object in the middle", "green", "A big round shiny red cooking pot without a lid, seen exactly straight from above as a perfect circle, with two short rounded handles at the left and right, filled to the brim with smooth plain violet soup."), (768, 640), 3, "food1"),
    "train": (SHEET.format("three separate objects in one row", "magenta", "A cute green toy steam locomotive seen exactly from the side, facing left, with a red chimney and yellow wheels; an empty open yellow toy freight wagon seen exactly from the side with two red wheels, flat open top; a big wooden cooking spoon."), (1280, 512), 5, "food1"),
}

out = Path(sys.argv[1])
for name, (words, size, seed, like) in WORK.items():
    if name in sys.argv[2:] or not (sys.argv[2:] or (out / f"{name}.png").exists()):
        draw(words, size, seed, [Image.open(out / f"{like}.png")]).save(out / f"{name}.png")
        print(name, flush=True)
