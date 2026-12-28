//! Widgets with what is the owner's: a value from an address of their own (core/own.h), their photos
//! (core/photo.h), and the day at a glance.

use core::ffi::CStr;

use crate::airs;
use crate::c::*;
use crate::dash::Kind;
use crate::faces::fit;
use crate::frame::clock_words;
use crate::home::{ground, Do};
use crate::lv::*;
use crate::news;
use crate::paper::Paper;
use crate::text::Text;
use crate::widgets::{date_words, key_room};

/// A place for something from the web that nothing was picked for.
pub fn is_unset(kind: Kind) -> bool {
    kind.own().is_some_and(|n| unsafe { foil_own_state(n) } == FOIL_OWN_UNSET)
}

pub fn stamp(n: i32) -> u32 {
    unsafe {
        foil_own_want(n);
        foil_own_seen() as u32
    }
}

/// The value as large as it fits, its name under it, and how it went before where there is room for that.
pub fn value(b: Obj, w: i32, h: i32, kind: Kind, n: i32) -> Action {
    let t = theme();
    let (state, name) = unsafe { (foil_own_state(n), CStr::from_ptr(foil_own_get(n, FOIL_OWN_NAME))) };
    let words = unsafe { CStr::from_ptr(foil_own_value(n)) };
    let opens = Do::Open.action(kind as i32);
    if state == FOIL_OWN_UNSET {
        b.icon(fixed!(foil_icon_globe), accent()).align(LV_ALIGN_CENTER, 0, -26);
        b.text(c"From the web", bold(20), t.ink).align(LV_ALIGN_CENTER, 0, 14);
        if w >= 170 {
            b.text(c"Tap to set up", plain(), t.quiet).align(LV_ALIGN_CENTER, 0, 42);
        }
        return opens;
    }
    let (told, ink) = match state {
        _ if !words.is_empty() && state != FOIL_OWN_NO_VALUE => ("", if state == FOIL_OWN_READY { t.ink } else { t.quiet }),
        FOIL_OWN_NO_VALUE => ("Pick a value", t.quiet),
        FOIL_OWN_REFUSED => ("Refused", ALERT),
        FOIL_OWN_AWAY => ("Not reachable", t.quiet),
        _ => ("...", t.quiet),
    };
    let mut past = [0f32; FOIL_OWN_PAST as usize];
    let count = unsafe { foil_own_past(n, past.as_mut_ptr(), past.len() as i32) } as usize;
    let under = if name.is_empty() { word(c"From the web") } else { name };
    let is_told = told.is_empty();
    // A number is one word, and short.
    if is_told && (words.count_bytes() > 14 || words.to_bytes().iter().any(|&c| c == b' ' || c == b'\n')) {
        story(b, w, h, words.to_bytes(), under, ink);
        return opens;
    }
    let has_line = count >= 3 && h >= 200;
    if has_line {
        line(b, w, h, &past[..count]);
    }
    // On a low card the key is beside the number, not above it.
    let is_low = h < 170;
    let wide = if is_low { w - 92 } else { w - 32 };
    let y = if has_line { -h / 5 } else if is_low { -8 } else { -12 };
    if is_told {
        // What it is counted in goes behind it where there is room, and under it where that would make it small.
        let unit = unsafe { CStr::from_ptr(foil_own_get(n, FOIL_OWN_UNIT)) };
        let all = Text::<100>::new().add(words.to_bytes()).add(unit.to_bytes());
        let room = if has_line { h / 2 } else { h - 60 };
        let (whole, alone) = (fit(all.as_ptr(), wide, room), fit(words.as_ptr(), wide, room));
        if whole >= 40 || whole == alone {
            b.own_text(all.as_ptr(), bold(whole), ink).align(LV_ALIGN_CENTER, 0, y);
        } else {
            let alone = fit(words.as_ptr(), wide, room - 26);
            b.own_text(words.as_ptr(), bold(alone), ink).align(LV_ALIGN_CENTER, 0, y - 12);
            b.own_text(Text::<20>::new().add(unit.to_bytes().trim_ascii()).as_ptr(), plain(), accent()).align(LV_ALIGN_CENTER, 0, y + alone * 5 / 8 + 4);
        }
    } else {
        let l = b.text(c"", bold(20), ink);
        l.words(match state {
            FOIL_OWN_NO_VALUE => word(c"Pick a value").as_ptr(),
            FOIL_OWN_REFUSED => word(c"The server refused").as_ptr(),
            FOIL_OWN_AWAY => word(c"Not reachable").as_ptr(),
            _ => c"...".as_ptr(),
        });
        l.align(LV_ALIGN_CENTER, 0, y);
    }
    let l = news::lines(b, under.as_ptr(), plain(), t.quiet, (0, 0), (unsafe { ui_text_width(under.as_ptr(), plain()) } + 2).min(w - 28), 1);
    l.align(if has_line { LV_ALIGN_TOP_MID } else { LV_ALIGN_BOTTOM_MID }, 0, if has_line { 14 } else { -14 });
    opens
}

