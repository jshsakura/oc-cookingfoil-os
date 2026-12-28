//! What the tablet shows while nobody uses it: a clock put together from parts. What lies behind it, the clock itself,
//! its typeface and colours, where it stands, what is told with it and what stands beside it are picked each by itself;
//! sixteen are ready made to begin with.
//!
//! What is written is drawn once, beside the glass, and kept with a shade under it (paint::mark); whatever moves behind
//! it is drawn picture by picture on one sheet, that is laid over it, and the whole goes onto the glass.

use core::ffi::{c_char, c_void, CStr};

use crate::c::*;
use crate::dash::Kind;
use crate::frame::{clock_words, page_stage};
use crate::gif::{self, Gif};
use crate::lv::*;
use crate::mark::{Inks, Over};
use crate::paper::Paper;
use crate::text::Text;
use crate::view::Sky;
use crate::{airs, toys, widgets};

/// Black where there is nothing, so that it does not light a room at night. A picture beside a clock is on a card.
static NIGHT: theme_t = theme_t { paper: 0, card: 0x15151a, ink: 0xf2f1ee, quiet: 0xb4b3ae, line: 0x26262d, pill: 0xf2f1ee, pill_text: 0x121216, good: 0x5ccc94 };

#[derive(Clone, Copy, PartialEq)]
enum Face { Digits, Stacked, Flip, Dial, Ring, Bars, Lamps, Words }
const FACES: [(Face, &CStr); 8] = [
    (Face::Digits, c"Plain digits"), (Face::Stacked, c"In two rows"), (Face::Flip, c"Flip clock"), (Face::Dial, c"Two hands"),
    (Face::Ring, c"Ring"), (Face::Bars, c"Digital"), (Face::Lamps, c"Light board"), (Face::Words, c"Spoken"),
];

#[derive(Clone, Copy, PartialEq)]
enum Back { Plain, Moving(Kind, Option<(f32, Sky)>), Photo, Gif }
/// Each with the two colours it is known by; a plain one is made of them.
const BACKS: [(Back, &CStr, u32, u32); 15] = [
    (Back::Plain, c"Black", 0x000000, 0x000000), (Back::Plain, c"Dusk", 0x2a1b52, 0xf0785a), (Back::Plain, c"Sea", 0x08304f, 0x35a5bd),
    (Back::Plain, c"Forest", 0x0c2a22, 0x4f8f63), (Back::Plain, c"Lavender", 0x35285e, 0xa58adb), (Back::Plain, c"Strawberry", 0xffcfdb, 0xff86a8),
    (Back::Plain, c"Morning", 0xfff1d0, 0xffc06e),
    (Back::Moving(Kind::Scene, None), c"Scenery", 0x4a9fe8, 0x5b9a6d), (Back::Moving(Kind::Scene, Some((21.0, Sky::Rain))), c"Rainy night", 0x232c44, 0x46536c),
    (Back::Moving(Kind::Scene, Some((10.0, Sky::Snow))), c"Snowy day", 0x9fb0c4, 0xe8eef4), (Back::Moving(Kind::Planets, None), c"Planets", 0x05060f, 0x1c2350),
    (Back::Moving(Kind::Fish, None), c"Aquarium", 0x3fb6cf, 0x0a3a5e), (Back::Moving(Kind::Stars, None), c"Starry", 0x12121c, 0x2b2b44),
    (Back::Photo, c"Photos", 0x6a5a4a, 0xc9a77f), (Back::Gif, c"GIF", 0x7a3fd0, 0xff6fae),
];

const FONTS: usize = 10;
const PALE: u32 = 0xf4f3ef;
/// The hours and the minutes; the first goes with the theme.
const INKS: [(u32, u32); 14] = [
    (PALE, 0), (PALE, PALE), (0xffc23d, 0xffc23d), (0xff8f70, 0xffd08a), (0x9ff0cf, 0x4fd6a5), (0xa9d8ff, 0x5fb0ff), (0xd9c8ff, 0xa98bf5),
    (0xffd0e0, 0xff86b3), (0xff5a4d, 0xff5a4d), (0x7dff9a, 0x7dff9a), (0xffffff, 0xff8f3d), (0x16161a, 0x16161a), (0x4a3a6a, 0xd0487a), (0x1f4f63, 0xe0603f),
];
const SIDES: [(Option<Kind>, &CStr); 6] = [
    (None, c"Clock alone"), (Some(Kind::Moni), c"Moni"), (Some(Kind::Days), c"Calendar"), (Some(Kind::Moon), c"Moon"), (Some(Kind::Week), c"Week ahead"), (Some(Kind::Desk), c"At a glance"),
];
const DATE: u8 = 1;
const AIR: u8 = 2;
const CELL: u8 = 4;
const SECONDS: u8 = 8;

/// How it is put together. In the settings it is kept as numbers in this order, after a 1: new ones come at the end.
#[derive(Clone, Copy, PartialEq)]
struct Look {
    back: u8,
    face: u8,
    font: u8,
    ink: u8,
    size: u8,
    /// Three across, three down.
    place: u8,
    shows: u8,
    side: u8,
}
const fn look(back: u8, face: u8, font: u8, ink: u8, size: u8, place: u8, shows: u8, side: u8) -> Look {
    Look { back, face, font, ink, size, place, shows, side }
}
const MADE: [(&CStr, Look); 16] = [
    (c"Large digits", look(0, 0, 0, 0, 2, 4, DATE | AIR, 0)), (c"Scenery", look(7, 0, 3, 1, 1, 1, DATE | AIR, 0)), (c"Aquarium", look(11, 0, 3, 1, 1, 1, DATE | AIR, 0)),
    (c"Flip clock", look(0, 2, 1, 1, 2, 4, DATE | AIR, 0)), (c"Two hands", look(1, 3, 0, 0, 2, 3, DATE | AIR, 0)), (c"Neon", look(4, 0, 8, 7, 1, 4, DATE, 0)),
    (c"Digital", look(0, 5, 0, 9, 2, 4, DATE | SECONDS, 0)), (c"Light board", look(0, 6, 0, 8, 2, 4, DATE, 0)), (c"Two rows", look(2, 1, 1, 0, 2, 3, DATE | AIR, 0)),
    (c"Moni", look(6, 0, 3, 12, 1, 5, DATE | AIR, 1)), (c"Planets", look(10, 0, 2, 5, 0, 6, DATE | AIR, 0)), (c"Rainy night", look(8, 0, 4, 1, 1, 4, DATE | AIR, 0)),
    (c"Spoken", look(3, 7, 0, 0, 1, 4, DATE, 0)), (c"Calendar", look(0, 0, 7, 3, 1, 5, DATE | AIR, 2)), (c"Photos", look(13, 0, 6, 1, 1, 6, DATE | AIR, 0)), (c"Pixels", look(9, 0, 9, 13, 0, 4, DATE | AIR, 0)),
];
/// Which of those the one before 0.2.22 is nearest to, by its number.
const ONCE: [u8; 12] = [0, 9, 3, 4, 1, 12, 10, 1, 2, 13, 0, 14];

