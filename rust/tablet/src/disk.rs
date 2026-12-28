//! The pages about the device itself: what fills it and how to make room, and the version that runs.

use core::ffi::{c_char, c_void, CStr};

use crate::c::*;
use crate::frame::{is_tall, page_stage, EDGE, HEAD, TOP};
use crate::lv::*;
use crate::parts::{self, Look};
use crate::text::Text;

const GAP: i32 = 12;
const RING: i32 = 220;
const THICK: i32 = 30;
const LEFT_W: i32 = 372;
/// How high the card with the ring is when it lies over the others.
const TALL_H: i32 = 290;

fn size(bytes: u64) -> Text<24> {
    let mut words = [0 as c_char; 24];
    unsafe {
        ui_size_words(bytes, words.as_mut_ptr(), words.len() as i32);
        Text::new().add(CStr::from_ptr(words.as_ptr()).to_bytes())
    }
}
fn room(bytes: u64) -> Text<48> {
    Text::new().form(word(c"%s free"), size(bytes).bytes())
}
fn percent(part: u64, all: u64) -> i32 {
    (part * 100).checked_div(all).unwrap_or(0) as i32
}

fn piece(on: Obj, from: i32, to: i32, color: u32) {
    unsafe { ui_tab_piece(on.0, RING, THICK, from, to, color) }
}

/// # Safety
/// `disk` is filled by core/ui_storage.c and is only read here.
#[no_mangle]
unsafe extern "C" fn ui_tab_disk(disk: *const ui_disk_t) {
    let d = &*disk;
    page_stage();
    draw_filled(d);
    let (x, y) = if is_tall() { (EDGE, TOP + TALL_H + GAP) } else { (EDGE + LEFT_W + GAP, TOP) };
    let wide = stage().page_w - EDGE - x;
    let y = draw_places(d, x, y, wide);
    draw_clean(d, x, y, wide);
}

/// The ring, and under it what each colour is.
fn draw_filled(d: &ui_disk_t) {
    const ROW: i32 = 36;
    let t = theme();
    let tall = is_tall();
    let (wide, high) = if tall { (stage().page_w - 2 * EDGE, TALL_H) } else { (LEFT_W, stage().page_h - 2 * TOP) };
    let b = Obj::root().plate(EDGE, TOP, wide, high, t.card, CARD);
    parts::title(c"Storage", None, if tall { EDGE + RING + 26 } else { EDGE }, TOP);
    let ring = b.plate(if tall { 22 } else { (LEFT_W - RING) / 2 }, if tall { (TALL_H - RING) / 2 } else { HEAD }, RING, RING, t.card, 0).opacity(0);
    piece(ring, 0, 360, t.line);
    let mut from = 0;
    for k in d.kind.iter().filter(|k| k.size > 0 && d.all > 0) {
        // Something small still has to be seen, and a hair of the ring stays between two.
        let wide = ((k.size * 360 / d.all) as i32).max(4).min(358 - from);
        if wide < 2 {
            break;
        }
        piece(ring, from, from + wide - 1, k.color);
        from += wide;
    }
    let used = Text::<8>::new().num(percent(d.all - d.left, d.all), 1).add(b"%");
    ring.text_at(used.as_ptr(), bold(50), if d.left < 1 << 20 { ALERT } else { t.ink }).align(LV_ALIGN_CENTER, 0, -12);
    ring.text_at(room(d.left).as_ptr(), plain(), t.quiet).align(LV_ALIGN_CENTER, 0, 30);
    for (i, k) in (0..).zip(&d.kind) {
        let (x, y) = if tall { (RING + 48, HEAD + 6) } else { (24, HEAD + RING + 22) };
        let y = y + i * ROW;
        b.plate(x, y + 6, 14, 14, k.color, PILL);
        b.text(unsafe { CStr::from_ptr(k.name) }, plain(), t.ink).pos(x + 26, y);
        b.text_at(size(k.size).as_ptr(), bold(18), t.quiet).align(LV_ALIGN_TOP_RIGHT, -24, y);
    }
}

/// What a card holds, over the tiles in it, and how far down they begin.
const CAPTION: i32 = 52;
const PAD: i32 = 14;
fn captioned(words: &CStr, x: i32, y: i32, wide: i32, high: i32) -> Obj {
    let b = Obj::root().plate(x, y, wide, high, theme().card, CARD);
    b.text(words, bold(20), theme().ink).pos(20, 14);
    b
}

