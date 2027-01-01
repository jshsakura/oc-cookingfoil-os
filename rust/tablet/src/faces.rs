//! Widgets that tell the time and the day, each in a way of its own. All of them fill whatever size they
//! are drawn to.

use core::ffi::{c_char, CStr};

use crate::c::*;
use crate::dash::Kind;
use crate::frame::clock_words;
use crate::home::Do;
use crate::lv::*;
use crate::paper::{day_number, Paper};
use crate::text::Text;

/// Sizes letters come in here: few, because each keeps its own drawn letters.
const SIZES: [i32; 11] = [160, 130, 104, 82, 64, 50, 40, 32, 26, 22, 18];
/// The largest letters in which these words fit.
pub fn fit(words: *const c_char, w: i32, h: i32) -> i32 {
    let at_50 = unsafe { ui_text_width(words, bold(50)) };
    SIZES.into_iter().find(|&s| s * 5 / 4 <= h && at_50 * s / 50 <= w).unwrap_or(18)
}
/// The largest of them that is no more than this, or the smallest.
pub fn near(size: i32) -> i32 {
    SIZES.into_iter().find(|&s| s <= size).unwrap_or(18)
}
/// Words as large as fit in (w, h), their middle at (x, y) from the middle of `b`.
pub fn big(b: Obj, words: *const c_char, ink: u32, (x, y): (i32, i32), (w, h): (i32, i32)) -> Obj {
    b.text_at(words, bold(fit(words, w, h)), ink).align(LV_ALIGN_CENTER, x, y)
}
/// Something large with a line under it, in the middle of whatever room there is.
pub fn told(b: Obj, w: i32, h: i32, words: *const c_char, under: &CStr, ink: u32, quiet: u32) {
    big(b, words, ink, (0, -14), (w - 32, h - 50));
    b.text(under, plain(), quiet).align(LV_ALIGN_BOTTOM_MID, 0, -14);
}

pub fn flip(b: Obj, w: i32, h: i32) -> Action {
    let (t, now) = (theme(), moment());
    let (card, tall) = ((w - 36) / 2, h - 28);
    // One size for both, whatever they say.
    let size = fit(c"00".as_ptr(), card - 4, tall);
    for (i, v) in [now.hour, now.minute].into_iter().enumerate() {
        let c = b.plate(14 + i as i32 * (card + 8), 14, card, tall, t.paper, 18);
        let words = if now.set { Text::<8>::new().num(v as i32, 2) } else { Text::new().add(b"--") };
        c.text_at(words.as_ptr(), bold(size), t.ink).center();
        c.plate(0, tall / 2 - 1, card, 3, t.card, 0);
    }
    go(S_CLOCK)
}

pub fn ring(b: Obj, w: i32, h: i32) -> Action {
    let (t, now) = (theme(), moment());
    let side = w.min(h) - 20;
    let r = side as f32 / 2.0 - side as f32 * 0.04 - 1.0;
    if let Some((o, px)) = sheet(b, side, side) {
        let mut p = Paper { px, w: side as usize, h: side as usize };
        p.fill(t.card);
        let mid = (side as f32 / 2.0, side as f32 / 2.0);
        p.ring(mid, r, side as f32 * 0.06, 1.0, t.line);
        p.ring(mid, r, side as f32 * 0.06, (unsafe { ui_second() } + 1) as f32 / 60.0, accent());
        o.center();
    }
    big(b, clock_words(&now).as_ptr(), t.ink, (0, 0), (side * 72 / 100, side / 2));
    go(S_CLOCK)
}

/// Every digit as its bits, from the top 8, 4, 2 and 1.
pub fn binary(b: Obj, w: i32, h: i32) -> Action {
    let (t, now, second) = (theme(), moment(), unsafe { ui_second() } as u8);
    let digits = [now.hour / 10, now.hour % 10, now.minute / 10, now.minute % 10, second / 10, second % 10];
    let n = if w >= h * 5 / 4 { 6 } else { 4 };
    let cell = ((w - 28) / n).min((h - 28) / 4);
    let (pw, ph) = (cell * n, cell * 4);
    if let Some((o, px)) = sheet(b, pw, ph) {
        let mut p = Paper { px, w: pw as usize, h: ph as usize };
        p.fill(t.card);
        for (i, d) in (0..n).zip(digits) {
            for row in 0..4 {
                let is_on = d >> (3 - row) & 1 == 1;
                let at = |v: i32| (v * cell + cell / 2) as f32;
                p.disc(at(i), at(row), cell as f32 * 0.36, if !is_on { t.line } else if i > 3 { t.quiet } else { accent() });
            }
        }
        o.center();
    }
    go(S_CLOCK)
}

const WEEK: [&CStr; 7] = [c"Sun", c"Mon", c"Tue", c"Wed", c"Thu", c"Fri", c"Sat"];

