//! The pages about the device itself: what fills it and how to make room, and the version that runs.

use core::ffi::{c_char, c_void, CStr};

use crate::c::*;
use crate::frame::{is_tall, page_stage, EDGE, HEAD, TOP};
use crate::lv::*;
use crate::parts::{self, Look};
use crate::text::Text;

// Not among the declarations of c.rs: of LVGL.
extern "C" {
    fn lv_obj_set_style_clip_corner(obj: *mut lv_obj_t, value: bool, selector: u32);
}

const GAP: i32 = 12;
const LEFT_W: i32 = 372;
/// How high the card of the two places is when it lies over the other.
const TALL_H: i32 = HEAD + PLACE + GAP + 3 * KIND + PAD;
/// One place with its bar; a line that says what a colour is.
const PLACE: i32 = 126;
const KIND: i32 = 36;

fn size(bytes: u64) -> Text<24> {
    let mut words = [0 as c_char; 24];
    unsafe {
        ui_size_words(bytes, words.as_mut_ptr(), words.len() as i32);
        Text::new().add(CStr::from_ptr(words.as_ptr()).to_bytes())
    }
}
fn room_words(bytes: u64) -> Text<48> {
    Text::new().form(word(c"%s free"), size(bytes).bytes())
}
fn percent(part: u64, all: u64) -> i32 {
    (part * 100).checked_div(all).unwrap_or(0) as i32
}

/// # Safety
/// `disk` is filled by core/ui_storage.c and is only read here.
#[no_mangle]
unsafe extern "C" fn ui_tab_disk(disk: *const ui_disk_t) {
    let d = &*disk;
    page_stage();
    draw_places(d);
    let (x, y) = if is_tall() { (EDGE, TOP + TALL_H + GAP) } else { (EDGE + LEFT_W + GAP, TOP) };
    let wide = stage().page_w - EDGE - x;
    draw_clean(d, x, y, wide);
}