/// Where games go: inside or on the card. The one that is on has the butter mark.
fn draw_places(d: &ui_disk_t, x: i32, top: i32, wide: i32) -> i32 {
    const TALL: i32 = 112;
    let t = theme();
    // Where the whole of it goes with the card, there is nothing to choose: the card is told of instead.
    let has_home = d.home != PORT_CARD_NO_SLOT;
    let on = captioned(if has_home { c"Kept on" } else { c"Games go to" }, x, top, wide, CAPTION + TALL + PAD);
    let wide = wide - 2 * PAD;
    let w = if !has_home && d.card == PORT_CARD_NO_SLOT { wide } else { (wide - GAP) / 2 };
    let place = |i: i32, name: &CStr, words: *const c_char, full: Option<i32>, is_on: bool, action: Option<Action>| {
        let b = on.plate(PAD + i * (w + GAP), CAPTION, w, TALL, t.line, CARD);
        if let Some(a) = action {
            b.press(t.paper, a);
        }
        b.text(name, bold(20), t.ink).pos(20, 16);
        if is_on {
            let mark = b.plate(w - 48, 14, 30, 30, accent(), PILL);
            mark.icon_small(fixed!(foil_icon_check), INK, 15, 0);
        }
        b.line(words, plain(), t.quiet, 20, 46, w - 40);
        if let Some(full) = full {
            let bar = b.plate(20, 84, w - 40, 10, t.paper, PILL);
            bar.plate(0, 0, ((w - 40) * full / 100).max(10), 10, if full > 95 { ALERT } else { accent() }, PILL);
        }
    };
    if has_home {
        let is_in = d.home == PORT_CARD_IN;
        place(0, if is_in { c"SD card" } else { c"Built-in" }, room(d.left).as_ptr(), Some(percent(d.all - d.left, d.all)), true, None);
        match d.home {
            PORT_CARD_IN if d.cores > 0 => {
                let many = Text::<48>::new().form(word(c"%d new · tap to add"), Text::<8>::new().num(d.cores, 1).bytes());
                place(1, c"Consoles on the card", many.as_ptr(), None, false, Some(act(A_CORES, 0)))
            }
            PORT_CARD_IN => place(1, c"Format SD card", c"Erases all of it".as_ptr(), None, false, Some(act(A_CLEAN, UI_DISK_WHATS as i32))),
            PORT_CARD_UNREADABLE => place(1, c"Format SD card", c"This card cannot be read".as_ptr(), None, false, Some(act(A_CLEAN, UI_DISK_WHATS as i32))),
            _ => place(1, c"SD card", c"None · tap to look".as_ptr(), None, false, Some(act(A_CARD, 0))),
        }
        return top + CAPTION + TALL + PAD + GAP;
    }
    let is_in = d.card == PORT_CARD_IN;
    let on_card = d.on_card && is_in;
    place(0, c"Built-in", room(d.left).as_ptr(), Some(percent(d.all - d.left, d.all)), !on_card, is_in.then(|| act(A_PLACE, 1)));
    match d.card {
        PORT_CARD_IN => place(1, c"SD card", room(d.card_left).as_ptr(), Some(percent(d.card_all - d.card_left, d.card_all)), on_card, Some(act(A_PLACE, 2))),
        PORT_CARD_NO_SLOT => {}
        PORT_CARD_LOOKING => place(1, c"SD card", c"Looking".as_ptr(), None, false, None),
        PORT_CARD_UNREADABLE => place(1, c"SD card", c"Only exFAT and FAT32".as_ptr(), None, false, Some(act(A_CARD, 0))),
        _ => place(1, c"SD card", c"None · tap to look".as_ptr(), None, false, Some(act(A_CARD, 0))),
    }
    top + CAPTION + TALL + PAD + GAP
}

/// Every way to make room that would make some.
fn draw_clean(d: &ui_disk_t, x: i32, y: i32, wide: i32) {
    let t = theme();
    let on = captioned(c"Make room", x, y, wide, stage().page_h - TOP - y);
    if d.freed > 0 {
        let words = Text::<64>::new().form(word(c"%s freed"), size(d.freed).bytes());
        on.text_at(words.as_ptr(), bold(18), t.good).align(LV_ALIGN_TOP_RIGHT, -20, 16);
    }
    // They share the room that is left, however many there are.
    let count = (d.games > 0) as i32 + d.clean.iter().filter(|k| k.size > 0).count() as i32;
    let rows = (count + 1) / 2;
    if rows == 0 {
        on.text(c"Nothing to clean up", plain(), t.quiet).center();
        return;
    }
    let wide = wide - 2 * PAD;
    let tall = (stage().page_h - TOP - y - CAPTION - PAD - (rows - 1) * GAP) / rows;
    let mut n = 0;
    let mut tile = |icon: Fixed, name: &CStr, words: *const c_char, action: Action| {
        let w = if n == count - 1 && n % 2 == 0 { wide } else { (wide - GAP) / 2 };
        let b = on.plate(PAD + n % 2 * ((wide - GAP) / 2 + GAP), CAPTION + n / 2 * (tall + GAP), w, tall, t.line, CARD).press(t.paper, action);
        b.icon_small(icon, t.quiet, 32, 0);
        b.line(name.as_ptr(), bold(18), t.ink, 58, tall / 2 - 24, w - 70);
        b.line(words, plain(), t.quiet, 58, tall / 2, w - 70);
        n += 1;
    };
    if d.games > 0 {
        let many = Text::<32>::new().form(word(c"%d"), Text::<8>::new().num(d.games, 1).bytes());
        tile(fixed!(foil_icon_check), c"Pick games", many.as_ptr(), go(S_PICKS));
    }
    for (i, k) in (0..).zip(&d.clean).filter(|(_, k)| k.size > 0) {
        tile(fixed!(foil_icon_trash), unsafe { CStr::from_ptr(k.name) }, size(k.size).as_ptr(), act(A_CLEAN, i));
    }
}