fn chosen() -> Look {
    let l = unsafe { foil_settings.look };
    if l[0] == 0 {
        return MADE[ONCE.get(unsafe { foil_settings.face } as usize).copied().unwrap_or(0) as usize].1;
    }
    let held = |v: u8, n: usize| if (v as usize) < n { v } else { 0 };
    look(held(l[1], BACKS.len()), held(l[2], FACES.len()), held(l[3], FONTS), held(l[4], INKS.len()), held(l[5], 3), held(l[6], 9), l[7], held(l[8], SIDES.len()))
}
fn choose(l: Look) {
    unsafe {
        foil_settings.look = [1, l.back, l.face, l.font, l.ink, l.size, l.place, l.shows, l.side, 0];
        foil_settings_save();
    }
}
fn made_as(l: Look) -> Option<usize> {
    MADE.iter().position(|m| m.1 == l)
}
pub fn name() -> &'static CStr {
    made_as(chosen()).map_or(c"Your own", |i| MADE[i].0)
}
fn inks(l: Look) -> Inks {
    let (hour, minute) = INKS[l.ink as usize];
    let minute = if l.ink == 0 { accent() } else { minute };
    // Dark digits have dark words with them.
    let is_dark = (hour >> 8 & 255) < 0x60 && (hour >> 16 & 255) < 0x60;
    Inks { hour, minute, quiet: if is_dark { 0x3a3a44 } else { 0xd8d7d2 } }
}

/* ---------------------------------------------------------------- what is on the glass */

#[derive(Clone, Copy)]
struct On {
    is_on: bool,
    is_choosing: bool,
    look: Look,
    /// The sheet all of it is on.
    obj: Obj,
    px: *mut u16,
    w: i32,
    h: i32,
    /// What is written, and the part of it where there is anything.
    over: *mut u32,
    part: (usize, usize, usize, usize),
    stamp: u32,
    photo: i32,
    at: u32,
}
const OFF: On = On { is_on: false, is_choosing: false, look: MADE[0].1, obj: Obj::NONE, px: core::ptr::null_mut(), w: 0, h: 0, over: core::ptr::null_mut(), part: (0, 0, 0, 0), stamp: 0, photo: -1, at: 0 };
static ON: Kept<On> = Kept::new(OFF);

pub fn forget() {
    let on = ON.replace(OFF);
    unsafe { foil_big_free(on.over.cast()) };
}
pub fn is_on() -> bool {
    ON.get().is_on
}
/// Called while the clock is not on the glass: what is only for it is given back.
pub fn release() {
    let f = FILM.replace(NO_FILM);
    unsafe {
        foil_big_free(f.sheet.cast());
        foil_big_free(f.room.cast());
        foil_gif_want(core::ptr::null());
        if foil_share_is_open() {
            foil_share_close();
        }
    }
    TAB.set(Tab::Made);
}

fn stamp(l: Look) -> u32 {
    let now = moment();
    let mut charging = false;
    let cell = if l.shows & CELL != 0 { unsafe { ui_battery_now(&mut charging) } } else { 0 };
    let second = if l.shows & SECONDS != 0 { second() } else { 0 };
    let side = SIDES[l.side as usize].0.map_or(0, |k| widgets::stamp(k, &now));
    let minute = now.hour as u32 * 60 + now.minute as u32 + ((now.day as u32) << 11) + now.set as u32 * 77_777;
    [second, cell as u32 & 255 | (charging as u32) << 8, unsafe { foil_weather_seen() } as u32, side].iter().fold(minute, |a, v| a.wrapping_mul(16_777_619) ^ v)
}
fn second() -> u32 {
    unsafe { ui_second() as u32 }
}

/* ---------------------------------------------------------------- what is written */

/// The largest size, in steps of four, in which these digits are no wider and no higher than that.
fn size_for(font: u8, words: *const c_char, w: i32, h: i32) -> i32 {
    let small = unsafe { ui_face_font(font as i32, 48) }.cast::<c_void>();
    let (mut top, mut tall) = (0, 0);
    unsafe { ui_digit_box(small.cast(), &mut top, &mut tall) };
    let wide = unsafe { ui_text_width(words, small.cast()) };
    ((48 * w / wide.max(1)).min(48 * h / tall.max(1)) / 4 * 4).clamp(24, 460)
}
/// How large words in the typeface of the system may be.
fn plain_size(words: *const c_char, w: i32, most: i32) -> i32 {
    (50 * w / unsafe { ui_text_width(words, bold(50)) }.max(1)).min(most) / 4 * 4
}
/// Digits whose upper edge is at `y`. How wide they are.
fn digits(b: Obj, words: *const c_char, font: u8, size: i32, ink: u32, (x, y): (i32, i32)) -> i32 {
    let f = unsafe { ui_face_font(font as i32, size) }.cast::<c_void>();
    let (mut top, mut tall) = (0, 0);
    unsafe { ui_digit_box(f.cast(), &mut top, &mut tall) };
    b.own_text(words, f, ink).pos(x, y - top);
    unsafe { ui_text_width(words, f.cast()) }
}
fn tall_of(font: u8, size: i32) -> i32 {
    let (mut top, mut tall) = (0, 0);
    unsafe { ui_digit_box(ui_face_font(font as i32, size).cast(), &mut top, &mut tall) };
    tall
}
/// The hour as it is told, the minute.
fn told() -> (Text<8>, Text<8>) {
    let now = moment();
    if !now.set {
        return (Text::new().add(b"--"), Text::new().add(b"--"));
    }
    let all = clock_words(&now);
    let cut = all.bytes().iter().position(|&b| b == b':').unwrap_or(0);
    (Text::new().add(&all.bytes()[..cut]), Text::new().add(&all.bytes()[cut + 1..]))
}
fn half_day() -> Option<&'static CStr> {
    let now = moment();
    (now.set && unsafe { foil_settings.ampm }).then(|| word(if now.hour < 12 { c"AM" } else { c"PM" }))
}

