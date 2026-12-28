//! The page of a song in the store. It is laid out as the player is: all there are on the one card, and the one
//! that was picked on the other, with the key that gets it.

use core::ffi::{c_char, CStr};

use crate::c::*;
use crate::frame::{is_tall, page_stage, EDGE, HEAD, TOP};
use crate::lv::*;
use crate::music::{shelf_at, DECK_H, SHELF};
use crate::parts;
use crate::text::Text;

const PER_PAGE: i32 = 6;
const THUMB: i32 = 58;
const KEY: i32 = 48;

/// A song's cover, or a note where it has none. False while there is no picture of it.
pub fn sleeve(on: Obj, it: &foil_store_item_t, x: i32, y: i32, side: i32) -> (Obj, bool) {
    let tile = on.plate(x, y, side, side, unsafe { ui_tile_color(it.name.as_ptr()) }, side / 7);
    let note = tile.icon(fixed!(foil_icon_music), INK).center();
    if side < 100 {
        note.scale(SCALE_ONE * 3 / 4);
    } else if side > 200 {
        note.scale(SCALE_ONE * 2);
    }
    let has = unsafe { ui_tile_art(tile.0, it.file.as_ptr()) };
    if !has {
        unsafe { foil_art_want(it.file.as_ptr(), it.id.as_ptr()) };
    }
    (tile, has)
}

/// What moves while one is fetched.
pub struct Moving {
    pub bar: Obj,
    pub percent: Obj,
    pub room: i32,
}

pub fn draw(item: i32, it: &foil_store_item_t, maker: *const c_char, is_armed: bool) -> Option<Moving> {
    page_stage();
    draw_list(item);
    // foil_store_item() has one place for its answer, so the list comes first and `it` is the caller's own.
    draw_picked(item, it, maker, is_armed)
}

fn draw_list(item: i32) {
    let (root, t) = (Obj::root(), theme());
    let (x, y, wide, _) = shelf_at();
    root.plate(x, y, wide, stage().page_h - y - TOP, t.card, CARD);
    let (count, getting) = unsafe { (foil_store_count(), foil_store_getting()) };
    parts::title(c"Songs to get", Some(count), x, y);
    let (page, pages) = (item / PER_PAGE, (count + PER_PAGE - 1) / PER_PAGE);
    parts::on_card(|| {
        let keys = root.row(8);
        parts::turner(keys, page, pages, |to| act(A_ITEM, to * PER_PAGE));
        parts::corner(keys, x + wide, y);
        let step = (stage().page_h - y - TOP - HEAD - 6) / PER_PAGE;
        for slot in 0..PER_PAGE {
            let at = page * PER_PAGE + slot;
            let Some(it) = (unsafe { foil_store_item(at).as_ref() }) else { break };
            draw_row(root, at, it, (x + 10, y + HEAD + slot * step, wide - 20, step - 6), at == item, getting);
        }
    });
}

fn draw_row(root: Obj, at: i32, it: &foil_store_item_t, (x, y, w, h): (i32, i32, i32, i32), is_picked: bool, getting: i32) {
    let t = theme();
    let row = root.plate(x, y, w, h, t.card, 18).press(t.line, act(A_ITEM, at));
    row.opacity(if is_picked { 255 } else { 0 });
    let side = THUMB.min(h - 8);
    sleeve(row, it, (h - side) / 2, (h - side) / 2, side).0.unflag(LV_OBJ_FLAG_CLICKABLE);
    let (left, room) = (h + 8, w - h - 8 - KEY - 24);
    row.own_line(it.name.as_ptr(), bold(20), t.ink, left, h / 2 - 27, room);
    let mut size = [0 as c_char; 24];
    unsafe { ui_size_words(it.size as u64, size.as_mut_ptr(), size.len() as i32) };
    let (note, ink) = if at == getting {
        (word(c"Downloading").as_ptr(), accent())
    } else if it.have {
        (word(c"On device").as_ptr(), t.good)
    } else {
        (size.as_ptr(), t.quiet)
    };
    row.line(note, plain(), ink, left, h / 2 + 2, room);
    if it.have || getting >= 0 {
        return;
    }
    let ground = if is_picked { t.paper } else { t.line };
    let get = row.plate(w - KEY - 12, (h - KEY) / 2, KEY, KEY, ground, PILL).press(t.quiet, act(A_GET, at));
    get.icon_small(fixed!(foil_icon_down), t.ink, KEY / 2, 0);
}

