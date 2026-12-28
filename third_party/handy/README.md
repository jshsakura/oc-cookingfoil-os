# Handy

Atari Lynx core, glued in by `core/engines/engine_lynx.c`. From https://github.com/ducalex/retro-go
`retro-core/components/handy`, commit 4ced120669750ca7228fd0414211430c1d923166. Handy is by K. Wilkins;
the encrypted loader is read by `lynxdec.cpp`.

Handy's own licence, a zlib-style one (license.txt).

Changed here: the state goes to memory as one piece, memory and files are the player's, sound comes out at
the player's rate, addresses of sprites wrap at 64 KB, and the start without a boot ROM leaves the machine
as the real one does (picture at 2000, its two timers running, sprites on, a palette), which small programs
count on. `foil_lynx.h` and `foil_lynx.cpp` are ours.
Not supported: the link cable, and games made to be held upright, which are shown lying on their side. No
boot ROM is needed and none is here.
`foil_names.h` is made by `tools/core_names.py`.