/// Something drawn by paint::mark after LVGL is done.
#[derive(Clone, Copy)]
struct Shape {
    face: Face,
    at: (f32, f32, f32, f32),
}

/// The clock and what is told with it, in a part of the glass. Where a shape goes is given back.
fn write(b: Obj, l: Look, (x0, y0, w, h): (i32, i32, i32, i32), inks: Inks) -> Option<Shape> {
    let (face, now) = (FACES[l.face as usize].0, moment());
    let share = |of: [i32; 3]| of[l.size as usize];
    let (across, down) = (l.place as i32 % 3, l.place as i32 / 3);
    let (hour, minute) = told();

    // It is read from across the room.
    let small = if w < 420 { 26 } else { [28, 34, 38][l.size as usize] };
    // What stands under the time: a line for the day, one for the weather and the battery.
    let line = |words: &Text<96>| (words.bytes().len() > 0).then(|| b.own_text(words.as_ptr(), bold(small), inks.quiet));
    let is_apart = matches!(face, Face::Digits);
    let mut day = Text::<96>::new();
    if let Some(half) = half_day().filter(|_| !is_apart && face != Face::Words) {
        day = day.add(half.to_bytes()).add(b"  ");
    }
    if l.shows & DATE != 0 {
        day = if now.set { day.add(widgets::day_words(&now).bytes()) } else { day.add(word(c"Set once connected").to_bytes()) };
    }
    // Where the clock has no place for them, the seconds go with the day.
    let seconds = (l.shows & SECONDS != 0 && now.set).then(|| Text::<8>::new().num(second() as i32, 2));
    if let Some(s) = seconds.filter(|_| matches!(face, Face::Stacked | Face::Flip | Face::Ring | Face::Words)) {
        day = day.add(if day.bytes().is_empty() { b"" } else { b"   " }).add(s.bytes());
    }
    let day = line(&day);
    let row = b.row(12);
    let mut is_told = false;
    if let Some(air) = airs::now().filter(|_| l.shows & AIR != 0) {
        row.picture(Fixed(unsafe { ui_sky(air.sky as i32, true) }.cast()));
        row.text_at(airs::degrees(air.temp).as_ptr(), bold(small), inks.hour);
        row.text_at(Text::<32>::new().add(airs::degrees(air.low).bytes()).add(b" / ").add(airs::degrees(air.high).bytes()).as_ptr(), bold(small * 7 / 10), inks.quiet);
        is_told = true;
    }
    let mut charging = false;
    let cell = unsafe { ui_battery_now(&mut charging) };
    if l.shows & CELL != 0 {
        row.icon(if charging || cell < 0 { fixed!(foil_icon_bolt) } else { fixed!(foil_icon_power) }, inks.quiet);
        if cell >= 0 {
            row.text_at(Text::<8>::new().num(cell, 1).add(b"%").as_ptr(), bold(small * 8 / 10), inks.quiet);
        }
        is_told = true;
    }
    let (step, gap) = (small * 14 / 10, small * 8 / 10);
    let below = step * (day.is_some() as i32 + is_told as i32) + gap;

    let (most_w, most_h) = (w * share([52, 76, 100]) / 100, (h - below) * share([44, 70, 100]) / 100);
    // As wide and high as the clock is, and what draws it once its corner is known.
    let square = most_h.min(most_w);
    let mut shape = None;
    let left_of = |wide: i32| x0 + (w - wide) * across / 2;
    let top_of = |tall: i32| y0 + (h - below - tall) * down / 2;
    let (tw, th, top);
    match face {
        Face::Digits => {
            let all = Text::<16>::new().add(hour.bytes()).add(b":").add(minute.bytes());
            // Room for what stands small at either end.
            let size = size_for(l.font, all.as_ptr(), most_w * 100 / (100 + 14 * (half_day().is_some() as i32 + seconds.is_some() as i32)), most_h);
            let f = unsafe { ui_face_font(l.font as i32, size) }.cast::<c_void>();
            th = tall_of(l.font, size);
            let own = unsafe { ui_text_width(all.as_ptr(), f.cast()) };
            let little = (size / 6).clamp(24, 56) / 4 * 4;
            let half = half_day().map(|t| (t, unsafe { ui_text_width(t.as_ptr(), bold(little)) } + little / 2));
            let after = seconds.map(|s| (s, unsafe { ui_text_width(s.as_ptr(), bold(little)) } + little / 2));
            tw = own + half.map_or(0, |h| h.1) + after.map_or(0, |s| s.1);
            top = top_of(th);
            let mut x = left_of(tw);
            if let Some((words, wide)) = half {
                b.own_text(words.as_ptr(), bold(little), inks.quiet).pos(x, top - little / 6);
                x += wide;
            }
            x += digits(b, hour.as_ptr(), l.font, size, inks.hour, (x, top));
            x += digits(b, c":".as_ptr(), l.font, size, inks.quiet, (x, top));
            x += digits(b, minute.as_ptr(), l.font, size, inks.minute, (x, top));
            if let Some((words, _)) = after {
                b.own_text(words.as_ptr(), bold(little), inks.quiet).pos(x + little / 2, top + th - little);
            }
        }
        Face::Stacked => {
            let size = size_for(l.font, c"00".as_ptr(), most_w, most_h * 47 / 100);
            let one = tall_of(l.font, size);
            (tw, th) = (unsafe { ui_text_width(c"00".as_ptr(), ui_face_font(l.font as i32, size).cast()) }, one * 2 + one / 8);
            top = top_of(th);
            let x = left_of(tw);
            let hour = if hour.bytes().len() == 1 { Text::new().add(b"0").add(hour.bytes()) } else { hour };
            digits(b, hour.as_ptr(), l.font, size, inks.hour, (x, top));
            digits(b, minute.as_ptr(), l.font, size, inks.minute, (x, top + one + one / 8));
        }
        Face::Flip => {
            let gap = 18;
            let one = ((most_w - gap) / 2).min(most_h * 9 / 10);
            (tw, th) = (2 * one + gap, one * 10 / 9);
            top = top_of(th);
            let size = size_for(l.font, c"00".as_ptr(), one * 80 / 100, th * 66 / 100);
            for (i, (words, ink)) in (0..).zip([(hour, inks.hour), (minute, inks.minute)]) {
                let c = b.plate(left_of(tw) + i * (one + gap), top, one, th, 0x1b1b21, one / 9);
                let wide = unsafe { ui_text_width(words.as_ptr(), ui_face_font(l.font as i32, size).cast()) };
                // Dark digits would not be seen on it.
                let ink = if inks.quiet == 0x3a3a44 { PALE } else { ink };
                digits(c, words.as_ptr(), l.font, size, ink, ((one - wide) / 2, (th - tall_of(l.font, size)) / 2));
                c.plate(0, th / 2 - 2, one, 4, 0x08080b, 0);
            }
        }
        Face::Words => {
            let [a, c, part] = if now.set { spoken(&now) } else { [Text::new().add(b"--"), Text::new(), Text::new()] };
            let size = plain_size(a.as_ptr(), most_w, most_h * 34 / 100).min(plain_size(c.as_ptr(), most_w, most_h * 34 / 100)).max(32);
            let width = |t: &Text<48>, s: i32| unsafe { ui_text_width(t.as_ptr(), bold(s)) };
            (tw, th) = (width(&a, size).max(width(&c, size)), size * 26 / 10 + 44);
            top = top_of(th);
            for (words, s, y, ink) in [(&part, 32, 0, inks.quiet), (&a, size, 44, inks.hour), (&c, size, 44 + size * 12 / 10, inks.minute)] {
                let x = left_of(tw) + (tw - width(words, s)) * across / 2;
                b.own_text(words.as_ptr(), bold(s), ink).pos(x, top + y);
            }
        }
        _ => {
            (tw, th) = match face {
                Face::Dial | Face::Ring => (square, square),
                // With the seconds they are longer: as wide as six digits and two colons.
                Face::Bars => { let long = if seconds.is_some() { 43 } else { 28 }; let tall = most_h.min(most_w * 10 / long); (tall * long / 10, tall) }
                _ => { let long = if seconds.is_some() { 39 } else { 25 }; let tall = most_h.min(most_w * 7 / long); (tall * long / 7, tall) }
            };
            top = top_of(th);
            let x = left_of(tw);
            if face == Face::Ring {
                let all = Text::<16>::new().add(hour.bytes()).add(b":").add(minute.bytes());
                let size = size_for(l.font, all.as_ptr(), square * 64 / 100, square * 40 / 100);
                let f = unsafe { ui_face_font(l.font as i32, size) }.cast::<c_void>();
                let mut at = (x + (square - unsafe { ui_text_width(all.as_ptr(), f.cast()) }) / 2, top + (square - tall_of(l.font, size)) / 2);
                for (words, ink) in [(hour.as_ptr(), inks.hour), (c":".as_ptr(), inks.quiet), (minute.as_ptr(), inks.minute)] {
                    at.0 += digits(b, words, l.font, size, ink, at);
                }
            }
            shape = Some(Shape { face, at: (x as f32, top as f32, tw as f32, th as f32) });
        }
    }
    let mut y = top + th + gap;
    unsafe { lv_obj_update_layout(b.0) };
    // Under the clock, and in its middle unless that would leave the glass.
    let under = |o: Obj, y: i32| {
        let wide = unsafe { lv_obj_get_width(o.0) };
        let x = left_of(tw) + (tw - wide) * across / 2;
        o.pos(x.clamp(x0, (x0 + w - wide).max(x0)), y);
    };
    if let Some(day) = day {
        under(day, y);
        y += step;
    }
    under(row, y);
    shape
}

