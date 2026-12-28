# PCE-GO

PC Engine core, glued in by `core/engines/engine_pce.c`. From https://github.com/ducalex/retro-go
`retro-core/components/pce-go`, commit 4ced120669750ca7228fd0414211430c1d923166 (the copy in
https://github.com/jshsakura/oc-esp32-p4-wifi-gba is the same). It descends from HuExpress and Hu-Go!.

GPL-2.0 (COPYING, CREDITS).

Changed here: the state goes to memory as one piece, memory and files are the player's, a line may be
512 dots wide, two bytes that lie on two banks are read from both, cards are made up to a power of two so
that no bank lies outside them, and directly written sound is spread over the time it was written in.
Left out: the disassembler. CD games, the SuperGrafx and the memory card of the CD unit are not supported
by the core.
`foil_names.h` is made by `tools/core_names.py`.