fn draw_picked(item: i32, it: &foil_store_item_t, maker: *const c_char, is_armed: bool) -> Option<Moving> {
    let (t, page, over) = (theme(), stage(), is_tall());
    let left = if over { EDGE } else { EDGE + SHELF + 12 };
    let wide = page.page_w - EDGE - left;
    let tall = if over { DECK_H } else { page.page_h - 2 * TOP };
    let panel = Obj::root().plate(left, TOP, wide, tall, t.card, CARD);
    let side = if over { DECK_H - 40 } else { 300 };
    sleeve(panel, it, if over { 20 } else { (wide - side) / 2 }, 20, side).0.unflag(LV_OBJ_FLAG_CLICKABLE);
    let (x, mut y, room) = if over { (side + 44, 30, wide - side - 68) } else { (28, side + 42, wide - 56) };
    panel.own_line(it.name.as_ptr(), bold(26), t.ink, x, y, room);
    y += 38;
    let mut size = [0 as c_char; 24];
    unsafe { ui_size_words(it.size as u64, size.as_mut_ptr(), size.len() as i32) };
    let sized = unsafe { CStr::from_ptr(size.as_ptr()) };
    let made = unsafe { CStr::from_ptr(maker) };
    let under = if made.is_empty() { Text::<120>::new() } else { Text::<120>::new().add(made.to_bytes()).add(b"  /  ") };
    panel.own_line(under.add(sized.to_bytes()).as_ptr(), plain(), t.quiet, x, y, room);
    let y = if over { DECK_H - 20 - 56 } else { tall - 28 - 56 };
    let key = |x: i32, w: i32, icon: Option<Fixed>, words: &CStr, is_main: bool, ink: u32, action: Action| {
        let (ground, down) = if is_main { (accent(), accent_down()) } else { (t.line, t.quiet) };
        let k = panel.plate(x, y, w, 56, ground, 18).press(down, action);
        let row = k.row(10).unflag(LV_OBJ_FLAG_CLICKABLE);
        if let Some(icon) = icon {
            row.icon(icon, ink);
        }
        row.text(words, bold(20), ink);
        row.center();
    };
    if unsafe { foil_store_getting() } == item {
        let track = panel.plate(x, y - 32, room - 64, 10, t.line, PILL);
        let bar = track.plate(0, 0, 10, 10, accent(), PILL);
        let percent = panel.text(c"", bold(20), t.ink).pos(x + room - 52, y - 41);
        key(x, room, Some(fixed!(foil_icon_stop)), c"Cancel", false, t.ink, act(A_CANCEL, 0));
        return Some(Moving { bar, percent, room: room - 64 });
    }
    if !it.have {
        key(x, room, Some(fixed!(foil_icon_down)), c"Get", true, INK, act(A_GET, item));
    } else if is_armed {
        panel.line(c"This deletes the song from the device".as_ptr(), plain(), ALERT, x, y - 38, room);
        let half = (room - 12) / 2;
        key(x, half, None, c"Delete", false, ALERT, act(A_SONG, 0));
        key(x + half + 12, half, None, c"Cancel", false, t.ink, act(A_DELETE, item));
    } else {
        key(x, room - 68, Some(fixed!(foil_icon_play)), c"Listen", true, INK, act(A_SONG, 1));
        let k = panel.plate(x + room - 56, y, 56, 56, t.line, 18).press(t.quiet, act(A_DELETE, item));
        k.icon_small(fixed!(foil_icon_trash), t.ink, 28, 0);
    }
    None
}