/// All that is written, drawn beside the glass and kept with its shade.
fn draw_over(on: &mut On) {
    unsafe { foil_big_free(on.over.cast()) };
    (on.over, on.stamp) = (core::ptr::null_mut(), stamp(on.look));
    let (l, w, h) = (on.look, on.w, on.h);
    let b = Obj::root().plate(-4000, 0, w, h, 0, 0).opacity(0);
    let inks = inks(l);
    let m = if on.is_choosing { 22 } else { 40 };
    let mut room = (m, m, w - 2 * m, h - 2 * m);
    if let Some(kind) = SIDES[l.side as usize].0 {
        // The picture takes the side the clock does not stand on.
        let at = if w > h {
            let side = (h - 2 * m).min(w * 48 / 100);
            let is_right = l.place % 3 == 0;
            room = (if is_right { m } else { side + 2 * m }, m, w - side - 3 * m, h - 2 * m);
            (if is_right { w - m - side } else { m }, (h - side) / 2, side, side)
        } else {
            let side = (w - 2 * m).min(h * 46 / 100);
            let is_low = l.place / 3 == 0;
            room = (m, if is_low { m } else { side + 2 * m }, w - 2 * m, h - side - 3 * m);
            ((w - side) / 2, if is_low { h - m - side } else { m }, side, side)
        };
        unsafe { ui_art_now(true) };
        widgets::fill(b.plate(at.0, at.1, at.2, at.3, theme().card, CARD), kind, at.2, at.3);
        unsafe { ui_art_now(false) };
    }
    let shape = write(b, l, room, inks);
    let dots = unsafe { ui_look(b.0, w, h) };
    unsafe { lv_obj_delete(b.0) };
    crate::home::forget_players();
    if dots.is_null() {
        return;
    }
    let mut over = Over { dots: unsafe { core::slice::from_raw_parts_mut(dots, (w * h) as usize) }, w: w as usize, h: h as usize };
    over.take();
    if let Some(Shape { face, at }) = shape {
        let (now, (hour, minute)) = (moment(), told());
        let mut words = Text::<16>::new().add(hour.bytes()).add(b":").add(minute.bytes());
        if l.shows & SECONDS != 0 && now.set {
            words = words.add(b":").num(second() as i32, 2);
        }
        match face {
            Face::Dial => over.dial(at, (now.hour as u32, now.minute as u32, (l.shows & SECONDS != 0).then(second)), inks),
            Face::Ring => over.round(at, now.minute as u32, inks),
            Face::Bars => over.bars(at, words.bytes(), inks),
            _ => over.lamps(at, words.bytes(), inks),
        }
    }
    if has_shade(l) {
        over.shade();
    }
    on.part = over.bounds();
    on.over = dots;
}
/// Under words on a picture lies a shade; on one colour they need none, nor dark ones anywhere.
fn has_shade(l: Look) -> bool {
    BACKS[l.back as usize].0 != Back::Plain && inks(l).quiet != 0x3a3a44
}

/* ---------------------------------------------------------------- what lies behind it */

/// The GIF as far as it was read.
#[derive(Clone, Copy)]
struct Film {
    gif: Option<Gif>,
    data: *const u8,
    sheet: *mut u16,
    room: *mut gif::Room,
    /// When the next picture is due.
    due: u32,
}
const NO_FILM: Film = Film { gif: None, data: core::ptr::null(), sheet: core::ptr::null_mut(), room: core::ptr::null_mut(), due: 0 };
static FILM: Kept<Film> = Kept::new(NO_FILM);