/// LV_SIZE_CONTENT, a macro there: as high as what is in it.
const SIZE_CONTENT: i32 = ((1 << 29) - 1) | 1 << 29;

/// Words, as large as the card lets them be: what they are, the first part, and what belongs to it under that.
fn story(b: Obj, w: i32, h: i32, words: &[u8], name: &CStr, ink: u32) {
    let t = theme();
    news::lines(b, name.as_ptr(), plain(), accent(), (20 + key_room(), 14), w - 72 - key_room(), 1);
    let cut = words.iter().position(|&c| c == b'\n');
    let (first, second) = cut.map_or((words, &b""[..]), |at| (&words[..at], &words[at + 1..]));
    let (first, second) = (Text::<650>::new().add(first), Text::<650>::new().add(second));
    let (wide, room) = (w - 40, h - 48 - 14);
    let rows = |of: *const core::ffi::c_char, s: i32| unsafe { ui_text_width(of, bold(50)) } * s / 50 * 23 / 20 / wide + 1;
    let high = |of, s: i32| rows(of, s) * s * 13 / 10;
    let has_second = h >= 170 && !second.bytes().is_empty();
    let under = if w >= 400 { 26 } else { 20 };
    let low = if has_second { high(second.as_ptr(), under).min(room * 3 / 5) + 8 } else { 0 };
    let size = [50, 40, 34, 30, 26, 22].into_iter().find(|&s| high(first.as_ptr(), s) <= room - low).unwrap_or(20);
    let l = news::lines(b, first.as_ptr(), bold(size), ink, (20, 48), wide, ((room - low) / (size * 13 / 10)).max(1));
    if has_second {
        // As high as it came out, not as it was guessed.
        unsafe {
            lv_obj_update_layout(l.0);
            let most = lv_obj_get_height(l.0);
            lv_obj_set_height(l.0, SIZE_CONTENT);
            lv_obj_update_layout(l.0);
            if lv_obj_get_height(l.0) > most {
                lv_obj_set_height(l.0, most);
            }
        }
        let y = 48 + unsafe { lv_obj_get_height(l.0) } + 8;
        let most = (h - 14 - y) / (under * 13 / 10);
        if most > 0 {
            news::lines(b, second.as_ptr(), if under == 26 { bold(26) } else { plain() }, t.quiet, (20, y), wide, most);
        }
    }
}

/// How it went, along the foot.
fn line(b: Obj, w: i32, h: i32, past: &[f32]) {
    let t = theme();
    let (pw, ph) = (w, h * 2 / 5);
    let Some((o, px)) = sheet(b, pw, ph) else { return };
    o.pos(0, h - ph);
    let mut p = Paper { px, w: pw as usize, h: ph as usize };
    p.fill(t.card);
    let (low, high) = past.iter().fold((f32::MAX, f32::MIN), |(a, b), &v| (a.min(v), b.max(v)));
    let wide = (high - low).max(1e-6);
    let mut at = [(0f32, 0f32); FOIL_OWN_PAST as usize];
    let step = pw as f32 / (past.len() - 1) as f32;
    for (i, (to, &v)) in at.iter_mut().zip(past).enumerate() {
        let part = if high > low { (v - low) / wide } else { 0.5 };
        *to = (i as f32 * step, 8.0 + (ph as f32 * 0.62) * (1.0 - part));
    }
    let at = &at[..past.len()];
    p.under(at, ph as f32, accent());
    for pair in at.windows(2) {
        p.line(pair[0], pair[1], 3.0, accent());
    }
    p.round_foot(CARD as f32, ground());
}

pub fn photo_stamp() -> u32 {
    unsafe {
        foil_photo_tick();
        foil_photo_seen() as u32
    }
}
static FRAME: Kept<(i32, i32)> = Kept::new((0, 0));
/// Asked for all the time by the home, so that it goes on while it is seen.
pub fn photo_wanted() {
    let (w, h) = FRAME.get();
    if w > 0 {
        unsafe { foil_photo_want(w, h) };
    }
}

