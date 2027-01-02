//! What the tablet shows while nobody uses it: a clock put together from parts. What lies behind it, the clock itself,
//! its typeface and colours, where it stands, what is told with it and what stands beside it are picked each by itself;
//! twelve are ready made to begin with.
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
use crate::panels;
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
enum Back { Plain, Moving(Kind, Option<(f32, Sky)>), Photo, Gif, /** An instrument as large as the glass, with a place of its own for the clock. */ Panel(u8) }
/// Each with the two colours it is known by; a plain one is made of them.
const BACKS: [(Back, &CStr, u32, u32); 21] = [
    (Back::Plain, c"Black", 0x000000, 0x000000), (Back::Plain, c"Dusk", 0x2a1b52, 0xf0785a), (Back::Plain, c"Sea", 0x08304f, 0x35a5bd),
    (Back::Plain, c"Forest", 0x0c2a22, 0x4f8f63), (Back::Plain, c"Lavender", 0x35285e, 0xa58adb), (Back::Plain, c"Strawberry", 0xffcfdb, 0xff86a8),
    (Back::Plain, c"Morning", 0xfff1d0, 0xffc06e),
    (Back::Moving(Kind::Scene, None), c"Scenery", 0x4a9fe8, 0x5b9a6d), (Back::Moving(Kind::Scene, Some((21.0, Sky::Rain))), c"Rainy night", 0x232c44, 0x46536c),
    (Back::Moving(Kind::Scene, Some((10.0, Sky::Snow))), c"Snowy day", 0x9fb0c4, 0xe8eef4), (Back::Moving(Kind::Planets, None), c"Planets", 0x05060f, 0x1c2350),
    (Back::Moving(Kind::Fish, None), c"Aquarium", 0x3fb6cf, 0x0a3a5e), (Back::Moving(Kind::Stars, None), c"Starry", 0x12121c, 0x2b2b44),
    (Back::Photo, c"Photos", 0x6a5a4a, 0xc9a77f), (Back::Gif, c"GIF", 0x7a3fd0, 0xff6fae),
    (Back::Panel(panels::GAUGES), c"Gauges", 0x14151c, 0x050507), (Back::Panel(panels::ORBS), c"Orb radar", 0x74975f, 0x4f6f45), (Back::Panel(panels::PILOT), c"Cockpit", 0x3f86cf, 0x6b4522),
    (Back::Panel(panels::TAPE), c"Cassette", 0x4a4b57, 0x2a2b34), (Back::Panel(panels::CELLS), c"Honeycomb", 0x3a1806, 0xe8600a), (Back::Panel(panels::SONAR), c"Sonar", 0x07304a, 0x127a72),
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
const MADE: [(&CStr, Look); 12] = [
    (c"Large digits", look(0, 0, 0, 0, 1, 4, DATE | AIR, 0)), (c"Two hands", look(0, 3, 0, 0, 1, 4, DATE | AIR | SECONDS, 0)),
    (c"Gauges", look(15, 0, 0, 1, 2, 4, DATE | AIR, 0)), (c"Flip clock", look(0, 2, 0, 1, 1, 4, DATE | AIR, 0)),
    (c"Orb radar", look(16, 0, 0, 1, 1, 6, DATE, 0)), (c"Cockpit", look(17, 0, 0, 1, 2, 4, DATE, 0)),
    (c"Cassette", look(18, 0, 0, 11, 2, 4, DATE, 0)), (c"Honeycomb", look(19, 0, 0, 2, 2, 4, DATE, 0)),
    (c"Sonar", look(20, 0, 0, 1, 1, 4, DATE, 0)), (c"Scenery", look(7, 0, 0, 1, 1, 1, DATE | AIR, 0)),
    (c"Aquarium", look(11, 0, 0, 1, 1, 1, DATE | AIR, 0)), (c"Moni", look(0, 0, 0, 0, 2, 4, DATE | AIR, 1)),
];
/// Which of those the one before 0.2.22 is nearest to, by its number.
const ONCE: [u8; 12] = [0, 11, 3, 1, 9, 0, 9, 9, 10, 11, 0, 9];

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
        foil_settings.look = [1, l.back, l.face, l.font, l.ink, l.size, l.place, l.shows, l.side, foil_settings.look[9]];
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
    Inks { hour, minute, quiet: if is_dark { 0x3a3a44 } else if BACKS[l.back as usize].0 == Back::Plain { 0xb9b8b2 } else { PALE } }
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
        foil_big_free(UNDER.replace(NO_UNDER).px.cast());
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
    // With the whole glass to itself it leaves air round it; a tile, an instrument and what stands beside a picture
    // have little room as it is.
    let is_tight = w < 420 || l.side != 0 || matches!(BACKS[l.back as usize].0, Back::Panel(_));
    let share = |tight: [i32; 3], free: [i32; 3]| if is_tight { tight } else { free }[l.size as usize];
    let (across, down) = (l.place as i32 % 3, l.place as i32 / 3);
    let (hour, minute) = told();
    if matches!(face, Face::Dial | Face::Ring) && w * 10 > h * 13 {
        return beside(b, l, (x0, y0, w, h), inks);
    }

    // It is read from across the room.
    let small = if w < 260 { 6 } else if w < 420 { 26 } else { share([28, 34, 38], [24, 28, 34]) };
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

    let (most_w, most_h) = (w * share([52, 76, 100], if w > h { [34, 48, 68] } else { [54, 74, 94] }) / 100, (h - below) * share([44, 70, 100], [36, 50, 70]) / 100);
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
            let gap = (most_w / 40).clamp(4, 18);
            let one = ((most_w - gap) / 2).min(most_h * 9 / 10);
            (tw, th) = (2 * one + gap, one * 10 / 9);
            top = top_of(th);
            let size = size_for(l.font, c"00".as_ptr(), one * 80 / 100, th * 66 / 100);
            for (i, (words, ink)) in (0..).zip([(hour, inks.hour), (minute, inks.minute)]) {
                let c = b.plate(left_of(tw) + i * (one + gap), top, one, th, 0x1a1a1f, one / 10);
                // The upper leaf has more light on it.
                c.plate(0, 0, one, th / 2, 0x222229, one / 10);
                c.plate(0, th / 4, one, th / 4, 0x222229, 0);
                let wide = unsafe { ui_text_width(words.as_ptr(), ui_face_font(l.font as i32, size).cast()) };
                // Dark digits would not be seen on it.
                let ink = if inks.quiet == 0x3a3a44 { PALE } else { ink };
                digits(c, words.as_ptr(), l.font, size, ink, ((one - wide) / 2, (th - tall_of(l.font, size)) / 2));
                c.plate(0, th / 2 - th / 160, one, (th / 80).max(1), 0x060608, 0);
                let (pin, long) = ((one / 26).max(2), th / 7);
                for x in [0, one - pin] {
                    c.plate(x, (th - long) / 2, pin, long, 0x060608, 0);
                }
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
            if square == tw {
                under_shape(b, face, l.font, (x, top, square), inks);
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

/// What LVGL draws of a round clock: the disc and the figures of a dial, or the time within a ring.
fn under_shape(b: Obj, face: Face, font: u8, (x, y, side): (i32, i32, i32), inks: Inks) {
    if face == Face::Ring {
        let (hour, minute) = told();
        let all = Text::<16>::new().add(hour.bytes()).add(b":").add(minute.bytes());
        let size = size_for(font, all.as_ptr(), side * 64 / 100, side * 40 / 100);
        let f = unsafe { ui_face_font(font as i32, size) }.cast::<c_void>();
        let mut at = (x + (side - unsafe { ui_text_width(all.as_ptr(), f.cast()) }) / 2, y + (side - tall_of(font, size)) / 2);
        for (words, ink) in [(hour.as_ptr(), inks.hour), (c":".as_ptr(), inks.quiet), (minute.as_ptr(), inks.minute)] {
            at.0 += digits(b, words, font, size, ink, at);
        }
        return;
    }
    if face != Face::Dial {
        return;
    }
    let is_light = inks.quiet == 0x3a3a44;
    b.plate(x, y, side, side, if is_light { 0xfbfaf6 } else { 0x16161b }, PILL).outline(if is_light { 0xe4e1d8 } else { 0x2d2d35 }, (side / 130).max(2));
    let (size, far) = (side / 11 / 2 * 2, side as f32 * 0.375);
    for i in 1..=12 {
        let turn = i as f32 * 30.0;
        let words = Text::<8>::new().num(i, 1);
        let (cx, cy) = (far * crate::vinyl::sin(turn), -far * crate::vinyl::cos(turn));
        // Their middle, not the middle of the line they stand in.
        let l = b.own_text(words.as_ptr(), bold(size), inks.hour);
        let wide = unsafe { ui_text_width(words.as_ptr(), bold(size)) };
        let (mut top, mut tall) = (0, 0);
        unsafe { ui_digit_box(bold(size).cast(), &mut top, &mut tall) };
        l.pos(x + side / 2 + cx as i32 - wide / 2, y + side / 2 + cy as i32 - top - tall / 2);
    }
}
/// A round clock on a glass that lies: what is told stands at its side and not under it.
fn beside(b: Obj, l: Look, (x0, y0, w, h): (i32, i32, i32, i32), inks: Inks) -> Option<Shape> {
    let (face, now) = (FACES[l.face as usize].0, moment());
    let side = (h * if w < 420 { [62, 82, 100] } else { [50, 64, 82] }[l.size as usize] / 100).min(w * 58 / 100);
    let big = (side / 9).clamp(28, 60) / 2 * 2;
    let small = big * 6 / 10 / 2 * 2;
    let column = b.plate(0, 0, 10, 10, 0, 0).opacity(0);
    let (mut y, mut wide) = (0, 0);
    let mut put = |o: Obj, step: i32| {
        o.pos(0, y);
        unsafe { lv_obj_update_layout(o.0) };
        wide = wide.max(unsafe { lv_obj_get_width(o.0) });
        y += step;
    };
    if l.shows & DATE != 0 {
        if now.set {
            let (date, day) = widgets::day_parts(&now);
            put(column.own_text(day.as_ptr(), bold(small), inks.minute), small * 14 / 10);
            put(column.own_text(date.as_ptr(), bold(big), inks.hour), big * 15 / 10);
        } else {
            put(column.own_text(word(c"Set once connected").as_ptr(), bold(small), inks.quiet), small * 15 / 10);
        }
    }
    if let Some(air) = airs::now().filter(|_| l.shows & AIR != 0) {
        let row = column.row(10);
        row.picture(Fixed(unsafe { ui_sky(air.sky as i32, true) }.cast()));
        row.text_at(airs::degrees(air.temp).as_ptr(), bold(small), inks.hour);
        row.text_at(Text::<32>::new().add(airs::degrees(air.low).bytes()).add(b" / ").add(airs::degrees(air.high).bytes()).as_ptr(), bold(small * 3 / 4), inks.quiet);
        put(row, small * 15 / 10);
    }
    if l.shows & CELL != 0 {
        let mut charging = false;
        let cell = unsafe { ui_battery_now(&mut charging) };
        let row = column.row(10);
        row.icon(if charging || cell < 0 { fixed!(foil_icon_bolt) } else { fixed!(foil_icon_power) }, inks.quiet);
        if cell >= 0 {
            row.text_at(Text::<8>::new().num(cell, 1).add(b"%").as_ptr(), bold(small * 3 / 4), inks.quiet);
        }
        put(row, small * 15 / 10);
    }
    let gap = if wide > 0 { side / 8 } else { 0 };
    let x = x0 + (w - side - gap - wide).max(0) * (l.place as i32 % 3) / 2;
    let top = y0 + (h - side) * (l.place as i32 / 3) / 2;
    column.pos(x + side + gap, top + (side - y) / 2);
    unsafe { lv_obj_set_size(column.0, wide.max(1), y.max(1)) };
    under_shape(b, face, l.font, (x, top, side), inks);
    Some(Shape { face, at: (x as f32, top as f32, side as f32, side as f32) })
}

/// The figures of the two gauges, the hour in the one and the minute in the other, and under them what is told.
fn gauge_words(b: Obj, l: Look, (w, h): (i32, i32), inks: Inks) {
    let now = moment();
    let (hour, minute) = told();
    let middle = |words: *const c_char, f: *const c_void, ink: u32, (x, y): (f32, f32)| {
        let (mut top, mut tall) = (0, 0);
        unsafe { ui_digit_box(f.cast(), &mut top, &mut tall) };
        b.own_text(words, f, ink).pos(x as i32 - unsafe { ui_text_width(words, f) } / 2, y as i32 - top - tall / 2);
    };
    for (n, (x, y, r)) in panels::gauges_at(w as f32, h as f32).into_iter().enumerate() {
        let small = (r * 0.115) as i32 / 2 * 2;
        let (count, step) = if n == 0 { (12, 1) } else { (6, 10) };
        for i in (0..=count).filter(|_| small >= 14) {
            let turn = panels::gauge_turn(i as f32 / count as f32);
            let ink = if i * 6 >= count * 5 { 0xff6a5e } else { 0xd6d7dc };
            middle(Text::<8>::new().num(i * step, 1).as_ptr(), bold(small), ink, (x + r * 0.755 * crate::vinyl::sin(turn), y - r * 0.755 * crate::vinyl::cos(turn)));
        }
        let words = if n == 0 { &hour } else { &minute };
        let most = r * [0.50, 0.62, 0.76][l.size as usize];
        let size = size_for(l.font, c"00".as_ptr(), most as i32, most as i32);
        let f = unsafe { ui_face_font(l.font as i32, size) }.cast::<c_void>();
        middle(words.as_ptr(), f, if n == 0 { inks.hour } else { inks.minute }, (x, y - r * 0.04));
        // What the first tells is the day, the second the weather.
        let under = (r * 0.105).max(12.0) as i32 / 2 * 2;
        if small < 14 {
            continue;
        }
        if n == 0 && l.shows & DATE != 0 && now.set {
            let (date, day) = widgets::day_parts(&now);
            middle(date.as_ptr(), bold(under), inks.hour, (x, y + r * 0.70));
            middle(day.as_ptr(), bold(under * 8 / 10), inks.quiet, (x, y + r * 0.84));
        }
        if let Some(air) = airs::now().filter(|_| n == 1 && l.shows & AIR != 0) {
            let row = b.row(8);
            row.picture(Fixed(unsafe { ui_sky(air.sky as i32, true) }.cast()));
            row.text_at(airs::degrees(air.temp).as_ptr(), bold(under), inks.hour);
            unsafe { lv_obj_update_layout(row.0) };
            row.pos(x as i32 - unsafe { lv_obj_get_width(row.0) } / 2, (y + r * 0.70) as i32 - unsafe { lv_obj_get_height(row.0) } / 2);
        }
        if let Some(half) = half_day().filter(|_| n == 0) {
            middle(half.as_ptr(), bold(under * 8 / 10), inks.quiet, (x, y - r * 0.42));
        }
    }
}

/// All that is written, drawn beside the glass and kept with its shade.
fn draw_over(on: &mut On) {
    unsafe { foil_big_free(on.over.cast()) };
    (on.over, on.stamp) = (core::ptr::null_mut(), stamp(on.look));
    let (l, w, h) = (on.look, on.w, on.h);
    let Some(dots) = written(l, (w, h), if on.is_choosing { 22 } else { 40 }) else { return };
    let over = Over { dots, w: w as usize, h: h as usize };
    on.part = over.bounds();
    on.over = over.dots.as_mut_ptr();
}
/// It is the caller's then to give back.
fn written(l: Look, (w, h): (i32, i32), m: i32) -> Option<&'static mut [u32]> {
    let b = Obj::root().plate(-4000, 0, w, h, 0, 0).opacity(0);
    let inks = inks(l);
    let mut room = (m, m, w - 2 * m, h - 2 * m);
    if let Back::Panel(kind) = BACKS[l.back as usize].0 {
        room = panels::room(kind, w, h);
    }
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
    let shape = if BACKS[l.back as usize].0 == Back::Panel(panels::GAUGES) { gauge_words(b, l, (w, h), inks); None } else { write(b, l, room, inks) };
    let dots = unsafe { ui_look(b.0, w, h) };
    unsafe { lv_obj_delete(b.0) };
    crate::home::forget_players();
    if dots.is_null() {
        return None;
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
    if matches!(BACKS[l.back as usize].0,Back::Photo) {
        let val=unsafe {foil_settings.look[9]};
        let signed=|n:u8| if n>3 {n as i32-8}else{n as i32};
        let (x,y,bw,bh)=over.bounds();
        if bw>0 && bh>0 && val!=0 {
            let dx=(signed(val&7)*w/20).clamp(-(x as i32),w-(x+bw) as i32);
            let dy=(signed((val>>3)&7)*h/20).clamp(-(y as i32),h-(y+bh) as i32);
            let shift=dy*w+dx;
            let n=over.dots.len();
            if shift>0 {
                let k=shift as usize;
                over.dots.copy_within(..n-k,k); over.dots[..k].fill(0);
            } else if shift<0 {
                let k=(-shift) as usize;
                over.dots.copy_within(k..,0); over.dots[n-k..].fill(0);
            }
            for dot in over.dots.iter_mut(){
                *dot=(*dot&65535)|(((*dot>>16)*(5-(val>>6) as u32)/5)<<16);
            }
        }
    }
    if has_shade(l) {
        over.shade();
    }
    Some(over.dots)
}
/// Under words on a picture lies a shade; on one colour they need none, nor dark ones anywhere.
fn has_shade(l: Look) -> bool {
    !matches!(BACKS[l.back as usize].0, Back::Plain | Back::Panel(panels::GAUGES | panels::PILOT)) && inks(l).quiet != 0x3a3a44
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
        // Deleted, or another is on its way, which may come to lie where this one lay.
        let was_there = f.gif.take().is_some();
        unsafe { foil_big_free(f.sheet.cast()) };
        FILM.set(Film { data: core::ptr::null(), sheet: core::ptr::null_mut(), ..f });
        return was_there;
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
    tank: Option<toys::Swum>,
    panel: Option<(u8, &'a [u16], panels::Now)>,
    /// The corner of the glass, or null where LVGL shows the picture.
    glass: *mut u16,
    over: Option<(Over<'a>, (usize, usize, usize, usize), bool)>,
}
use crate::tank::{Marks, STRIP};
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
        if let Some(tank) = &r.tank {
            tank.lay(&mut p, y);
        }
        if let Some((kind, under, now)) = &r.panel {
            panels::draw(*kind, &mut p, y, r.h, under, now);
        }
        for (from, end) in r.tank.map_or(Marks::ALL, |t| t.marks).runs(y, r.w) {
            if let Some((over, (l, t, w, h), is_shaded)) = &r.over {
                let (a, b) = ((*l).max(from), (l + w).min(end));
                if a < b {
                    over.lay(&mut p, y, (a, *t, b - a, *h), *is_shaded);
                }
            }
            if !r.glass.is_null() {
                unsafe { toys::onto_glass(r.glass, p.px, r.w, y, (from, end)) };
            }
        }
    }
}

/// What never moves of an instrument: drawn once, and kept while it is asked for in the same size.
#[derive(Clone, Copy)]
struct Under {
    px: *mut u16,
    kind: u8,
    w: usize,
    h: usize,
}
const NO_UNDER: Under = Under { px: core::ptr::null_mut(), kind: 0, w: 0, h: 0 };
static UNDER: Kept<Under> = Kept::new(NO_UNDER);
fn under(kind: u8, w: usize, h: usize) -> Option<&'static [u16]> {
    let was = UNDER.get();
    if was.px.is_null() || (was.kind, was.w, was.h) != (kind, w, h) {
        unsafe { foil_big_free(was.px.cast()) };
        let px: *mut u16 = unsafe { foil_big_alloc(w * h * 2) }.cast();
        UNDER.set(Under { px, kind, w, h });
        if px.is_null() {
            return None;
        }
        panels::bed(kind, &mut Paper { px: unsafe { core::slice::from_raw_parts_mut(px, w * h) }, w, h });
    }
    Some(unsafe { core::slice::from_raw_parts(UNDER.get().px, w * h) })
}
fn panel_now() -> panels::Now {
    /// The tick at which the second turned: between two of them its hand goes on.
    static TURNED: Kept<(u32, u32)> = Kept::new((99, 0));
    let (now, second, ms) = (moment(), second(), unsafe { lv_tick_get() });
    if TURNED.get().0 != second {
        TURNED.set((second, ms));
    }
    let mut charging = false;
    let cell = unsafe { ui_battery_now(&mut charging) };
    let part = ms.wrapping_sub(TURNED.get().1).min(999) as f32 / 1000.0;
    panels::Now { s: (ms % 3_600_000) as f32 / 1000.0, hour: now.hour as u32, minute: now.minute as u32, second: second as f32 + part, cell: if cell < 0 { 1.0 } else { cell as f32 / 100.0 }, accent: accent() }
}

/// One picture: what lies behind, and what is written over it. True when it is on the glass already.
/// `is_whole` when the sheet does not have the picture before with the same words on it.
fn compose(on: &On, dt: f32, is_live: bool, is_whole: bool) -> bool {
    if on.px.is_null() {
        return true;
    }
    let (w, h) = (on.w as usize, on.h as usize);
    let (back, _, head, foot) = BACKS[on.look.back as usize];
    let mut p = Paper { px: unsafe { core::slice::from_raw_parts_mut(on.px, w * h) }, w, h };
    let (mut film, mut tank, mut panel) = (None, None, None);
    match back {
        Back::Moving(Kind::Fish, _) => tank = toys::Swum::on(&mut p, dt, is_whole),
        Back::Plain => if head == foot { p.fill(head) } else { p.fade(head, foot) },
        Back::Moving(kind, as_if) => toys::scene(&mut p, kind, as_if, dt),
        Back::Panel(kind) => match under(kind, w, h) {
            Some(px) => panel = Some((kind, px, panel_now())),
            None => p.fade(head, foot),
        },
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
    let rows = Rows { next: core::sync::atomic::AtomicUsize::new(0), px: on.px, w, h, film, tank, panel, glass: if is_live { unsafe { port_glass_hold(0, 0) } } else { core::ptr::null_mut() }, over };
    unsafe {
        port_both(Some(lay_rows), (&raw const rows).cast_mut().cast());
        if !rows.glass.is_null() {
            port_glass_free(0, on.h);
        }
    }
    !rows.glass.is_null()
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
    compose(&on, 0.0, false, true);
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
    /// Behind a clock nothing has to be quick, but for the fish and what has hands: both cores draw them.
    const FRAME_MS: u32 = 66;
    const FISH_MS: u32 = 33;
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
    let is_whole = is_other;
    let gone = ms.wrapping_sub(on.at);
    match BACKS[on.look.back as usize].0 {
        Back::Plain => {}
        Back::Moving(Kind::Fish, _) => is_other |= gone >= FISH_MS,
        Back::Panel(_) => is_other |= gone >= FISH_MS,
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
        if !compose(&on, gone.min(200) as f32 / 1000.0, true, is_whole) {
            unsafe { lv_obj_invalidate(on.obj.0) };
        }
    }
    ON.set(on);
}

/* ---------------------------------------------------------------- putting it together */

#[derive(Clone, Copy, PartialEq)]
enum Tab { Made, Back, Face, Font, Ink, Place, Shows, Gifs, Album, Adjust }
const TABS: [(Tab, &CStr); 8] = [
    (Tab::Album, c"Photos"),
    (Tab::Made, c"Ready made"), (Tab::Back, c"Behind it"), (Tab::Face, c"Clock"), (Tab::Font, c"Typeface"), (Tab::Ink, c"Colour"), (Tab::Place, c"Place"), (Tab::Shows, c"Shown"),
];
static TAB: Kept<Tab> = Kept::new(Tab::Made);
/// What a key of the panel stands for; what of it is added.
const EACH: i32 = 64;
#[derive(Clone, Copy)]
enum Key { Tab, Made, Back, Face, Font, Ink, Place, Size, Shows, Side, Half, Gif, Share, Drop, Album }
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
    if is(Key::Drop) {
        if IS_ARMED.replace(!IS_ARMED.get()) {
            let at = gif_at();
            if at.is_some_and(|i| unsafe { foil_gif_drop(i) }) {
                pick_gif(at.unwrap_or(0).min(unsafe { foil_gif_count(false) } - 1));
                choose(l);
            }
        }
        return again();
    }
    IS_ARMED.set(false);
    if is(Key::Album) {
        if v==15 { TAB.set(Tab::Adjust);return again(); }
        if v>=16 {
            if v==27 { TAB.set(Tab::Album);return again(); }
            if v>=28 {
                #[cfg(target_arch="riscv32")]
                unsafe { ALBUM_ERROR.set(gallery_clock_set((gallery_album_options()&7)|((v as i32-21)<<3))<0); }
            } else {
                unsafe {
                    let old=foil_settings.look[9];
                    let step=|n:u8,up:bool| {
                        let a=if n>3 {n as i8-8} else {n as i8};
                        ((a+if up {1}else{-1}).clamp(-3,3) as u8)&7
                    };
                    foil_settings.look[9]=match v {
                        16..=17 => (old&!7)|step(old&7,v==17),
                        18..=19 => (old&!56)|(step((old>>3)&7,v==19)<<3),
                        20..=23 => (old&63)|((v-20)<<6),
                        _ => 0,
                    };
                }
                choose(l);
            }
            return again();
        }
        if v==12 { TAB.set(Tab::Place); return again(); }
        if v==13 { unsafe { foil_photo_next() }; return again(); }
        if v==14 {
            unsafe {
                for i in 0..foil_game_count {
                    let file = CStr::from_ptr((&raw const foil_games[i as usize].file).cast());
                    if file.to_bytes()==b"ImageViewer.foil" { return ui_play_game(i,false); }
                }
            }
            ALBUM_ERROR.set(true);
            return again();
        }
        #[cfg(target_arch="riscv32")]
        unsafe {
            let mode=gallery_album_options();
            let next=match v {
                0..=3 => (mode & !3) | v as i32,
                4 => mode ^ 4,
                5..=11 => (mode & 7) | ((v as i32-5)<<3),
                _ => mode,
            };
            ALBUM_ERROR.set(gallery_clock_set(next)<0);
        }
        return again();
    }
    if is(Key::Tab) {
        TAB.set(TABS.get(v as usize).map_or(Tab::Made, |t| t.0));
        if TAB.get()==Tab::Album {
            ALBUM_ERROR.set(false);
            if l.back!=13 { l.back=13; choose(l); }
        }
        unsafe { foil_share_close() };
        return again();
    }
    if is(Key::Made) {
        l = MADE.get(v as usize).map_or(l, |m| m.1);
    } else if is(Key::Back) {
        l.back = v;
        if v==13 && cfg!(target_arch="riscv32") { TAB.set(Tab::Album); }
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
/// The next press on the key deletes the GIF that is shown.
static IS_ARMED: Kept<bool> = Kept::new(false);
/// Which of them is behind the clock.
fn gif_at() -> Option<i32> {
    let now = unsafe { CStr::from_ptr((&raw const foil_settings.gif).cast()) };
    (0..unsafe { foil_gif_count(false) }).find(|&i| unsafe { CStr::from_ptr(foil_gif_name(i)) } == now)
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

static ALBUM_ERROR: Kept<bool> = Kept::new(false);
#[cfg(target_arch="riscv32")]
extern "C" {
    fn gallery_album_options() -> i32;
    fn gallery_clock_set(options: i32) -> i32;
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
        if which==Tab::Album && !cfg!(target_arch="riscv32") { continue; }
        let is_it = which == tab || (which == Tab::Back && tab == Tab::Gifs);
        let own = unsafe { ui_text_width(word(name).as_ptr(), bold(20)) } + 30;
        let k = strip.plate(x, 0, own, 48, if is_it { accent() } else { t.card }, 14).press(t.line, key(Key::Tab, i));
        k.text(name, bold(20), if is_it { INK } else { t.quiet }).center();
        if is_it {
            unsafe {
                lv_obj_update_layout(strip.0);
                lv_obj_scroll_to_x(strip.0, (x + own / 2 - room / 2).max(0), false);
            }
        }
        x += own + 2;
    }

    match tab {
        Tab::Adjust => {
            let value=unsafe {foil_settings.look[9]};
            #[cfg(target_arch="riscv32")]
            let mode=unsafe {gallery_album_options()} as usize;
            #[cfg(not(target_arch="riscv32"))]
            let mode=0usize;
            for (i,name) in [c"왼쪽",c"오른쪽",c"위로",c"아래로",c"100%",c"80%",c"60%",c"40%",c"위치 초기화",c"사진 설정",c"페이드",c"디졸브",c"확대 이동"].into_iter().enumerate(){
                let code=match i { 9=>27,10.. =>i+18,_=>16+i };
                let selected=match i {4..=7=>i-4==(value>>6) as usize,10.. =>i-3==mode>>3,_=>false};
                let b=tile(panel,i,wide,selected,key(Key::Album,code));
                b.own_line(name.as_ptr(),plain(),if selected {accent()}else{t.ink},0,0,wide-8).align(LV_ALIGN_CENTER,0,0);
            }
        }
        Tab::Album => {
            #[cfg(target_arch="riscv32")]
            let mode=unsafe { gallery_album_options() } as usize;
            #[cfg(not(target_arch="riscv32"))]
            let mode=0usize;
            let order=if mode&4!=0 { c"무작위" } else { c"이름순" };
            let folder=if ALBUM_ERROR.get() { c"SD 확인" } else { c"폴더 지정" };
            for (i,name) in [c"25초",c"5초",c"10초",c"60초",order,c"아래로",c"위로",c"중앙 펼침",
                             c"즉시 전환",c"오른쪽",c"왼쪽",c"효과 섞기",c"시계 위치",c"다음 사진",folder,c"세부 설정"].into_iter().enumerate() {
                let selected=match i { 0..=3=>i==mode&3,4=>mode&4!=0,5..=11=>i-5==mode>>3,_=>false };
                let b=tile(panel,i,wide,selected,key(Key::Album,i));
                b.own_line(name.as_ptr(),plain(),if selected { accent() } else { t.ink },0,0,wide-8).align(LV_ALIGN_CENTER,0,0);
            }
        }
        Tab::Made => draw_made(panel, w, l),
        Tab::Back => {
            // More than fit: they are pushed along, and the last is cut so that it is seen.
            let rows = 16 / columns();
            let strip = pushed(panel, w);
            let wide = wide - wide / 3 / columns();
            let tile = |_: Obj, i: usize, wide: i32, is_chosen: bool, action: Action| {
                let i = i as i32;
                let b = strip.plate(SIDE + i / rows * (wide + GAP), i % rows * (TILE_H + GAP), wide, TILE_H, t.line, 14).press(t.card, action);
                if is_chosen { b.outline(accent(), 3) } else { b }
            };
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
            let chosen = gif_at();
            if chosen.is_some() {
                let (name, color) = if IS_ARMED.get() { (c"Yes, delete", ALERT) } else { (c"Delete", t.ink) };
                with_icon(tile(panel, 1, wide, false, key(Key::Drop, 0)), fixed!(foil_icon_trash), name, color);
            }
            let first = 1 + chosen.is_some() as usize;
            for i in 0..unsafe { foil_gif_count(false) }.min(16 - first as i32) {
                let name = unsafe { CStr::from_ptr(foil_gif_name(i)) };
                let b = tile(panel, first + i as usize, wide, Some(i) == chosen, key(Key::Gif, i as usize));
                let shown = Text::<64>::new().add(name.to_bytes().rsplit_once_dot());
                let f = b.own_line(shown.as_ptr(), plain(), t.ink, 0, 0, wide - 12).align(LV_ALIGN_CENTER, 0, 0);
                unsafe { lv_obj_set_style_text_align(f.0, LV_TEXT_ALIGN_CENTER, 0) };
            }
        }
    }
    draw_share(w, y);
}
/// A part of the panel that is pushed along, as high as the tiles are.
fn pushed(panel: Obj, w: i32) -> Obj {
    let strip = panel.plate(0, HEAD, w, panel_tall() - HEAD, 0x15151a, 0).flag(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    unsafe {
        lv_obj_set_scroll_dir(strip.0, LV_DIR_HOR);
        lv_obj_set_style_pad_right(strip.0, SIDE, 0); // the last one stops short of the edge too
        lv_obj_set_scrollbar_mode(strip.0, LV_SCROLLBAR_MODE_OFF);
    }
    strip
}
/// The ready made ones as little glasses in one row, each with its name under it.
fn draw_made(panel: Obj, w: i32, l: Look) {
    const NAMED: i32 = 26;
    let t = theme();
    let strip = pushed(panel, w);
    let high = panel_tall() - HEAD - NAMED - 18;
    let (gw, gh) = screen_size();
    // As the glass stands, and so that one more is seen to begin at the edge.
    let own = high * gw / gh;
    let fit = ((w - SIDE) * 10 / (own + GAP) + 5) / 10;
    let wide = (w - SIDE) * 10 / (fit * 10 - 4) - GAP;
    let high = high.min(wide * gh / gw);
    for (i, (name, made)) in (0..).zip(MADE) {
        let is_it = made == l;
        let k = strip.plate(SIDE + i * (wide + GAP), 4, wide, high + NAMED + 6, 0x15151a, 14).press(0x15151a, key(Key::Made, i as usize));
        let glass = k.plate(0, 0, wide, high, 0x000000, 12).unflag(LV_OBJ_FLAG_CLICKABLE);
        little(glass, wide, high, made);
        glass.outline(if is_it { accent() } else { t.line }, if is_it { 3 } else { 2 });
        let words = k.line(name.as_ptr(), plain(), if is_it { t.ink } else { t.quiet }, 0, high + 6, wide);
        unsafe { lv_obj_set_style_text_align(words.0, LV_TEXT_ALIGN_CENTER, 0) };
        if is_it {
            unsafe {
                lv_obj_update_layout(strip.0);
                lv_obj_scroll_to_x(strip.0, (SIDE + i * (wide + GAP) + wide / 2 - w / 2).max(0), false);
            }
        }
    }
}
/// A look on a small glass, drawn as it is on the large one but for what would be too small to read.
fn little(b: Obj, w: i32, h: i32, l: Look) {
    let Some((o, px)) = sheet(b, w, h) else { return };
    o.pos(0, 0);
    let (tw, th) = (w as usize, h as usize);
    let mut p = Paper { px, w: tw, h: th };
    let (back, _, head, foot) = BACKS[l.back as usize];
    match back {
        Back::Moving(Kind::Fish, _) => crate::tank::Tank::bed(&mut p),
        Back::Moving(kind, as_if) => toys::scene(&mut p, kind, as_if, 0.0),
        Back::Panel(kind) => {
            let under: *mut u16 = unsafe { foil_big_alloc(tw * th * 2) }.cast();
            if !under.is_null() {
                let bed = unsafe { core::slice::from_raw_parts_mut(under, tw * th) };
                panels::bed(kind, &mut Paper { px: bed, w: tw, h: th });
                panels::draw(kind, &mut p, 0, th, bed, &panels::Now { s: 7.3, ..panel_now() });
                unsafe { foil_big_free(under.cast()) };
            }
        }
        _ => if head == foot { p.fill(head) } else { p.fade(head, foot) },
    }
    if let Some(dots) = written(Look { shows: 0, ..l }, (w, h), 7) {
        let over = Over { dots, w: tw, h: th };
        over.lay(&mut p, 0, over.bounds(), has_shade(l));
        unsafe { foil_big_free(over.dots.as_mut_ptr().cast()) };
    }
    p.round(11.0, 0x15151a);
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