/// Reads on when it is time. True when there is another picture than before.
fn turn_film(now: u32) -> bool {
    let mut f = FILM.get();
    let (data, size) = unsafe {
        foil_gif_want((&raw const foil_settings.gif).cast());
        let mut size = 0;
        (foil_gif(&mut size), size)
    };
    if data.is_null() {
        return false;
    }
    let all = unsafe { core::slice::from_raw_parts(data, size) };
    if f.data != data || f.gif.is_none() {
        unsafe { foil_big_free(f.sheet.cast()) };
        f = Film { gif: Gif::open(all), data, sheet: core::ptr::null_mut(), due: now, ..f };
        if let Some(g) = f.gif {
            f.sheet = unsafe { foil_big_alloc(g.w * g.h * 2) }.cast();
        }
        if f.room.is_null() {
            f.room = unsafe { foil_big_alloc(core::mem::size_of::<gif::Room>()) }.cast();
        }
    }
    let mut is_new = false;
    if let Some(g) = f.gif.as_mut().filter(|_| !f.sheet.is_null() && !f.room.is_null() && now.wrapping_sub(f.due) < u32::MAX / 2) {
        let sheet = unsafe { core::slice::from_raw_parts_mut(f.sheet, g.w * g.h) };
        if let Some(ms) = g.step(all, sheet, unsafe { &mut *f.room }) {
            // One that is late does not hurry after.
            f.due = if now.wrapping_sub(f.due) > 400 { now + ms } else { f.due + ms };
            is_new = true;
        }
    }
    FILM.set(f);
    is_new
}

