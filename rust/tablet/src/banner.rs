//! Moni on the banner: he stands there, greets, has something to tell, blinks, and moves his mouth while he
//! speaks. Korean he writes in his own hand, as pictures of the lines he knows; the rest is the plain letters.

use core::ffi::CStr;

use crate::airs;
use crate::c::*;
use crate::home::{is_editing, Do};
use crate::lv::*;
use crate::news;

const SIDE: i32 = 460;
/// How long a line stays, and how long he speaks it.
const STAYS_MS: u32 = 14_000;
const SPEAKS_MS: u32 = 2_200;
const BLINK_MS: u32 = 130;

/// The order is that of tools/pack_banner.py.
static GREETS: [&CStr; 6] = [c"Still awake?", c"Good morning", c"Good afternoon", c"Good evening", c"Good work today", c"Hello"];
static LINES: [&CStr; 8] = [
    c"There is still something to do. Will you finish it today?", c"New games came to the app store.", c"It is cold outside. Dress warmly.",
    c"It may rain. Take an umbrella.", c"It is very hot. Drink plenty of water.", c"Ask me anything at the bottom right.",
    c"Hold the screen to move the widgets.", c"Apps and music work without the internet.",
];
const _: () = assert!(GREETS.len() == (BANNER_LINE - BANNER_GREET) as usize && LINES.len() == (BANNER_PARTS - BANNER_LINE) as usize);

#[derive(Clone, Copy)]
struct Banner {
    shut: Obj,
    talk: Obj,
    /// What he says, and where it comes to rest.
    line: Obj,
    rest: i32,
    /// Since when he says this line, and when he blinks next.
    since: u32,
    blink: u32,
}
const AWAY: Banner = Banner { shut: Obj::NONE, talk: Obj::NONE, line: Obj::NONE, rest: 0, since: 0, blink: 0 };
static BANNER: Kept<Banner> = Kept::new(AWAY);
/// How many lines he has said.
static SAID: Kept<u32> = Kept::new(0);

pub fn forget() {
    let b = BANNER.get();
    BANNER.set(Banner { shut: Obj::NONE, talk: Obj::NONE, line: Obj::NONE, ..b });
}
fn ms() -> u32 {
    unsafe { lv_tick_get() }
}

fn greets() -> usize {
    let now = moment();
    match now.hour {
        _ if !now.set => 5,
        0..=4 => 0,
        5..=10 => 1,
        11..=16 => 2,
        17..=21 => 3,
        _ => 4,
    }
}

/// Is this one true now?
fn holds_true(line: usize) -> bool {
    unsafe {
        match line {
            0 => {
                let mut done = 0;
                ui_todo_count(&mut done) > done
            }
            1 => foil_row_count(FOIL_ROW_NEW) > 0,
            2 => airs::now().is_some_and(|n| n.feels <= 5),
            3 => airs::now().is_some_and(|n| n.rain >= 60),
            4 => airs::now().is_some_and(|n| n.feels >= 30),
            5 => crate::home::can_ask(),
            6 => true,
            _ => foil_wifi_state() != FOIL_WIFI_UP,
        }
    }
}
/// The line he is at: one that is true, each in its turn.
fn tells() -> usize {
    let of = |i: &usize| holds_true(*i);
    let count = (0..LINES.len()).filter(of).count().max(1);
    (0..LINES.len()).filter(of).nth(SAID.get() as usize % count).unwrap_or(6)
}
/// Pressed, he has the next thing to say at once.
pub fn nod() {
    SAID.set(SAID.get().wrapping_add(1));
    BANNER.set(Banner { since: ms().max(1), ..BANNER.get() });
}
/// The words come up from below when he begins them.
const RISE_MS: f32 = 420.0;
const RISE: f32 = 26.0;
fn rise(b: &Banner) {
    if b.line.is_none() {
        return;
    }
    let left = 1.0 - (ms().wrapping_sub(b.since) as f32 / RISE_MS).min(1.0);
    let y = b.rest + (left * left * left * RISE) as i32;
    if unsafe { lv_obj_get_y_aligned(b.line.0) } != y {
        b.line.pos(unsafe { lv_obj_get_x_aligned(b.line.0) }, y);
    }
}
/// Changes when he has something else to say.
pub fn stamp() -> u32 {
    let b = BANNER.get();
    if b.since != 0 && ms().wrapping_sub(b.since) > STAYS_MS {
        SAID.set(SAID.get().wrapping_add(1));
        BANNER.set(Banner { since: ms().max(1), ..b });
    }
    (greets() << 8 | tells()) as u32
}