pub fn date(b: Obj, w: i32, h: i32) -> Action {
    let (t, now) = (theme(), moment());
    let day = Text::<8>::new().num(now.day as i32, 1);
    let month = Text::<16>::new().num(unsafe { ui_year() }, 1).add(b".").num(now.month as i32, 2);
    let (name, ink) = (WEEK[now.weekday as usize % 7], if now.weekday == 0 { ALERT } else { t.ink });
    if h < 130 {
        big(b, day.as_ptr(), ink, (if w > 200 { -w / 4 } else { 0 }, 0), (w / 2, h - 16));
        if w > 200 {
            b.text(name, bold(26), ink).align(LV_ALIGN_CENTER, w / 5, -16);
            b.text_at(month.as_ptr(), plain(), t.quiet).align(LV_ALIGN_CENTER, w / 5, 18);
        }
    } else {
        b.text(name, bold(22), ink).align(LV_ALIGN_TOP_MID, 0, 14);
        big(b, day.as_ptr(), ink, (0, 0), (w - 30, h - 72));
        b.text_at(month.as_ptr(), plain(), t.quiet).align(LV_ALIGN_BOTTOM_MID, 0, -12);
    }
    Do::Open.action(Kind::Days as i32)
}

/// The day of the month `off` days from today.
fn day_from(now: &ui_moment_t, off: i32) -> i32 {
    let year = unsafe { ui_year() };
    let first = |m: i32| if m < 1 { day_number(year - 1, 12, 1) } else if m > 12 { day_number(year + 1, 1, 1) } else { day_number(year, m, 1) };
    let (month, day) = (now.month as i32, now.day as i32 + off);
    let long = first(month + 1) - first(month);
    if day < 1 { day + first(month) - first(month - 1) } else if day > long { day - long } else { day }
}

pub fn week(b: Obj, w: i32, h: i32) -> Action {
    let (t, now) = (theme(), moment());
    let cell = (w - 20) / 7;
    let ring = (cell - 4).min(h - 60).min(64);
    for (i, name) in (0..7).zip(WEEK) {
        let x = 10 + i * cell + cell / 2 - w / 2;
        let is_today = i == now.weekday as i32;
        b.text(name, bold(16), if i == 0 { ALERT } else { t.quiet }).align(LV_ALIGN_CENTER, x, -ring / 2 - 4);
        let dot = b.plate(0, 0, ring, ring, if is_today { accent() } else { t.card }, PILL).align(LV_ALIGN_CENTER, x, 14);
        let ink = if is_today { INK } else if i < now.weekday as i32 { t.quiet } else { t.ink };
        big(dot, Text::<8>::new().num(day_from(&now, i - now.weekday as i32), 1).as_ptr(), ink, (0, 0), (ring - 8, ring - 6));
    }
    Do::Open.action(Kind::Days as i32)
}

/// The day as 24 bars, those that are over lit.
pub fn hours(b: Obj, w: i32, h: i32) -> Action {
    let (t, now) = (theme(), moment());
    let minute = now.hour as i32 * 60 + now.minute as i32;
    let percent = Text::<8>::new().num(minute * 100 / 1440, 1).add(b"%");
    b.text(c"Today", plain(), t.quiet).pos(20, 12);
    b.text_at(percent.as_ptr(), bold(22), t.ink).align(LV_ALIGN_TOP_RIGHT, -20, 11);
    let (pw, ph) = (w - 40, h - 62);
    let Some((o, px)) = sheet(b, pw, ph) else { return go(S_CLOCK) };
    let mut p = Paper { px, w: pw as usize, h: ph as usize };
    p.fill(t.card);
    let step = pw as f32 / 24.0;
    let wide = step * 0.62;
    for i in 0..24 {
        let x = (i as f32 + 0.5) * step;
        // The waking hours stand higher.
        let tall = (ph as f32 - wide) * if (8..22).contains(&i) { 1.0 } else { 0.55 };
        let (foot, top) = (ph as f32 - wide / 2.0, ph as f32 - wide / 2.0 - tall);
        p.line((x, top), (x, foot), wide, if i * 60 + 60 <= minute { accent() } else { t.line });
        if i == now.hour as i32 {
            p.line((x, foot - tall * now.minute as f32 / 60.0), (x, foot), wide, accent());
        }
    }
    o.align(LV_ALIGN_BOTTOM_MID, 0, -14);
    go(S_CLOCK)
}

pub fn weekend(b: Obj, w: i32, h: i32) -> Action {
    let (t, now) = (theme(), moment());
    let left = 6 - now.weekday as i32;
    if left == 0 || left == 6 {
        told(b, w, h, word(c"Weekend").as_ptr(), c"A day to rest", t.ink, t.quiet);
    } else {
        told(b, w, h, Text::<8>::new().add(b"D-").num(left, 1).as_ptr(), c"Until the weekend", t.ink, t.quiet);
    }
    Do::Open.action(Kind::Days as i32)
}