/// What is in the device and what is on the card, one bar over the other, and under them what each colour is. A press on
/// a place sends the games there from now on.
fn draw_places(d: &ui_disk_t) {
    let t = theme();
    let tall = is_tall();
    let (wide, high) = if tall { (stage().page_w - 2 * EDGE, TALL_H) } else { (LEFT_W, stage().page_h - 2 * TOP) };
    let on = Obj::root().plate(EDGE, TOP, wide, high, t.card, CARD);
    parts::title(c"Storage", None, EDGE, TOP);
    let room = wide - 2 * PAD;
    let is_alone = d.card == PORT_CARD_NO_SLOT;
    let w = if tall && !is_alone { (room - GAP) / 2 } else { room };
    let long = w - 2 * IN;
    const IN: i32 = 18;
    const BAR: (i32, i32) = (PLACE - 36, 18);
    let place = |i: i32, name: &CStr, words: *const c_char, full: Option<i32>, is_on: bool, action: Option<Action>| {
        let (x, y) = if tall { (PAD + i * (w + GAP), HEAD) } else { (PAD, HEAD + i * (PLACE + GAP)) };
        let b = on.plate(x, y, w, PLACE, t.line, CARD);
        if let Some(a) = action {
            b.press(t.paper, a);
        }
        b.line(name.as_ptr(), bold(20), t.ink, IN, 14, long);
        b.line(words, plain(), t.quiet, IN, 50, long - 60);
        if let Some(full) = full {
            let ink = if full > 95 { ALERT } else { t.ink };
            b.text_at(Text::<8>::new().num(full, 1).add(b"%").as_ptr(), bold(20), ink).align(LV_ALIGN_TOP_RIGHT, -IN, 50);
            // The bar cuts what is laid on it to its own round ends.
            let bar = b.plate(IN, BAR.0, long, BAR.1, t.paper, PILL);
            unsafe { lv_obj_set_style_clip_corner(bar.0, true, 0) };
            return Some((b, bar, is_on));
        }
        None
    };
    let goes_here = |b: Obj| {
        let mark = b.plate(0, 0, 10, 28, accent(), PILL);
        let words = unsafe { ui_text_width(word(c"Games go here").as_ptr(), bold(16)) };
        unsafe { lv_obj_set_width(mark.0, words + 24) };
        mark.text(c"Games go here", bold(16), INK).center();
        mark.align(LV_ALIGN_TOP_RIGHT, -IN + 6, 12);
    };
    let is_in = d.card == PORT_CARD_IN;
    let on_card = d.on_card && is_in;

    if let Some((b, bar, is_on)) = place(0, c"Built-in", room_words(d.left).as_ptr(), Some(percent(d.all - d.left, d.all)), !on_card, is_in.then(|| act(A_PLACE, 1))) {
        let mut from = 0;
        for k in d.kind.iter().filter(|k| k.size > 0 && d.all > 0) {
            // Something small still has to be seen, and a hair of the bar stays between two.
            let wide = ((k.size * long as u64 / d.all) as i32).max(6).min(long - from);
            if wide < 3 {
                break;
            }
            bar.plate(from, 0, wide - 2, BAR.1, k.color, 0);
            from += wide;
        }
        if is_on && is_in {
            goes_here(b);
        }
    }
    let card = match d.card {
        PORT_CARD_IN => place(1, c"SD card", room_words(d.card_left).as_ptr(), Some(percent(d.card_all - d.card_left, d.card_all)), on_card, Some(act(A_PLACE, 2))),
        PORT_CARD_NO_SLOT => None,
        PORT_CARD_LOOKING => place(1, c"SD card", c"Looking".as_ptr(), None, false, None),
        PORT_CARD_UNREADABLE if d.formats => place(1, c"Format SD card", c"This card cannot be read".as_ptr(), None, false, Some(act(A_CLEAN, UI_DISK_WHATS as i32))),
        PORT_CARD_UNREADABLE => place(1, c"SD card", c"Only exFAT and FAT32".as_ptr(), None, false, Some(act(A_CARD, 0))),
        _ => place(1, c"SD card", c"None · tap to look".as_ptr(), None, false, Some(act(A_CARD, 0))),
    };
    if let Some((b, bar, is_on)) = card {
        let full = percent(d.card_all - d.card_left, d.card_all);
        bar.plate(0, 0, (long * full / 100).max(6), BAR.1, if full > 95 { ALERT } else { accent() }, 0);
        if is_on {
            goes_here(b);
        }
    }

    let places = if tall || is_alone { 1 } else { 2 };
    let top = HEAD + places * (PLACE + GAP) + 6;
    for (i, k) in (0..).zip(&d.kind) {
        let (col, row, w) = if tall { (i % 2, i / 2, (room - GAP) / 2) } else { (0, i, room) };
        let (x, y) = (PAD + col * (w + GAP), top + row * KIND);
        on.plate(x + 10, y + 6, 14, 14, k.color, PILL);
        on.line(k.name, plain(), t.ink, x + 36, y, w - 36 - 96);
        let words = size(k.size);
        let long = unsafe { ui_text_width(words.as_ptr(), bold(18)) };
        on.text_at(words.as_ptr(), bold(18), t.quiet).pos(x + w - 10 - long, y + 1);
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

/// Every way to make room that would make some.
fn draw_clean(d: &ui_disk_t, x: i32, y: i32, wide: i32) {
    let t = theme();
    let on = captioned(c"Make room", x, y, wide, stage().page_h - TOP - y);
    if d.freed > 0 {
        let words = Text::<64>::new().form(word(c"%s freed"), size(d.freed).bytes());
        on.text_at(words.as_ptr(), bold(18), t.good).align(LV_ALIGN_TOP_RIGHT, -20, 16);
    }
    // They share the room that is left, however many there are.
    let is_in = d.card == PORT_CARD_IN;
    let (formats, brings) = (d.formats && is_in, d.cores > 0 && is_in);
    let count = (d.games > 0) as i32 + formats as i32 + brings as i32 + d.clean.iter().filter(|k| k.size > 0).count() as i32;
    let rows = (count + 1) / 2;
    if rows == 0 {
        on.text(c"Nothing to clean up", plain(), t.quiet).center();
        return;
    }
    let wide = wide - 2 * PAD;
    let tall = (stage().page_h - TOP - y - CAPTION - PAD - (rows - 1) * GAP) / rows;
    let tall = tall.min(128);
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
    if brings {
        let many = Text::<48>::new().form(word(c"%d new · tap to add"), Text::<8>::new().num(d.cores, 1).bytes());
        tile(fixed!(foil_icon_down), c"Consoles on the card", many.as_ptr(), act(A_CORES, 0));
    }
    for (i, k) in (0..).zip(&d.clean).filter(|(_, k)| k.size > 0) {
        tile(fixed!(foil_icon_trash), unsafe { CStr::from_ptr(k.name) }, size(k.size).as_ptr(), act(A_CLEAN, i));
    }
    if formats {
        tile(fixed!(foil_icon_trash), c"Format SD card", c"Erases all of it".as_ptr(), act(A_CLEAN, UI_DISK_WHATS as i32));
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
    mark.icon(if progress >= 0 { fixed!(foil_icon_down) } else { fixed!(foil_icon_box) }, INK).shrink(SCALE_ONE * 3 / 2).center();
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
    let mark = b.plate(0, 0, 72, 72, if on { accent() } else { t.card }, 22).align(LV_ALIGN_TOP_MID, 0, 72);
    mark.icon(fixed!(foil_icon_link), if on { INK } else { t.ink }).center();
    b.text_at(if on { address } else { head }, bold(26), t.ink).align(LV_ALIGN_TOP_MID, 0, 168);
    let words = b.text_at(words, plain(), t.quiet);
    lv_obj_set_width(words.0, stage().page_w - 2 * EDGE - 60);
    lv_obj_set_style_text_align(words.0, LV_TEXT_ALIGN_CENTER, 0);
    words.align(LV_ALIGN_TOP_MID, 0, 212);
    // Where that takes two lines the rest makes way.
    let down = if is_tall() { 34 } else { 0 };
    if !count.is_null() {
        let row = b.row(8);
        row.text(c"Transfers", plain(), t.quiet);
        row.text_at(count, bold(20), t.ink);
        row.align(LV_ALIGN_TOP_MID, 0, 256 + down);
    }
    if !key.is_null() {
        let row = b.row(0);
        parts::pill(row, Some(if on { fixed!(foil_icon_stop) } else { fixed!(foil_icon_net) }), CStr::from_ptr(key), if on { Look::Plain } else { Look::Main }, Action(action));
        row.align(LV_ALIGN_TOP_MID, 0, 308 + down);
    }
}