/// Both cores take rows from here until none is left.
struct Rows<'a> {
    next: core::sync::atomic::AtomicUsize,
    px: *mut u16,
    w: usize,
    h: usize,
    film: Option<(&'a [u16], usize, usize)>,
    over: Option<(Over<'a>, (usize, usize, usize, usize), bool)>,
}
const STRIP: usize = 24;
extern "C" fn lay_rows(work: *mut c_void) {
    let r = unsafe { &*work.cast::<Rows>() };
    loop {
        let y = r.next.fetch_add(STRIP, core::sync::atomic::Ordering::Relaxed);
        if y >= r.h {
            return;
        }
        let n = STRIP.min(r.h - y);
        // No two strips have a dot in common.
        let mut p = Paper { px: unsafe { core::slice::from_raw_parts_mut(r.px.add(y * r.w), n * r.w) }, w: r.w, h: n };
        if let Some((from, w, h)) = r.film {
            gif::cover(&mut p, y, (r.w, r.h), from, w, h);
        }
        if let Some((over, part, is_shaded)) = &r.over {
            over.lay(&mut p, y, *part, *is_shaded);
        }
    }
}

/// One picture: what lies behind, and what is written over it.
fn compose(on: &On, dt: f32) {
    if on.px.is_null() {
        return;
    }
    let (w, h) = (on.w as usize, on.h as usize);
    let (back, _, head, foot) = BACKS[on.look.back as usize];
    let mut p = Paper { px: unsafe { core::slice::from_raw_parts_mut(on.px, w * h) }, w, h };
    let mut film = None;
    match back {
        Back::Plain => if head == foot { p.fill(head) } else { p.fade(head, foot) },
        Back::Moving(kind, as_if) => toys::scene(&mut p, kind, as_if, dt),
        Back::Photo => {
            let from = unsafe { foil_photo(on.w, on.h) };
            if from.is_null() { p.fade(0x2c2620, 0x5b4a3a) } else { p.px.copy_from_slice(unsafe { core::slice::from_raw_parts(from, w * h) }) }
        }
        Back::Gif => {
            let f = FILM.get();
            match f.gif.filter(|g| g.count > 0 && !f.sheet.is_null()) {
                Some(g) => film = Some((unsafe { core::slice::from_raw_parts(f.sheet, g.w * g.h) }, g.w, g.h)),
                None => p.fade(0x241542, 0x5a2f6a),
            }
        }
    }
    let over = (!on.over.is_null()).then(|| (Over { dots: unsafe { core::slice::from_raw_parts_mut(on.over, w * h) }, w, h }, on.part, has_shade(on.look)));
    let rows = Rows { next: core::sync::atomic::AtomicUsize::new(0), px: on.px, w, h, film, over };
    unsafe { port_both(Some(lay_rows), (&raw const rows).cast_mut().cast()) };
}

#[no_mangle]
extern "C" fn ui_tab_lock(is_choosing: bool, touched: Action) {
    page_stage();
    set_stage(ui_t { T: &NIGHT, ..stage() });
    let (w, all) = screen_size();
    let h = if is_choosing { all - panel_tall() } else { all };
    let look = chosen();
    let Some((obj, px)) = sheet(Obj::root(), w, h) else { return };
    obj.pos(0, 0);
    let mut on = On { is_on: true, is_choosing, look, obj, px: px.as_mut_ptr(), w, h, at: unsafe { lv_tick_get() }, ..OFF };
    ON.set(on);
    draw_over(&mut on);
    match BACKS[look.back as usize].0 {
        Back::Photo => unsafe { foil_photo_want(w, h) },
        Back::Gif => { turn_film(on.at); }
        _ => {}
    }
    on.photo = unsafe { foil_photo_seen() };
    compose(&on, 0.0);
    ON.set(on);
    let front = Obj::root().plate(0, 0, w, h, 0, 0).opacity(0).flag(LV_OBJ_FLAG_CLICKABLE);
    if is_choosing {
        draw_panel(w, h, look);
    } else {
        front.on(LV_EVENT_CLICKED, touched_by, touched.0 as usize);
    }
}
unsafe extern "C" fn touched_by(e: *mut c_void) {
    ui_on_action(e);
}

/// Called all the time while it is on the glass.
#[no_mangle]
extern "C" fn ui_tab_lock_tick() {
    /// Behind a clock nothing has to be quick.
    const FRAME_MS: u32 = 66;
    let mut on = ON.get();
    if !on.is_on || unsafe { port_revealing() } {
        return;
    }
    if on.is_choosing && watch_share() {
        return;
    }
    let ms = unsafe { lv_tick_get() };
    let mut is_other = false;
    if on.stamp != stamp(on.look) {
        draw_over(&mut on);
        is_other = true;
    }
    let gone = ms.wrapping_sub(on.at);
    match BACKS[on.look.back as usize].0 {
        Back::Plain => {}
        Back::Moving(..) => is_other |= gone >= FRAME_MS,
        Back::Gif => is_other |= turn_film(ms),
        Back::Photo => unsafe {
            foil_photo_want(on.w, on.h);
            if on.photo != foil_photo_seen() {
                on.photo = foil_photo_seen();
                is_other = true;
            }
        },
    }
    if is_other {
        on.at = ms;
        compose(&on, gone.min(200) as f32 / 1000.0);
        if !toys::onto_glass(on.px, on.w, on.h) {
            unsafe { lv_obj_invalidate(on.obj.0) };
        }
    }
    ON.set(on);
}

/* ---------------------------------------------------------------- putting it together */

#[derive(Clone, Copy, PartialEq)]
enum Tab { Made, Back, Face, Font, Ink, Place, Shows, Gifs }
const TABS: [(Tab, &CStr); 7] = [
    (Tab::Made, c"Ready made"), (Tab::Back, c"Behind it"), (Tab::Face, c"Clock"), (Tab::Font, c"Typeface"), (Tab::Ink, c"Colour"), (Tab::Place, c"Place"), (Tab::Shows, c"Shown"),
];
static TAB: Kept<Tab> = Kept::new(Tab::Made);
/// What a key of the panel stands for; what of it is added.
const EACH: i32 = 64;
#[derive(Clone, Copy)]
enum Key { Tab, Made, Back, Face, Font, Ink, Place, Size, Shows, Side, Half, Gif, Share }
fn key(k: Key, n: usize) -> Action {
    act(A_FACE, k as i32 * EACH + n as i32)
}

#[no_mangle]
extern "C" fn ui_tab_lock_step(by: i32) {
    let at = made_as(chosen()).map_or(if by > 0 { -1 } else { 0 }, |i| i as i32);
    choose(MADE[(at + by).rem_euclid(MADE.len() as i32) as usize].1);
    again();
}
#[no_mangle]
extern "C" fn ui_tab_lock_key(n: i32) {
    let (k, v) = (n / EACH, (n % EACH) as u8);
    let mut l = chosen();
    let is = |to: Key| k == to as i32;
    if is(Key::Tab) {
        TAB.set(TABS.get(v as usize).map_or(Tab::Made, |t| t.0));
        unsafe { foil_share_close() };
        return again();
    }
    if is(Key::Made) {
        l = MADE.get(v as usize).map_or(l, |m| m.1);
    } else if is(Key::Back) {
        l.back = v;
        if BACKS.get(v as usize).is_some_and(|b| b.0 == Back::Gif) {
            TAB.set(Tab::Gifs);
            unsafe {
                if foil_gif_count(true) > 0 && foil_settings.gif[0] == 0 {
                    pick_gif(0);
                }
            }
        }
    } else if is(Key::Face) {
        l.face = v;
    } else if is(Key::Font) {
        l.font = v;
    } else if is(Key::Ink) {
        l.ink = v;
    } else if is(Key::Place) {
        l.place = v;
    } else if is(Key::Size) {
        l.size = v;
    } else if is(Key::Shows) {
        l.shows ^= v;
    } else if is(Key::Side) {
        l.side = v;
    } else if is(Key::Half) {
        unsafe { foil_settings.ampm = !foil_settings.ampm };
    } else if is(Key::Gif) {
        pick_gif(v as i32);
    } else if is(Key::Share) {
        unsafe {
            if foil_share_is_open() { foil_share_close() } else { IS_REFUSED.set(!foil_share_open()) }
            foil_gif_count(true);
        }
        SEEN.set(0);
        return again();
    }
    choose(l);
    again();
}
fn pick_gif(i: i32) {
    unsafe {
        let name = CStr::from_ptr(foil_gif_name(i)).to_bytes_with_nul();
        let to = &mut *(&raw mut foil_settings.gif);
        for (to, &from) in to.iter_mut().zip(name) {
            *to = from as c_char;
        }
    }
}

/// How many came from the phone when it was last looked, and whether there was no network to ask for them.
static SEEN: Kept<i32> = Kept::new(0);
static IS_REFUSED: Kept<bool> = Kept::new(false);
/// Something came: it is there to be picked at once, and the last GIF is taken. True when all is drawn anew.
fn watch_share() -> bool {
    let count = unsafe { if foil_share_is_open() { foil_share_count() } else { SEEN.get() } };
    if count == SEEN.get() {
        return false;
    }
    SEEN.set(count);
    let had = unsafe { foil_gif_count(false) };
    let has = unsafe { foil_gif_count(true) };
    if has > had && BACKS[chosen().back as usize].0 == Back::Gif {
        pick_gif(has - 1);
        choose(chosen());
    }
    unsafe { foil_photo_next() };
    again();
    true
}

const TILE_H: i32 = 58;
const GAP: i32 = 10;
const SIDE: i32 = 18;
const HEAD: i32 = 74;
fn columns() -> i32 {
    if crate::frame::is_tall() { 4 } else { 8 }
}
fn panel_tall() -> i32 {
    HEAD + 16 / columns() * (TILE_H + GAP) + 10
}

/// One of the things to choose from: where it is among them, and whether it is the one.
fn tile(on: Obj, i: usize, wide: i32, is_chosen: bool, action: Action) -> Obj {
    let (c, r) = (i as i32 % columns(), i as i32 / columns());
    let t = theme();
    let b = on.plate(SIDE + c * (wide + GAP), HEAD + r * (TILE_H + GAP), wide, TILE_H, t.line, 14).press(t.card, action);
    if is_chosen { b.outline(accent(), 3) } else { b }
}
fn named(b: Obj, words: &CStr, wide: i32, ink: u32) {
    let l = b.line(words.as_ptr(), plain(), ink, 0, 0, wide - 12).align(LV_ALIGN_CENTER, 0, 0);
    unsafe { lv_obj_set_style_text_align(l.0, LV_TEXT_ALIGN_CENTER, 0) };
}
fn with_icon(b: Obj, icon: Fixed, words: &CStr, ink: u32) {
    let r = b.row(6);
    r.icon_small(icon, ink, 12, 0);
    r.text(words, plain(), ink);
    r.center();
}

fn draw_panel(w: i32, y: i32, l: Look) {
    use crate::parts::{pill, Look as As};
    let t = theme();
    let tab = TAB.get();
    let panel = Obj::root().plate(0, y, w, panel_tall(), 0x15151a, 0).flag(LV_OBJ_FLAG_CLICKABLE);
    let wide = (w - 2 * SIDE - (columns() - 1) * GAP) / columns();

    // Which part is being picked; more than fit are pushed along.
    let done = panel.row(0);
    pill(done, Some(fixed!(foil_icon_check)), c"Done", As::Main, go(S_SET));
    done.align(LV_ALIGN_TOP_RIGHT, -SIDE, 15);
    unsafe { lv_obj_update_layout(done.0) };
    let room = w - 2 * SIDE - GAP - unsafe { lv_obj_get_width(done.0) };
    let strip = panel.plate(SIDE, 13, room, 48, 0x15151a, 0).flag(LV_OBJ_FLAG_SCROLLABLE);
    unsafe {
        lv_obj_set_scroll_dir(strip.0, LV_DIR_HOR);
        lv_obj_set_scrollbar_mode(strip.0, LV_SCROLLBAR_MODE_OFF);
    }
    let mut x = 0;
    for (i, (which, name)) in TABS.into_iter().enumerate() {
        let is_it = which == tab || (which == Tab::Back && tab == Tab::Gifs);
        let own = unsafe { ui_text_width(word(name).as_ptr(), bold(20)) } + 30;
        let k = strip.plate(x, 0, own, 48, if is_it { t.pill } else { 0x15151a }, 14).press(t.line, key(Key::Tab, i));
        k.text(name, bold(20), if is_it { t.pill_text } else { t.quiet }).center();
        if is_it {
            unsafe {
                lv_obj_update_layout(strip.0);
                lv_obj_scroll_to_x(strip.0, (x + own / 2 - room / 2).max(0), false);
            }
        }
        x += own + 2;
    }

    match tab {
        Tab::Made => for (i, (name, made)) in MADE.into_iter().enumerate() {
            let b = tile(panel, i, wide, made == l, key(Key::Made, i));
            swatch(b, wide, made.back);
            named(b, name, wide, inks_on(made));
        },
        Tab::Back => {
            for (i, (_, name, ..)) in BACKS.into_iter().enumerate() {
                let b = tile(panel, i, wide, i == l.back as usize, key(Key::Back, i));
                swatch(b, wide, i as u8);
                named(b, name, wide, if (5..=6).contains(&i) || i == 9 { INK } else { WHITE });
            }
            with_icon(tile(panel, BACKS.len(), wide, false, key(Key::Share, 0)), fixed!(foil_icon_phone), c"From a phone", t.ink);
        }
        Tab::Face => for (i, (_, name)) in FACES.into_iter().enumerate() {
            named(tile(panel, i, wide, i == l.face as usize, key(Key::Face, i)), name, wide, t.ink);
        },
        Tab::Font => for i in 0..FONTS {
            let b = tile(panel, i, wide, i == l.font as usize, key(Key::Font, i));
            let f = unsafe { ui_face_font(i as i32, if i == 9 { 24 } else { 36 }) }.cast::<c_void>();
            let (mut top, mut tall) = (0, 0);
            unsafe { ui_digit_box(f.cast(), &mut top, &mut tall) };
            let own = unsafe { ui_text_width(c"12:34".as_ptr(), f.cast()) };
            b.own_text(c"12:34".as_ptr(), f, t.ink).pos((wide - own) / 2, (TILE_H - tall) / 2 - top);
        },
        Tab::Ink => for (i, (hour, minute)) in INKS.into_iter().enumerate() {
            let b = tile(panel, i, wide, i == l.ink as usize, key(Key::Ink, i));
            for (x, rgb) in [(-15, hour), (15, if i == 0 { accent() } else { minute })] {
                b.plate(0, 0, 32, 32, rgb, PILL).align(LV_ALIGN_CENTER, x, 0).outline(0x5a5a64, 1).unflag(LV_OBJ_FLAG_CLICKABLE);
            }
        },
        Tab::Place => draw_places(panel, l),
        Tab::Shows => {
            let on = [(c"AM and PM", fixed!(foil_icon_clock), unsafe { foil_settings.ampm }, key(Key::Half, 0)), (c"Date", fixed!(foil_icon_cal), l.shows & DATE != 0, key(Key::Shows, DATE as usize)),
                (c"Weather", fixed!(foil_icon_sky), l.shows & AIR != 0, key(Key::Shows, AIR as usize)), (c"Battery", fixed!(foil_icon_bolt), l.shows & CELL != 0, key(Key::Shows, CELL as usize)),
                (c"Seconds", fixed!(foil_icon_watch), l.shows & SECONDS != 0, key(Key::Shows, SECONDS as usize))];
            for (i, (name, icon, is_shown, action)) in on.into_iter().enumerate() {
                let b = tile(panel, i, wide, false, action);
                with_icon(if is_shown { b.ground(accent()) } else { b }, icon, name, if is_shown { INK } else { t.quiet });
            }
            for (i, (_, name)) in SIDES.into_iter().enumerate() {
                named(tile(panel, 8 + i, wide, i == l.side as usize, key(Key::Side, i)), name, wide, t.ink);
            }
        }
        Tab::Gifs => {
            let b = tile(panel, 0, wide, false, key(Key::Share, 0));
            with_icon(b.ground(accent()), fixed!(foil_icon_phone), c"From a phone", INK);
            let chosen = unsafe { CStr::from_ptr((&raw const foil_settings.gif).cast()) };
            for i in 0..unsafe { foil_gif_count(false) }.min(15) {
                let name = unsafe { CStr::from_ptr(foil_gif_name(i)) };
                let b = tile(panel, 1 + i as usize, wide, name == chosen, key(Key::Gif, i as usize));
                let shown = Text::<64>::new().add(name.to_bytes().rsplit_once_dot());
                let f = b.own_line(shown.as_ptr(), plain(), t.ink, 0, 0, wide - 12).align(LV_ALIGN_CENTER, 0, 0);
                unsafe { lv_obj_set_style_text_align(f.0, LV_TEXT_ALIGN_CENTER, 0) };
            }
        }
    }
    draw_share(w, y);
}
trait Stem {
    fn rsplit_once_dot(&self) -> &[u8];
}
impl Stem for [u8] {
    /// A name without what stands after its last dot.
    fn rsplit_once_dot(&self) -> &[u8] {
        self.iter().rposition(|&b| b == b'.').map_or(self, |at| &self[..at])
    }
}
fn inks_on(l: Look) -> u32 {
    if matches!(l.back, 5 | 6 | 9) { INK } else { WHITE }
}
/// The colours something is known by, under its name.
fn swatch(b: Obj, wide: i32, back: u8) {
    let (_, _, head, foot) = BACKS[back as usize];
    let (w, h) = (wide - 8, TILE_H - 8);
    if let Some((o, px)) = sheet(b, w, h) {
        o.pos(4, 4);
        let mut p = Paper { px, w: w as usize, h: h as usize };
        if head == foot { p.fill(head) } else { p.fade(head, foot) }
        p.round(11.0, theme().line);
    }
}
/// Nine places on a little glass, and three sizes.
fn draw_places(panel: Obj, l: Look) {
    let t = theme();
    let is_wide = columns() == 8;
    let all = 2 * TILE_H + GAP;
    let (cw, ch) = (all * 5 / 9, (all - 2 * 6) / 3);
    for i in 0..9 {
        let is_it = i == l.place as i32;
        let b = panel.plate(SIDE + i % 3 * (cw + 6), HEAD + i / 3 * (ch + 6), cw, ch, if is_it { accent() } else { t.line }, 10).press(t.card, key(Key::Place, i as usize));
        b.plate(0, 0, 26, 8, if is_it { INK } else { t.quiet }, PILL).center().unflag(LV_OBJ_FLAG_CLICKABLE);
    }
    let (x, y) = if is_wide { (SIDE + 3 * cw + 50, HEAD) } else { (SIDE, HEAD + all + 2 * GAP) };
    for (i, name) in [c"Small", c"Medium", c"Large"].into_iter().enumerate() {
        let is_it = i == l.size as usize;
        let b = panel.plate(x + i as i32 * (140 + GAP), y, 140, TILE_H, if is_it { accent() } else { t.line }, 14).press(t.card, key(Key::Size, i));
        b.text(name, bold(20), if is_it { INK } else { t.ink }).center();
    }
}
/// Over the clock while a phone may send something: where it goes to.
fn draw_share(w: i32, h: i32) {
    let is_open = unsafe { foil_share_is_open() };
    let t = theme();
    if !is_open {
        if IS_REFUSED.replace(false) {
            let b = Obj::root().plate(0, 0, 420, 76, t.card, CARD).align(LV_ALIGN_TOP_MID, 0, h / 2 - 38);
            with_icon(b, fixed!(foil_icon_net), c"Connect to Wi-Fi first", ALERT);
        }
        return;
    }
    let to = unsafe { CStr::from_ptr(foil_share_address()) };
    let has_code = !to.is_empty();
    let (cw, ch) = ((w - 40).min(620), if has_code { 250.min(h - 24) } else { 150 });
    let b = Obj::root().plate((w - cw) / 2, (h - ch) / 2, cw, ch, t.card, CARD).outline(t.line, 2).flag(LV_OBJ_FLAG_CLICKABLE);
    let mut x = 26;
    if has_code {
        let side = ch - 40;
        let code = Obj(unsafe { ui_code(b.0, to.as_ptr(), side) }).pos(20, 20);
        code.unflag(LV_OBJ_FLAG_CLICKABLE);
        x = side + 44;
    }
    let room = cw - x - 20;
    let wrapped = |l: Obj, y: i32| unsafe { lv_obj_set_width(l.pos(x, y).0, room) };
    wrapped(b.text(if has_code { c"Point the phone's camera here" } else { c"Pick a photo or GIF" }, bold(22), t.ink), 26);
    if has_code {
        wrapped(b.own_text(to.as_ptr(), bold(20), accent()), 86);
    }
    let count = unsafe { foil_share_count() };
    let words = if count > 0 { Text::<64>::new().form(word(c"%s arrived"), Text::<8>::new().num(count, 1).bytes()) } else { Text::new().add(word(c"Same Wi-Fi as the tablet").to_bytes()) };
    wrapped(b.own_text(words.as_ptr(), plain(), if count > 0 { t.good } else { t.quiet }), if has_code { 120 } else { 64 });
    let keys = b.row(0);
    crate::parts::pill(keys, Some(fixed!(foil_icon_check)), c"Close", crate::parts::Look::Raised, key(Key::Share, 0));
    keys.align(LV_ALIGN_BOTTOM_RIGHT, -20, -18);
}

/* ---------------------------------------------------------------- the time in words */

const HOURS: [&str; 12] = ["열두", "한", "두", "세", "네", "다섯", "여섯", "일곱", "여덟", "아홉", "열", "열한"];
const DIGITS: [&str; 10] = ["", "일", "이", "삼", "사", "오", "육", "칠", "팔", "구"];
const NAMES: [&str; 20] = ["twelve", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten", "eleven", "twelve", "thirteen", "fourteen",
    "fifteen", "sixteen", "seventeen", "eighteen", "nineteen"];
const TENS: [&str; 6] = ["", "", "twenty", "thirty", "forty", "fifty"];
/// The time as it is said: which part of the day, the hour, the minute.
fn spoken(now: &ui_moment_t) -> [Text<48>; 3] {
    let (hour, minute) = (now.hour as usize % 24, now.minute as usize % 60);
    let new = Text::<48>::new;
    if unsafe { foil_settings.lang } != 0 {
        let minutes = match minute {
            0 => new().add(b"o'clock"),
            1..=9 => new().add(b"oh ").add(NAMES[minute].as_bytes()),
            10..=19 => new().add(NAMES[minute].as_bytes()),
            _ if minute % 10 == 0 => new().add(TENS[minute / 10].as_bytes()),
            _ => new().add(TENS[minute / 10].as_bytes()).add(b"-").add(NAMES[minute % 10].as_bytes()),
        };
        let part = ["at night", "in the morning", "in the afternoon", "in the evening"][match hour { 0..=5 => 0, 6..=11 => 1, 12..=17 => 2, _ => 3 }];
        return [new().add(NAMES[hour % 12].as_bytes()), minutes, new().add(part.as_bytes())];
    }
    let tens = if minute / 10 > 1 { DIGITS[minute / 10] } else { "" };
    let minutes = if minute == 0 { new().add("정각".as_bytes()) } else {
        new().add(tens.as_bytes()).add(if minute >= 10 { "십".as_bytes() } else { b"" }).add(DIGITS[minute % 10].as_bytes()).add(" 분".as_bytes())
    };
    let part = match hour { 0..=5 => "새벽", 6..=11 => "아침", 12..=17 => "낮", 18..=20 => "저녁", _ => "밤" };
    [new().add(HOURS[hour % 12].as_bytes()).add(" 시".as_bytes()), minutes, new().add(part.as_bytes())]
}
