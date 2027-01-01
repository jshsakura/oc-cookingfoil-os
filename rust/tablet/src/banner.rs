//! Moni on the banner: he stands there, greets, has something to tell, blinks, and moves his mouth while he
//! speaks. Korean he writes in his own hand, as pictures of the lines he knows; the rest is the plain letters.

use core::ffi::CStr;

use crate::airs;
use crate::c::*;
use crate::home::{can_ask, holds, is_editing, Do};
use crate::lv::*;
use crate::news;

const SIDE: i32 = 460;
/// How long a line stays, and how long he speaks it.
const STAYS_MS: u32 = 14_000;
const SPEAKS_MS: u32 = 2_200;
const BLINK_MS: u32 = 130;

/// The order is that of tools/pack_banner.py.
static GREETS: [&CStr; 6] = [c"Still awake?", c"Good morning", c"Good afternoon", c"Good evening", c"Good work today", c"Hello"];
static LINES: [&CStr; 7] = [
    c"There is still something to do. Will you finish it today?", c"New games came to the store.", c"It is cold outside. Dress warmly.",
    c"It may rain. Take an umbrella.", c"It is very hot. Drink plenty of water.",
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
    room: i32,
    /// Which of his lines stands there.
    told: usize,
    /// Since when he says this line, and when he blinks next.
    since: u32,
    blink: u32,
}
const AWAY: Banner = Banner { shut: Obj::NONE, talk: Obj::NONE, line: Obj::NONE, rest: 0, room: 0, told: 0, since: 0, blink: 0 };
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
            5 => true,
            _ => foil_wifi_state() != FOIL_WIFI_UP,
        }
    }
}
/// The line he is at: one that is true, each in its turn.
fn tells() -> usize {
    let of = |i: &usize| holds_true(*i);
    let count = (0..LINES.len()).filter(of).count().max(1);
    (0..LINES.len()).filter(of).nth(SAID.get() as usize % count).unwrap_or(5)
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
/// Changes when he has to be drawn anew. Not for the next line he says: that is only other words on the same card,
/// and the whole card takes a sixth of a second to draw.
pub fn stamp() -> u32 {
    ((can_ask() as usize) << 8 | greets()) as u32
}
/// His next line when this one has stood long enough, or is not true any more.
fn goes_on() {
    let mut b = BANNER.get();
    if b.since != 0 && ms().wrapping_sub(b.since) > STAYS_MS {
        SAID.set(SAID.get().wrapping_add(1));
        b.since = ms().max(1);
    }
    let tells = tells();
    if !b.line.is_none() && b.told != tells {
        unsafe {
            while lv_obj_get_child_count(b.line.0) > 0 {
                lv_obj_delete(lv_obj_get_child(b.line.0, 0));
            }
        }
        says(b.line, tells, false, (0, 0), b.room);
        b.told = tells;
    }
    BANNER.set(b);
}

/// Drawn `side` high instead of SIDE.
fn part(on: Obj, which: u32, x: i32, y: i32, side: i32) -> Obj {
    let (d, at) = unsafe { (foil_banner(which as i32), &*(&raw const foil_banner_parts).cast::<foil_part_t>().add(which as usize)) };
    if d.is_null() {
        return Obj::NONE;
    }
    let o = on.picture(Fixed(d));
    // It is drawn smaller about its own middle.
    let to = |at: i32, size: i32| (2 * at + size) * side / (2 * SIDE) - size / 2;
    let (w, h) = unsafe { (lv_image_get_src_width(o.0), lv_image_get_src_height(o.0)) };
    if side != SIDE {
        o.scale(SCALE_ONE * side as u32 / SIDE as u32);
    }
    o.pos(x + to(at.x as i32, w), y + to(at.y as i32, h))
}

/// How wide his handwriting may become, and the least it can still be read at.
const HAND: i32 = 396;
const HAND_LEAST: i32 = 280;
/// What he says, at (x, y) and as wide as `room`. How far down it reaches.
fn says(b: Obj, which: usize, is_greeting: bool, (x, y): (i32, i32), room: i32) -> i32 {
    let (all, from) = if is_greeting { (&GREETS[..], BANNER_GREET) } else { (&LINES[..], BANNER_LINE) };
    let words = all[which];
    let is_korean = word(words).as_ptr() != words.as_ptr(); // the pictures of the words are Korean
    let d = if is_korean && room >= HAND_LEAST { unsafe { foil_banner(from as i32 + which as i32) } } else { core::ptr::null() };
    if !d.is_null() {
        let o = b.icon(Fixed(d), theme().ink);
        let (w, h) = unsafe { (lv_image_get_src_width(o.0), lv_image_get_src_height(o.0)) };
        // Smaller on a narrow card, about its own middle.
        let to = |size: i32| size * room.min(HAND) / HAND;
        if room < HAND {
            o.scale(SCALE_ONE * room as u32 / HAND as u32);
        }
        o.pos(x + (to(w) - w) / 2, y + (to(h) - h) / 2);
        return y + to(h);
    }
    let size = if !is_greeting { 20 } else if room >= 390 { 32 } else if room >= 200 { 24 } else { 20 };
    let line = unsafe { lv_font_get_line_height(bold(size)) };
    let rows = if is_greeting { 1 } else { 3 };
    news::lines(b, word(words).as_ptr(), bold(size), theme().ink, (x, y), room, rows);
    y + line
}

const ASK_IN: i32 = 14;
const ASK_H: i32 = 52;
const BUBBLE_H: i32 = 44;
/// Where one asks him, at his feet: a bar where the card is large, a bubble where it is small. Its tail goes up to
/// him, whose middle is at `him`.
fn draw_ask(b: Obj, w: i32, h: i32, him: i32) {
    let t = theme();
    let pressed = |o: Obj| if is_editing() { o.unflag(LV_OBJ_FLAG_CLICKABLE) } else { holds(o.press(t.paper, Do::Ask.action(0))); o };
    if w >= 300 && h >= 278 {
        let bar = pressed(b.plate(ASK_IN, h - ASK_IN - ASK_H, w - 2 * ASK_IN, ASK_H, t.card, 16));
        bar.icon_duo_small(fixed!(foil_icon_chat), 26, 32, 0);
        bar.text(c"Ask the AI", plain(), t.ink).align(LV_ALIGN_LEFT_MID, 58, 0);
        mic(bar, 7);
        return;
    }
    // As far from every edge of the card.
    let wide = if w >= 300 { (w / 2 + 12).max(204) } else { w - 20 };
    let (x, y) = (10, h - 10 - BUBBLE_H);
    let tip = him.clamp(x + 28, x + wide - 28);
    unsafe { ui_tail(b.0, tip - 11, y - 11, 22, 13, t.card) };
    let bubble = b.plate(x, y, wide, BUBBLE_H, t.card, 18);
    if is_editing() { bubble.unflag(LV_OBJ_FLAG_CLICKABLE) } else { holds(bubble.press(t.line, Do::Ask.action(0))); bubble };
    bubble.text(c"Ask the AI", plain(), t.ink).align(LV_ALIGN_LEFT_MID, 14, 0);
    mic(bubble, 3);
}

/// To say it instead of writing it.
fn mic(b: Obj, inset: i32) {
    let k = b.plate(0, 0, 38, 38, accent(), 12);
    if is_editing() { k.unflag(LV_OBJ_FLAG_CLICKABLE) } else { k.press(accent_down(), Do::Speak.action(0)).steady() };
    unsafe { lv_obj_set_ext_click_area(k.0, 6) };
    k.align(LV_ALIGN_RIGHT_MID, -inset, 0).icon_small(fixed!(foil_icon_mic), INK, 19, 0);
}

/// Him, behind all that is said, with the eyes and the mouth that come and go.
fn stand(b: Obj, now: &mut Banner, x: i32, y: i32, side: i32) {
    let him = part(b, BANNER_MONI, x, y, side);
    now.shut = part(b, BANNER_SHUT, x, y, side);
    now.talk = part(b, BANNER_TALK, x, y, side);
    for (i, o) in [him, now.shut, now.talk].into_iter().enumerate().filter(|(_, o)| !o.is_none()) {
        unsafe { lv_obj_move_to_index(o.0, i as i32) };
        if i > 0 {
            o.flag(LV_OBJ_FLAG_HIDDEN);
        }
    }
}

pub fn fill(b: Obj, w: i32, h: i32) -> Action {
    b.ground(theme().line);
    let was = BANNER.get();
    let mut now = Banner { since: if was.since == 0 { ms().max(1) } else { was.since }, blink: ms().wrapping_add(2400), ..AWAY };
    let mut him_at = w / 2;
    if h >= 560 && w >= 400 {
        let (x, y) = ((w - SIDE) / 2, h - SIDE + 14);
        stand(b, &mut now, x, y, SIDE);
        let y = says(b, greets(), true, (24, 24), w - 48);
        now.rest = y + 12;
        now.line = b.plate(24, now.rest, w - 48, 90, 0, 0).opacity(0).unflag(LV_OBJ_FLAG_CLICKABLE);
        (now.room, now.told) = (w - 48, tells());
        says(now.line, now.told, false, (0, 0), now.room);
    } else {
        // What he greets with stands beside him on a wide card and over him on a high one; on a small one he is alone.
        let is_beside = w >= 300 && h * 10 < w * 9;
        let is_over = !is_beside && h >= 270;
        let (x, top, room) = if is_beside { (20 + crate::widgets::key_room(), 18, w / 2 - 20) } else { (18, 18, w - 36) };
        let mut foot = 0;
        if is_beside || is_over {
            let y = says(b, greets(), true, (x, top), room);
            now.rest = y + 8;
            foot = now.rest;
            // Only one thing where two would leave no room for him.
            if is_beside || h - foot - 70 >= w * 3 / 4 {
                now.line = b.plate(x, now.rest, room, 80, 0, 0).opacity(0).unflag(LV_OBJ_FLAG_CLICKABLE);
                (now.room, now.told) = (room, tells());
                says(now.line, now.told, false, (0, 0), room);
                foot += 58;
            }
        }
        let side = if is_beside { h * 21 / 20 } else { (h - foot + 8).min(w * 11 / 10) }.min(SIDE);
        if is_beside {
            him_at = w - side / 2;
        }
        stand(b, &mut now, him_at - side / 2, h - side + 8, side);
    }
    BANNER.set(now);
    rise(&now);
    if can_ask() && !crate::locks::is_on() {
        draw_ask(b, w, h, him_at);
    }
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
    goes_on();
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