fn part(on: Obj, which: u32, x: i32, y: i32) -> Obj {
    let (d, at) = unsafe { (foil_banner(which as i32), &*(&raw const foil_banner_parts).cast::<foil_part_t>().add(which as usize)) };
    if d.is_null() {
        return Obj::NONE;
    }
    on.picture(Fixed(d)).pos(x + at.x as i32, y + at.y as i32)
}

/// What he says, at (x, y) and as wide as `room`. How far down it reaches.
fn says(b: Obj, which: usize, is_greeting: bool, (x, y): (i32, i32), room: i32) -> i32 {
    let (all, from) = if is_greeting { (&GREETS[..], BANNER_GREET) } else { (&LINES[..], BANNER_LINE) };
    let words = all[which];
    let is_korean = word(words).as_ptr() != words.as_ptr(); // the pictures of the words are Korean
    let d = if is_korean && room >= 390 { unsafe { foil_banner(from as i32 + which as i32) } } else { core::ptr::null() };
    if !d.is_null() {
        let o = b.icon(Fixed(d), theme().ink).pos(x, y);
        return y + unsafe { lv_image_get_src_height(o.0) };
    }
    let size = if !is_greeting { 20 } else if room >= 390 { 32 } else { 24 };
    let line = unsafe { lv_font_get_line_height(bold(size)) };
    let rows = if is_greeting { 1 } else { 3 };
    news::lines(b, word(words).as_ptr(), bold(size), theme().ink, (x, y), room, rows);
    y + line
}

pub fn fill(b: Obj, w: i32, h: i32) -> Action {
    b.ground(theme().line);
    let was = BANNER.get();
    let mut now = Banner { since: if was.since == 0 { ms().max(1) } else { was.since }, blink: ms().wrapping_add(2400), ..AWAY };
    if h >= 420 && h > w {
        let (x, y) = ((w - SIDE) / 2, h - SIDE + 14);
        part(b, BANNER_MONI, x, y);
        now.shut = part(b, BANNER_SHUT, x, y);
        now.talk = part(b, BANNER_TALK, x, y);
        for o in [now.shut, now.talk] {
            if !o.is_none() {
                o.flag(LV_OBJ_FLAG_HIDDEN);
            }
        }
        let y = says(b, greets(), true, (24, 24), w - 48);
        now.rest = y + 12;
        now.line = b.plate(24, now.rest, w - 48, 90, 0, 0).opacity(0).unflag(LV_OBJ_FLAG_CLICKABLE);
        says(now.line, tells(), false, (0, 0), w - 48);
    } else {
        // Beside him what he greets with, when there is room for it.
        let side = (h * 21 / 20).min(SIDE);
        let him = b.picture(Fixed(unsafe { foil_banner(BANNER_MONI as i32) }));
        him.scale(SCALE_ONE * side as u32 / SIDE as u32);
        let over = (SIDE - side) / 2;
        him.pos(if w >= 300 { w - side } else { (w - side) / 2 } - over, h - side + 8 - over);
        if w >= 300 {
            let y = says(b, greets(), true, (20 + crate::widgets::key_room(), 18), w / 2 - 10);
            now.rest = y + 8;
            now.line = b.plate(20, now.rest, w / 2 - 20, 80, 0, 0).opacity(0).unflag(LV_OBJ_FLAG_CLICKABLE);
            says(now.line, tells(), false, (0, 0), w / 2 - 20);
        }
    }
    BANNER.set(now);
    rise(&now);
    // What he is asked has a key of its own under the board.
    if is_editing() { Do::Still.action(0) } else { Do::Nod.action(0) }
}

fn show(o: Obj, yes: bool) {
    if o.is_none() {
        return;
    }
    let is_hidden = unsafe { lv_obj_has_flag(o.0, LV_OBJ_FLAG_HIDDEN) };
    if yes == is_hidden {
        if yes { o.unflag(LV_OBJ_FLAG_HIDDEN) } else { o.flag(LV_OBJ_FLAG_HIDDEN) };
    }
}
pub fn tick() {
    let mut b = BANNER.get();
    rise(&b);
    if b.shut.is_none() {
        return;
    }
    let now = ms();
    let past = now.wrapping_sub(b.blink) as i32;
    if past > BLINK_MS as i32 {
        // Not like a clock.
        b.blink = now.wrapping_add(2400 + now.wrapping_mul(2654435761) % 3600);
        BANNER.set(b);
    }
    let is_shut = (0..=BLINK_MS as i32).contains(&past);
    show(b.shut, is_shut);
    show(b.talk, !is_shut && now.wrapping_sub(b.since) < SPEAKS_MS && now / 140 % 2 == 0);
}