/// # Safety
/// All words are C strings that live while this is drawn; `key` may be null.
#[no_mangle]
unsafe extern "C" fn ui_tab_version(version: *const c_char, newer: *const c_char, about: *const c_char, key: *const c_char, action: *mut c_void, progress: i32) {
    page_stage();
    parts::page(c"Version", None);
    let (t, b) = (theme(), parts::body());
    let mark = b.plate(0, 0, 96, 96, accent(), 28).align(LV_ALIGN_TOP_MID, 0, 56);
    mark.icon(if progress >= 0 { fixed!(foil_icon_down) } else { fixed!(foil_icon_box) }, INK).center();
    b.text(c"CookingFoil OS", bold(30), t.ink).align(LV_ALIGN_TOP_MID, 0, 172);
    let line = b.row(10);
    line.text_at(version, plain(), t.quiet);
    if *newer != 0 {
        line.icon(fixed!(foil_icon_next), t.quiet);
        line.text_at(Text::<40>::new().add(b"v").add(CStr::from_ptr(newer).to_bytes()).as_ptr(), bold(20), t.ink);
    }
    line.align(LV_ALIGN_TOP_MID, 0, 214);
    let words = b.text_at(about, plain(), t.ink);
    lv_obj_set_style_text_align(words.0, LV_TEXT_ALIGN_CENTER, 0);
    words.align(LV_ALIGN_TOP_MID, 0, 276);
    if progress >= 0 {
        const BAR: i32 = 420;
        let bar = b.plate(0, 0, BAR, 14, t.line, PILL).align(LV_ALIGN_TOP_MID, 0, 340);
        bar.plate(0, 0, (BAR * progress / 100).max(14), 14, accent(), PILL);
        b.text_at(Text::<8>::new().num(progress, 1).add(b"%").as_ptr(), bold(20), t.quiet).align(LV_ALIGN_TOP_MID, 0, 366);
    } else {
        let row = b.row(0);
        if key.is_null() {
            parts::busy_pill(row, c"Checking");
        } else {
            parts::pill(row, Some(if *newer != 0 { fixed!(foil_icon_down) } else { fixed!(foil_icon_again) }), CStr::from_ptr(key), Look::Main, Action(action));
        }
        row.align(LV_ALIGN_TOP_MID, 0, 344);
    }
}

/// # Safety
/// All words are C strings that live while this is drawn; `count` and `key` may be null.
#[no_mangle]
unsafe extern "C" fn ui_tab_server(address: *const c_char, head: *const c_char, words: *const c_char, count: *const c_char, key: *const c_char, action: *mut c_void, on: bool) {
    page_stage();
    parts::page(c"File server", None);
    let (t, b) = (theme(), parts::body());
    let mark = b.plate(0, 0, 96, 96, if on { accent() } else { t.card }, PILL).align(LV_ALIGN_TOP_MID, 0, 60);
    mark.icon(fixed!(foil_icon_link), if on { INK } else { t.quiet }).center();
    b.text_at(if on { address } else { head }, bold(30), t.ink).align(LV_ALIGN_TOP_MID, 0, 184);
    let words = b.text_at(words, plain(), t.quiet);
    lv_obj_set_width(words.0, stage().page_w - 2 * EDGE - 60);
    lv_obj_set_style_text_align(words.0, LV_TEXT_ALIGN_CENTER, 0);
    words.align(LV_ALIGN_TOP_MID, 0, 232);
    // Where that takes two lines the rest makes way.
    let down = if is_tall() { 34 } else { 0 };
    if !count.is_null() {
        let row = b.row(8);
        row.text(c"Transfers", plain(), t.quiet);
        row.text_at(count, bold(20), t.ink);
        row.align(LV_ALIGN_TOP_MID, 0, 272 + down);
    }
    if !key.is_null() {
        let row = b.row(0);
        parts::pill(row, Some(if on { fixed!(foil_icon_stop) } else { fixed!(foil_icon_net) }), CStr::from_ptr(key), if on { Look::Plain } else { Look::Main }, Action(action));
        row.align(LV_ALIGN_TOP_MID, 0, 330 + down);
    }
}
