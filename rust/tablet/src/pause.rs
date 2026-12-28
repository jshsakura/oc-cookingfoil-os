//! A game that waits: what is played on one half, and on the other what can be done now, to the foot of the page.

use core::ffi::{c_char, CStr};

use crate::c::*;
use crate::frame::{is_tall, page_stage, EDGE, TOP};
use crate::games::{self, cover, Game};
use crate::lv::*;
use crate::set::{Card, GAP};

/// A card that is one key: a picture over or before its words.
fn key(x: i32, y: i32, w: i32, h: i32, icon: Fixed, words: &CStr, is_main: bool, action: Action) {
    let t = theme();
    let (ground, down, ink) = if is_main { (accent(), accent_down(), INK) } else { (t.card, t.line, t.ink) };
    let k = Obj::root().plate(x, y, w, h, ground, CARD);
    k.press(down, action);
    let row = k.row(if is_main { 16 } else { 12 });
    row.icon(icon, ink);
    row.text(words, bold(if is_main { 30 } else { 20 }), ink);
    row.center();
}

/// # Safety
/// `picture` and `colors` are C strings that live while this is drawn, or null where the game has no such thing.
/// A program keeps what it wants as it goes, so there is no sitting to throw away.
#[no_mangle]
unsafe extern "C" fn ui_tab_pause(picture: *const c_char, colors: *const c_char, next_color: i32, is_program: bool) {
    page_stage();
    let Some(g) = games::all().find(Game::was_last) else { return ui_go(S_HOME) };
    let (t, root, page, tall) = (theme(), Obj::root(), stage(), is_tall());
    let (wide, high) = (page.page_w - 2 * EDGE, page.page_h - 2 * TOP);

    // The game.
    let (w, h) = if tall { (wide, high * 2 / 5) } else { ((wide - GAP) / 2, high) };
    let card = root.plate(EDGE, TOP, w, h, t.card, CARD);
    let side = (w - 80).min(h - 132);
    let top = (h - side - 84) / 2;
    cover(card, g.at, (w - side) / 2, top, side, 120).0.unflag(LV_OBJ_FLAG_CLICKABLE);
    let name = card.own_line(g.name(), bold(30), t.ink, 24, top + side + 18, w - 48);
    lv_obj_set_style_text_align(name.0, LV_TEXT_ALIGN_CENTER, 0);
    let what = card.line(ui_system_words(g.at), plain(), t.quiet, 24, top + side + 58, w - 48);
    lv_obj_set_style_text_align(what.0, LV_TEXT_ALIGN_CENTER, 0);

    // What can be done, the rows as tall as there is room for.
    let (x, top) = if tall { (EDGE, TOP + h + GAP) } else { (EDGE + w + GAP, TOP) };
    let room = TOP + high - top - 2 * GAP;
    let rows = 2 + !picture.is_null() as i32 + !colors.is_null() as i32;
    let row = room * 10 / (32 + rows * 10);
    let (first, last) = (room - rows * row - row * 3 / 2, row * 3 / 2);
    key(x, top, w, first, fixed!(foil_icon_play), c"Keep playing", true, go(S_PLAY));

    let mut c = Card::new(Obj::root(), x, top + first + GAP, w, rows, row);
    let by_itself = foil_settings.brightness == 0;
    c.slider(fixed!(foil_icon_sound), c"Sound", foil_settings.volume, false, true);
    c.slider(fixed!(foil_icon_sun), c"Brightness", if by_itself { ui_lit() } else { foil_settings.brightness }, by_itself, false);
    if !picture.is_null() {
        c.value(fixed!(foil_icon_pad), c"Picture", picture, act(A_PAD, 0), false);
    }
    if !colors.is_null() {
        c.value(fixed!(foil_icon_paint), c"Colors", colors, act(A_PALETTE, next_color), false);
    }

    let y = TOP + high - last;
    if is_program {
        return key(x, y, w, last, fixed!(foil_icon_save), c"Save and finish", false, act(A_QUIT, 0));
    }
    let half = (w - GAP) / 2;
    key(x, y, half, last, fixed!(foil_icon_save), c"Save and finish", false, act(A_QUIT, 0));
    key(x + half + GAP, y, half, last, fixed!(foil_icon_stop), c"Finish without saving", false, act(A_QUIT, 1));
}
