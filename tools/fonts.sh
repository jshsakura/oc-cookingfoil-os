#!/usr/bin/env bash
# Rasterises CookingFoil's own typefaces. usage: tools/fonts.sh <cookingfoil-client>/host/fonts <NotoSansKR.ttf>
set -euo pipefail
cd "$(dirname "$0")/.."
F="$1"
NOTO="$2"
conv() { npx --yes lv_font_conv@1.5.3 --bpp 4 --format lvgl --no-compress --lv-include lvgl.h "$@"; }
# KS X 1001 Hangul: every syllable the typeface has.
conv --font "$F/CookingFoilSans-Regular.otf" --size 20 -r 0x20-0x7E -r 0xA0-0x17F -r 0x2010-0x2026 -r 0x3131-0x318E -r 0xAC00-0xD7A3 --lv-fallback foil_more_20 --lv-font-name foil_text_20 -o ui/assets/foil_text_20.c &
conv --font "$F/CookingFoilSans-Bold.otf" --size 25 -r 0x20-0x7E -r 0xA0-0x17F -r 0x2010-0x2026 -r 0x3131-0x318E -r 0xAC00-0xD7A3 --lv-fallback foil_more_25 --lv-font-name foil_bold_25 -o ui/assets/foil_bold_25.c &
conv --font "$F/CookingFoilSans-Bold.otf" --size 46 --symbols "0123456789:%-" --lv-font-name foil_digits_46 -o ui/assets/foil_digits_46.c &
conv --font "$F/Baloo2-ExtraBold.ttf" --size 28 --symbols "cookingfoil." --lv-font-name foil_word_28 -o ui/assets/foil_word_28.c &
conv --font "$F/Baloo2-ExtraBold.ttf" --size 20 --symbols "cookingfoil." --lv-font-name foil_word_20 -o ui/assets/foil_word_20.c &
wait
cp "$F/CookingFoilSans-Bold.otf" ui/assets/foil_bold.otf
cp "$F/OFL.txt" "$F/OFL-Baloo2.txt" ui/assets/
# The terminal: DejaVu Sans Mono (Bitstream Vera licence), ASCII and the box drawing signs.
conv --font /usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf --size 15 -r 0x20-0x7E -r 0x2500-0x257F -r 0x2588 -r 0x2591-0x2593 --lv-font-name foil_mono_15 -o ui/assets/foil_mono_15.c
# The syllables the typeface has no drawing for, needed while a word is being typed.
uv run -q --with fonttools python tools/more_hangul.py "$F/CookingFoilSans-Bold.otf" "$NOTO" ui/assets/foil_more.ttf
