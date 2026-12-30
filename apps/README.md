# Small apps for a round glass, and for one with corners

Each folder is a `.foil` app: `foil.json`, `main.c` and its cover. `kit.h` holds what they share (the finger, the clock, arcs, speech).

Each draws on a stage of 466 by 466. On the tablet the stage is as large as the short side of the glass, and two cards
beside it (or under it, when the tablet stands) show more of the same app: `card()` and `look()` in each `main.c`.
Build and look at all three: 466x466, 1024x600 and 600x1024.

    uv run --with pillow tools/foil/build.py apps/orbs orbs.foil

| To look at and play with | To learn with |
|---|---|
| `orbs` `sonar` `wasteland` `scope` radars and a sight | `clockplay` reading a clock |
| `reactor` `limit` a clock of light, a countdown | `count` how many are there |
| `tablet` `minimap` `cockpit` a stone map, a courier's map, a plane | `letters` hearing and finding a Korean syllable |
| `mood` how the day felt, tapped into a cup and kept on a calendar | |
| `capsule` `pixelpal` creatures to collect and to raise | `paints` `chimes` mixing colours, bells |
| `reels` a cassette and a record | `planets` the sun and its eight |
| | `monipath` `sabashop` `monimix` Moni and Saba: writing letters, numbers at a snack shop, joining syllables. For the tablet only |

All drawings are shapes from the code, except in the three games of Moni and Saba. Those share `monisaba.h`; their pictures
were painted by FLUX.2 klein (`paint.py`) and cut out by `cut.py`, and `make/play_test.py` in each plays the whole game on a computer.
`monipath` carries Pretendard under the SIL Open Font License (`monipath/art/Pretendard-LICENSE.txt`). `mood` is the phone app jshsakura/mood-clicker laid out for a round glass; its faces, phrases and sounds are from there.
The Korean voices were made with Supertonic 3 (Supertone).
