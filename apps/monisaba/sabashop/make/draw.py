#!/usr/bin/env python3
"""Asks the model of this house for every drawing of the snack shop:  draw.py <folder> [name ...]

  uv run --with pillow apps/monisaba/sabashop/make/draw.py ...      then counter.py cuts them out

What is there already stays; about half a minute each. The same words and seeds give the same drawings.
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from PIL import Image

from paint import cats, draw

LIKE_CATS = 'Same drawing style as the two cats in image 1: clean bold even black ink outlines, flat colors with one soft shade tone, simple rounded cute mascot shapes, large head, short body. Do not draw the cats of image 1. '
ONE = 'One single character, full body, standing, front view, centered with margin, on a perfectly flat plain solid {} background without shadow. '
SHOP = "Children's game background, warm cozy animal snack shop interior seen straight from the front, no characters, no animals, no text, no letters. A long light wooden counter runs across the whole width in the lower third, its top surface wide and completely empty. Behind it a wall with wooden shelves full of jars of candy, cookies, cakes and fruit baskets, a round window with sunny sky, pink and cream striped awning at the very top, hanging lamps, garland. The middle of the wall is calmer. "
COUNTER = 'Same shop and same drawing style as image 1, seen from behind the counter by the shopkeeper: {} the whole wide smooth light wooden table top, seen from above at an angle, completely empty, with one clear straight black line where its far edge meets the shop behind. No front panel, nothing on the table. Above the edge: a calm plain cream wall with a big round window with blue sky in the middle, wooden shelves with candy jars, cakes and fruit baskets {}, pink and cream striped awning at the very top. No characters, no text.'
FOODS = 'A neat sheet of six separate items, two rows of three, wide gaps, on a perfectly flat bright blue background: a carrot, a round cookie, a strawberry, a small grilled fish on a stick, a red apple, a pink cupcake.'
FISH = 'Same drawing style as the strawberry and the apple in image 1: thick bold even black ink outline, flat bright colors with one soft shade tone. One single cute chubby whole blue fish seen from the side, light belly, big round eye, small smile, tail fin, on a perfectly flat bright magenta background. Nothing else.'
PROPS = 'A neat sheet of three separate objects in a row with wide gaps on a perfectly flat bright blue background: a very wide shallow oval white serving plate with a pink rim, empty, seen from above at an angle; a golden shop counter bell on a wooden base; a big shiny gold coin with a paw print, seen straight from the front.'
LIKE_FOX = 'Same drawing style as image 1: clean bold even black ink outlines, flat colors with one soft shade tone, simple rounded cute mascot, large head, short body, same body proportions, same size and same position in the picture. '
GUEST = 'One single character, full body, standing, front view, arms at its sides, dot eyes, gentle smile, on a perfectly flat plain solid {} background without shadow. Not a fox. '
GUESTS = {"bear":("bright green","A cute brown bear child wearing a small yellow bow tie."),"penguin":("bright green","A cute round navy blue penguin child with a white belly, yellow beak, wearing a red knitted hat."),
"dino":("bright magenta","A cute light green baby dinosaur child with small orange back spikes and a yellow belly, wearing nothing."),"unicorn":("bright green","A cute white unicorn child with a golden horn and a pink and violet mane, standing on two legs, wearing a small star necklace.")}
POSE = 'Exactly the same character as in image 1, same colors, same outlines, same size and same position in the picture, same plain flat background, full body, front view, always cheerful. Only change: {}'
POSES = {"blink":"both eyes are closed, drawn as two identical arches like the letter n, ^ ^, symmetrical, happy smile",
"open":"a big wide open happy smiling mouth, upper edge flat and lower edge round like the letter D turned down, pink tongue, delighted, same small dot eyes as before, both paws held together in front of the chest",
"chew":"eating happily: both cheeks round and full with pink blush, a small closed smile curved upward, both eyes closed as two identical arches like ^ ^, both paws touching the cheeks",
"joy":"cheering, both arms raised high above the head, big wide open laughing mouth with pink tongue, both eyes closed as two identical arches like ^ ^",
"shy":"one arm raised beside the head waving hello, big friendly open smile, same small dot eyes as before"}
PLACE = 'Same drawing style as image 1: clean even black ink outlines, flat bright colors with one soft shade tone, simple rounded cozy shapes. A new place, not the shop of image 1. No characters, no animals, no text, no letters, no numbers. '
PLACES = {
"yard":"Children's game background: the sunny back garden of the snack shop, straight from the side. Wide flat empty green lawn in the lower third, a low white picket fence, round trees, flower bushes at the far left and right edges, blue sky with two soft clouds. The middle is calm and empty.",
"pond":"Children's game background seen from above at an angle: a big calm light blue pond that fills almost the whole picture, smooth empty water in the middle with a few soft white ripples, grassy green banks with reeds, small flowers and round pebbles only along the outer edges and corners, a few small lily pads near the edges.",
"kitchen":"Children's game background: a big flat round-cornered cream colored baking board filling almost the whole picture, completely empty and smooth, lying on a light wooden kitchen table seen straight from above; along the outer edges only small things: a rolling pin, strawberries, cookie cutters, a whisk, a small bowl of flour, icing bags.",
"front":"Children's game background: the outside front of a cute small snack shop on a sunny street, seen straight from the front: pink and cream striped awning, a big wide empty shop window with wooden shelves without anything on them, a wooden door, flower pots, a cobblestone street empty in the lower quarter, blue sky.",
"party":"Children's game background: a cozy party room seen straight from the front: calm soft lilac wall with colorful bunting and balloons at the top left and top right corners, a round soft pink rug on a wide empty light wooden floor in the lower half, warm light. The middle is calm and empty."}
B = 'A neat sheet of {} separate objects, {}, with wide gaps between them, each in the same drawing style as the strawberry and the apple in image 1: thick bold even black ink outline, flat bright colors with one soft shade tone, on a perfectly flat plain bright {} background. {} No text.'
SHEETS = {"gifts1":(B.format("six","two rows of three","blue","A brown teddy bear with a yellow ribbon; a big pink ribbon bow; a golden crown with red jewels; a red balloon with a string; a white and red toy rocket; a small rainbow with two clouds."),(960,640)),
"gifts2":(B.format("six","two rows of three","green","A sparkling light blue diamond; a white carousel horse on a golden pole; a magic wand with a golden star; a round rainbow lollipop on a stick; a silver disco ball; a pink and violet butterfly."),(960,640)),
"boxes":(B.format("three","in one row","green","A pink present box with a white ribbon bow; a sky blue present box with a yellow ribbon bow; a violet present box with a light yellow ribbon bow. All of the same size, closed, seen from the front."),(1216,512)),
"tools":(B.format("four","in one row","magenta","A sturdy wooden Y shaped slingshot without rubber band, standing upright; a wooden crate box; a round flat grey stepping stone seen from above at an angle; a round green lily pad seen from above at an angle."),(1280,448))}
LYING, STANDING, FIGURE = (1024, 608), (608, 1024), (640, 768)

# name: (words, size, seed, what it is to look like, how large that one is seen)
WORK = {"bg1": (LIKE_CATS + SHOP, LYING, 1, None, .25), "food1": (LIKE_CATS + FOODS, (960, 640), 1, None, .25),
        "fox1": (LIKE_CATS + ONE.format("bright green") + "A cute orange fox child wearing a small blue scarf, arms at its sides, happy hungry smile, dot eyes.", FIGURE, 1, None, .25),
        "bunny1": (LIKE_CATS + ONE.format("bright green") + "A cute white rabbit child wearing a pink dress, arms at its sides, gentle smile, dot eyes.", FIGURE, 1, None, .25),
        "props": (LIKE_CATS + PROPS, (1280, 448), 1, None, .5), "fish": (FISH, (640, 512), 3, "food1", .5),
        "ly3": (COUNTER.format("the bottom two fifths of the picture is", "at the left and the right"), LYING, 3, "bg1", .5)}
WORK |= {f"{g}1": (LIKE_FOX + GUEST.format(ground) + words, FIGURE, 1, "fox1", .5) for g, (ground, words) in GUESTS.items()}
WORK |= {f"{g}-{p}": (POSE.format(words), FIGURE, 5, f"{g}1", .5) for g in ("fox", "bunny", *GUESTS) for p, words in POSES.items()}
WORK |= {f"{n}-{way}": (PLACE + picture + words, size, 2, "ly3", .5) for n, words in PLACES.items() for way, picture, size in (("wide", "Wide picture. ", LYING), ("tall", "Tall picture. ", STANDING))}
WORK |= {n: (words, size, 2, "food1", .5) for n, (words, size) in SHEETS.items()}

out = Path(sys.argv[1])
for name, (words, size, seed, like, area) in WORK.items():
    if name in sys.argv[2:] or not (sys.argv[2:] or (out / f"{name}.png").exists()):
        draw(words, size, seed, [Image.open(out / f"{like}.png") if like else cats()], area=area).save(out / f"{name}.png")
        print(name, flush=True)