pub fn photo(b: Obj, w: i32, h: i32) -> Action {
    let t = theme();
    FRAME.set((w, h));
    photo_wanted();
    let from = unsafe { foil_photo(w, h) };
    if !from.is_null() {
        if let Some((o, px)) = sheet(b, w, h) {
            o.pos(0, 0);
            px.copy_from_slice(unsafe { core::slice::from_raw_parts(from, (w * h) as usize) });
            Paper { px, w: w as usize, h: h as usize }.round(CARD as f32, ground());
        }
        return Do::Open.action(Kind::Photo as i32);
    }
    b.icon(fixed!(foil_icon_view), accent()).align(LV_ALIGN_CENTER, 0, -34);
    let is_empty = unsafe { foil_photo_count() } == 0;
    b.text(if is_empty { c"No photos yet" } else { c"Loading" }, bold(20), t.ink).align(LV_ALIGN_CENTER, 0, 6);
    if is_empty && w >= 300 {
        b.text(c"Put JPG files in the photos folder", plain(), t.quiet).align(LV_ALIGN_CENTER, 0, 36);
    }
    Do::Open.action(Kind::Photo as i32)
}

pub fn desk_stamp(now: &ui_moment_t) -> u32 {
    let mut done = 0;
    let count = unsafe { ui_todo_count(&mut done) };
    let minute = if now.set { now.hour as u32 * 60 + now.minute as u32 } else { 1500 };
    minute | (count as u32) << 11 | (done as u32) << 17 | (unsafe { foil_weather_seen() } as u32) << 23
}

/// The time, the day, the weather and what is still to be done, one under the other.
pub fn desk(b: Obj, w: i32, h: i32) -> Action {
    let (t, now) = (theme(), moment());
    let time = clock_words(&now);
    let has_list = h >= 330;
    let clock_h = if has_list { h * 42 / 100 } else { h - 84 };
    let size = fit(time.as_ptr(), w - 60, clock_h - 34);
    b.text_at(time.as_ptr(), bold(size), t.ink).align(LV_ALIGN_TOP_MID, 0, 34 + (clock_h - 34 - size * 6 / 5) / 2);
    b.text_at(date_words(&now).as_ptr(), bold(20), accent()).pos(24 + key_room(), 18);
    let y = clock_h + 4;
    // The weather in one line, as wide as the card.
    let strip = b.plate(18, y, w - 36, 62, t.line, 18).unflag(LV_OBJ_FLAG_CLICKABLE);
    if let Some(air) = airs::now() {
        strip.picture(Fixed(unsafe { ui_sky(air.sky as i32, true) })).align(LV_ALIGN_LEFT_MID, 10, 0);
        strip.text_at(airs::degrees(air.temp).as_ptr(), bold(26), t.ink).align(LV_ALIGN_LEFT_MID, 64, 0);
        let reach = Text::<32>::new().add(airs::degrees(air.low).bytes()).add(b" / ").add(airs::degrees(air.high).bytes());
        strip.text_at(reach.as_ptr(), plain(), t.quiet).align(LV_ALIGN_RIGHT_MID, -18, 0);
        if w >= 420 {
            let rain = Text::<32>::new().form(word(c"Rain %s"), Text::<8>::new().num(air.rain, 1).add(b"%").bytes());
            strip.text_at(rain.as_ptr(), plain(), t.quiet).align(LV_ALIGN_CENTER, 0, 0);
        }
    } else {
        strip.text(c"No weather yet", plain(), t.quiet).center();
    }
    if has_list {
        let top = y + 78;
        let mut row = 0;
        let mut done = 0;
        let count = unsafe { ui_todo_count(&mut done) };
        let most = (h - top - 12) / 36;
        for i in 0..count {
            let mut is_done = false;
            let words = unsafe { ui_todo_item(i, &mut is_done) };
            if is_done || row == most {
                continue;
            }
            b.plate(26, top + row * 36 + 9, 10, 10, accent(), PILL);
            news::lines(b, words, bold(20), t.ink, (50, top + row * 36), w - 74, 1);
            row += 1;
        }
        if row == 0 {
            b.text(c"Nothing left to do today", plain(), t.quiet).align(LV_ALIGN_TOP_MID, 0, top + (h - top) / 2 - 18);
        }
    }
    Do::Open.action(Kind::Todo as i32)
}
