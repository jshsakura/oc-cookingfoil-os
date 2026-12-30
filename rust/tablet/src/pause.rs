//! A game that waits: the picture it stopped at, and beside it what can be set and the ways on and out.

use core::ffi::{c_char, CStr};

use paint::paper::Paper;
use paint::scene;

use crate::c::*;
use crate::frame::{is_tall, page_stage, EDGE, TOP};
use crate::games::{self, cover, Game};
use crate::lv::*;
use crate::set::{Card, GAP};

/// The column beside the picture; how tall the name over it is, the key that goes on, and those that leave.
const SIDE: i32 = 392;
const NAMED: i32 = 84;
const MAIN: i32 = 76;
const LEAVE: i32 = 64;

fn key((x, y, w, h): (i32, i32, i32, i32), icon: Fixed, words: &CStr, is_main: bool, action: Action) {
    let t = theme();
    let (ground, down, ink) = if is_main { (accent(), accent_down(), INK) } else { (t.card, t.line, t.ink) };
    let k = Obj::root().plate(x, y, w, h, ground, CARD);
    k.press(down, action);
    let row = k.row(10);
    row.icon(icon, ink);
    row.text(words, bold(if is_main { 24 } else { 20 }), ink);
    row.center();
}

/// # Safety
/// `picture` and `colors` are C strings that live while this is drawn, or null where the game has no such thing.
/// A program keeps what it wants as it goes, so there is no sitting to throw away.
#[no_mangle]
unsafe extern "C" fn ui_tab_pause(picture: *const c_char, colors: *const c_char, next_color: i32, is_program: bool) {
    page_stage();
    let Some(g) = games::every().find(Game::was_last) else { return ui_go(S_HOME) };
    let (t, root, page, tall) = (theme(), Obj::root(), stage(), is_tall());
    let (wide, high) = (page.page_w - 2 * EDGE, page.page_h - 2 * TOP);

    // Where it stopped. A tap anywhere on it goes on.
    let (w, h) = if tall { (wide, high * 46 / 100) } else { (wide - GAP - SIDE, high) };
    let card = root.plate(EDGE, TOP, w, h, 0x0b0b0e, CARD).press(0x0b0b0e, go(S_PLAY));
    let (mut pw, mut ph) = (0, 0);
    let seen = foil_play_picture(&mut pw, &mut ph);
    if let (false, Some((_, px))) = (seen.is_null(), sheet(card, w, h)) {
        let mut p = Paper { px, w: w as usize, h: h as usize };
        let from = core::slice::from_raw_parts(seen, (pw * ph) as usize);
        scene::scene(&mut p, from, pw as usize, ph as usize, (0, 0, w, h), true, 1.0);
        p.round(CARD as f32, t.paper);
    } else {
        let side = (w.min(h) * 6 / 10).min(300);
        cover(card, g.at, (w - side) / 2, (h - side) / 2, side, 120).0.unflag(LV_OBJ_FLAG_CLICKABLE);
    }

    // What it is called, what can be set, and the ways on and out.
    let (x, top, w) = if tall { (EDGE, TOP + h + GAP, wide) } else { (EDGE + w + GAP, TOP, SIDE) };
    let foot = TOP + high;
    root.own_line(g.name(), bold(26), t.ink, x + 8, top + 8, w - 16);
    root.line(ui_system_words(g.at), plain(), t.quiet, x + 8, top + 44, w - 16);

    let rows = 2 + !picture.is_null() as i32 + !colors.is_null() as i32;
    let keys = MAIN + GAP + LEAVE;
    let row = ((foot - top - NAMED - keys - 2 * GAP) / rows).min(96);
    let mut c = Card::new(root, x, top + NAMED, w, rows, row);
    let by_itself = foil_settings.brightness == 0;
    c.slider(fixed!(foil_icon_sound), c"Sound", foil_settings.volume, false, true);
    c.slider(fixed!(foil_icon_sun), c"Brightness", if by_itself { ui_lit() } else { foil_settings.brightness }, by_itself, false);
    if !picture.is_null() {
        c.value(fixed!(foil_icon_pad), c"Picture", picture, act(A_PAD, 0), false);
    }
    if !colors.is_null() {
        c.value(fixed!(foil_icon_paint), c"Colors", colors, act(A_PALETTE, next_color), false);
    }

    key((x, foot - keys, w, MAIN), fixed!(foil_icon_play), c"Keep playing", true, go(S_PLAY));
    let y = foot - LEAVE;
    if is_program {
        return key((x, y, w, LEAVE), fixed!(foil_icon_leave), c"Save and finish", false, act(A_QUIT, 0));
    }
    let half = (w - GAP) / 2;
    key((x, y, half, LEAVE), fixed!(foil_icon_leave), c"Save and quit", false, act(A_QUIT, 0));
    key((x + half + GAP, y, half, LEAVE), fixed!(foil_icon_stop), c"Quit unsaved", false, act(A_QUIT, 1));
}
