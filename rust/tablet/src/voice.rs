//! Voice notes on the home: one red key that hears, what was said moving by while it does, and the notes to listen to.
//! How much of that is there follows from the size. The notes themselves and the page of the app are core/ui_app_rec.c.

use core::ffi::{c_char, c_int, c_void};

use crate::c::*;
use crate::dash::Kind;
use crate::home::{holds, is_editing, Do};
use crate::lv::*;
use crate::paper::Paper;
use crate::text::Text;

/// ui_rec_now_t of core/ui_kit.h.
#[repr(C)]
#[derive(Clone, Copy, Default)]
struct Now {
    state: c_int,
    ms: c_int,
    level: c_int,
    count: c_int,
    open: c_int,
}
/// foil_rec_state_t of core/recorder.h.
const STARTING: c_int = 1;
const HEARING: c_int = 2;
const PLAYING: c_int = 3;
const FAILED: c_int = 5;
extern "C" {
    fn ui_rec_now(now: *mut Now);
    fn ui_rec_note(i: c_int, words: *mut c_char, size: c_int, ms: *mut c_int) -> bool;
    fn ui_rec_press(what: c_int);
}
fn now() -> Now {
    let mut n = Now::default();
    unsafe { ui_rec_now(&mut n) };
    n
}
/// The day and time of a note, and how long it is.
fn note(i: i32) -> Option<([c_char; 64], i32)> {
    let (mut words, mut ms) = ([0; 64], 0);
    unsafe { ui_rec_note(i, words.as_mut_ptr(), 64, &mut ms) }.then_some((words, ms))
}
fn clock(ms: i32) -> Text<16> {
    Text::new().num(ms / 60000, 1).add(b":").num(ms / 1000 % 60, 2)
}

/// A press on the widget: the red key, the one that throws away, or from NOTES on a note.
const HEAR: i32 = 0;
const DROP: i32 = 1;
const NOTES: i32 = 2;
pub fn press(n: i32) {
    unsafe { ui_rec_press(match n { HEAR => -1, DROP => -2, _ => n - NOTES }) };
}
pub fn stamp() -> u32 {
    let n = now();
    (n.state as u32) | (n.count as u32) << 4 | ((n.open + 1) as u32) << 16
}

// ---------------------------------------------------------------- what moves

/// How loud it was, the newest last: as many as the widest widget shows.
const PAST: usize = 160;
const STEP_MS: u32 = 50;
#[derive(Clone, Copy)]
struct Shown {
    wave: Obj,
    px: *mut u16,
    size: (i32, i32),
    ground: u32,
    time: Obj,
    second: i32,
    drawn: u32,
}
const NOTHING: Shown = Shown { wave: Obj::NONE, px: core::ptr::null_mut(), size: (0, 0), ground: 0, time: Obj::NONE, second: -1, drawn: 0 };
static SHOWN: Kept<Shown> = Kept::new(NOTHING);
static LEVELS: Kept<[u8; PAST]> = Kept::new([0; PAST]);

pub fn forget() {
    SHOWN.set(NOTHING);
}
unsafe extern "C" fn gone(e: *mut c_void) {
    let (mut s, o) = (SHOWN.get(), lv_event_get_target(e));
    if s.wave.0 == o {
        (s.wave, s.px) = (Obj::NONE, core::ptr::null_mut());
    }
    if s.time.0 == o {
        s.time = Obj::NONE;
    }
    SHOWN.set(s);
}

fn draw_wave(s: &Shown, rgb: u32) {
    const PITCH: i32 = 7;
    const WIDE: f32 = 4.0;
    let (w, h) = s.size;
    let mut p = Paper { px: unsafe { core::slice::from_raw_parts_mut(s.px, (w * h) as usize) }, w: w as usize, h: h as usize };
    p.fill(s.ground);
    let (levels, count) = (LEVELS.get(), (w / PITCH) as usize);
    let middle = h as f32 / 2.0;
    for (i, &level) in levels.iter().rev().take(count).enumerate() {
        let x = w as f32 - WIDE - i as f32 * PITCH as f32;
        let reach = level as f32 / 100.0 * (middle - WIDE / 2.0 - 1.0);
        // What was said longer ago is paler.
        let much = 255 - (i * 170 / count.max(1)) as u32;
        let ink = if level == 0 { theme().line } else { mix(s.ground, rgb, much * 100 / 255) };
        p.line((x, middle - reach), (x, middle + reach), WIDE, ink);
    }
    unsafe { lv_obj_invalidate(s.wave.0) };
}

pub fn tick() {
    let mut s = SHOWN.get();
    if s.wave.is_none() && s.time.is_none() {
        return;
    }
    let n = now();
    let ms = unsafe { lv_tick_get() };
    if !matches!(n.state, HEARING | PLAYING) || ms.wrapping_sub(s.drawn) < STEP_MS {
        return;
    }
    s.drawn = ms;
    let mut levels = LEVELS.get();
    levels.rotate_left(1);
    levels[PAST - 1] = n.level.clamp(4, 100) as u8;
    LEVELS.set(levels);
    if !s.wave.is_none() {
        draw_wave(&s, if n.state == HEARING { ALERT } else { accent() });
    }
    if !s.time.is_none() && n.ms / 1000 != s.second {
        s.second = n.ms / 1000;
        s.time.words(clock(n.ms).as_ptr());
    }
    SHOWN.set(s);
}

// ---------------------------------------------------------------- its parts

fn key(b: Obj, (x, y): (i32, i32), size: i32, ground: u32, down: u32, what: i32) -> Obj {
    let k = b.plate(x - size / 2, y - size / 2, size, size, ground, PILL);
    if is_editing() {
        k.unflag(LV_OBJ_FLAG_CLICKABLE);
    } else {
        holds(k.press(down, Do::Record.action(what)));
    }
    k
}
/// The red key: a disc to begin with, a square that ends.
fn hear_key(b: Obj, at: (i32, i32), size: i32, n: &Now) {
    let t = theme();
    let k = key(b, at, size, t.line, t.quiet, HEAR);
    let hears = matches!(n.state, STARTING | HEARING);
    let (inner, round) = if hears { (size * 40 / 100, size / 9) } else { (size * 74 / 100, PILL) };
    k.plate(0, 0, inner, inner, if n.state == STARTING { shade(ALERT, 60) } else { ALERT }, round).unflag(LV_OBJ_FLAG_CLICKABLE).center();
}
fn play_key(b: Obj, at: (i32, i32), size: i32, i: i32, n: &Now) {
    let t = theme();
    if n.open == i && n.state == PLAYING {
        let side = size * 32 / 100;
        key(b, at, size, accent(), accent_down(), NOTES + i).plate(0, 0, side, side, INK, 4).unflag(LV_OBJ_FLAG_CLICKABLE).center();
    } else {
        key(b, at, size, t.line, t.quiet, NOTES + i).icon(fixed!(foil_icon_play), t.ink).align(LV_ALIGN_CENTER, 2, 0);
    }
}
fn wave(b: Obj, x: i32, y: i32, w: i32, h: i32, n: &Now) {
    let Some((obj, px)) = sheet(b, w, h) else { return };
    obj.pos(x, y).on(LV_EVENT_DELETE, gone, 0);
    let s = Shown { wave: obj, px: px.as_mut_ptr(), size: (w, h), ground: theme().card, ..SHOWN.get() };
    if !matches!(n.state, HEARING | PLAYING) {
        LEVELS.set([0; PAST]);
    }
    draw_wave(&s, if n.state == HEARING { ALERT } else { accent() });
    SHOWN.set(s);
}
/// A line that is the time while it hears or plays, else `words`.
fn time_or(l: Obj, n: &Now) {
    if matches!(n.state, HEARING | PLAYING) {
        l.on(LV_EVENT_DELETE, gone, 0).words(clock(n.ms).as_ptr());
        SHOWN.set(Shown { time: l, second: n.ms / 1000, ..SHOWN.get() });
    }
}
/// What it is doing, for under the time; else what a press does.
fn doing(n: &Now) -> (&'static core::ffi::CStr, u32) {
    match n.state {
        STARTING => (c"Getting ready", theme().quiet),
        HEARING => (c"Recording", ALERT),
        PLAYING => (c"Playing", accent()),
        FAILED => (c"No microphone", ALERT),
        _ => (c"Tap to record", theme().quiet),
    }
}

const ROW: i32 = 54;
/// The newest notes, as many as there is room for.
fn rows(b: Obj, x: i32, y: i32, w: i32, h: i32, n: &Now) {
    let t = theme();
    let all = ((h + 8) / ROW).min(n.count);
    for i in 0..all {
        let Some((words, ms)) = note(i) else { break };
        let is_on = n.open == i && n.state == PLAYING;
        let r = b.plate(x, y + i * ROW, w, ROW - 8, if is_on { t.line } else { t.paper }, KEY_ROUND);
        if is_editing() {
            r.unflag(LV_OBJ_FLAG_CLICKABLE);
        } else {
            holds(r.press(t.line, Do::Record.action(NOTES + i)));
        }
        let middle = (ROW - 8) / 2;
        if is_on {
            r.plate(16, middle - 7, 14, 14, accent(), 3).unflag(LV_OBJ_FLAG_CLICKABLE);
        } else {
            r.icon(fixed!(foil_icon_play), accent()).align(LV_ALIGN_LEFT_MID, 10, 0);
        }
        let length = r.text_at(clock(ms).as_ptr(), plain(), t.quiet).align(LV_ALIGN_RIGHT_MID, -12, 0);
        if is_on {
            time_or(length, n);
        }
        r.own_line(words.as_ptr(), plain(), t.ink, 44, middle - 12, w - 44 - 62);
    }
}

/// What is heard over the key, and the newest note beside it; with a list between them where it is high enough.
fn panel(b: Obj, x: i32, w: i32, h: i32, n: &Now, lists: bool) {
    let t = theme();
    let large = h > 250;
    let size = if large { 92 } else { 68 };
    let foot = size / 2 + if large { 22 } else { 16 };
    let (left, room) = (x + 18, w - 36);
    let middle = x + w / 2;
    let (font, top) = if large { (bold(32), 20) } else { (bold(24), 14) };
    let head = b.line(c"Voice notes".as_ptr(), font, t.ink, left, top, room);
    time_or(head, n);
    let (state, ink) = doing(n);
    let under = top + if large { 42 } else { 32 };
    b.line(state.as_ptr(), plain(), ink, left, under, room);
    let from = under + 30;
    let end = h - foot - size / 2 - 10;
    let list = if lists { ((end - from - 84) / ROW).clamp(0, n.count) * ROW } else { 0 };
    let high = (end - from - list).min(if large { 130 } else { 70 });
    if high >= 24 {
        wave(b, left, from, room / 7 * 7, high, n);
    }
    if list > 0 {
        rows(b, left, end - list, room, list, n);
    }
    hear_key(b, (middle, h - foot), size, n);
    let small = if w < 250 { 40 } else { 46 };
    let aside = (size / 2 + 46).min(w / 2 - 14 - small / 2);
    if matches!(n.state, STARTING | HEARING) {
        key(b, (middle - aside, h - foot), small, t.line, t.quiet, DROP).icon(fixed!(foil_icon_trash), t.ink).center();
    } else if n.count > 0 && list == 0 && lists {
        play_key(b, (middle + aside, h - foot), small, 0, n);
    }
}

pub fn widget(b: Obj, w: i32, h: i32) -> Action {
    let (t, n) = (theme(), now());
    let action = Do::Open.action(Kind::Record as i32);
    SHOWN.set(NOTHING);
    let centered = |l: Obj| unsafe { lv_obj_set_style_text_align(l.0, LV_TEXT_ALIGN_CENTER, 0) };
    if w < 150 {
        // One cell wide: the key, and under it what it does or how long it has been doing it.
        let high = h >= 190;
        let size = (w - 30).clamp(56, 76);
        let y = if high { h / 2 } else { h / 2 - 14 };
        hear_key(b, (w / 2, y), size, &n);
        let l = b.line(if n.state == FAILED { c"No microphone".as_ptr() } else { c"Record".as_ptr() }, bold(18), t.ink, 4, y + size / 2 + 8, w - 8);
        centered(l);
        time_or(l, &n);
        if high {
            wave(b, 12, 16, w - 24, y - size / 2 - 28, &n);
        }
        if high && n.count > 0 && !matches!(n.state, STARTING | HEARING) && h - y - size / 2 - 40 > 54 {
            play_key(b, (w / 2, h - 34), 44, 0, &n);
        }
        return action;
    }
    if h < 190 {
        // Low: the key, its words, and with more room what is heard or the newest note.
        let size = (h - 50).clamp(48, 84);
        let (x, middle) = (18 + size + 16, h / 2);
        hear_key(b, (18 + size / 2, middle), size, &n);
        let wide = w >= 440;
        let room = if wide { 176 } else { w - x - 12 };
        let (name, top) = if w >= 320 { (c"Voice notes", 30) } else { (c"Record", if n.count > 0 || n.state != 0 { 30 } else { 14 }) };
        let l = b.line(name.as_ptr(), bold(if wide { 24 } else { 20 }), t.ink, x, middle - top, room);
        time_or(l, &n);
        if !wide {
            // No room for a sentence: what is heard, or when the newest note was made.
            let plays = w >= 320 && n.count > 0 && !matches!(n.state, STARTING | HEARING);
            let room = if plays { room - 64 } else { room };
            if matches!(n.state, STARTING | HEARING | PLAYING) {
                wave(b, x, middle + 2, room / 7 * 7, 32, &n);
            } else if n.state == FAILED {
                b.line(c"No microphone".as_ptr(), plain(), ALERT, x, middle + 4, room);
            } else if let Some((words, _)) = note(0) {
                b.own_line(words.as_ptr(), plain(), t.quiet, x, middle + 4, room);
            } else if w >= 320 {
                b.line(c"Tap to record".as_ptr(), plain(), t.quiet, x, middle + 4, room);
            }
            if plays {
                play_key(b, (w - 18 - 24, middle), 48, 0, &n);
            }
            return action;
        }
        let (state, ink) = doing(&n);
        b.line(state.as_ptr(), plain(), ink, x, middle + 4, room);
        let at = x + room + 12;
        let last = if n.count > 0 && !matches!(n.state, STARTING | HEARING) { 62 } else { 0 };
        if w - at - 18 - last >= 40 {
            wave(b, at, 26, w - at - 18 - last, h - 52, &n);
        }
        if last > 0 {
            play_key(b, (w - 18 - 24, middle), 48, 0, &n);
        }
        return action;
    }
    if w < 440 || (h > 400 && h + 60 > w) || n.count == 0 {
        panel(b, 0, w, h, &n, true);
        return action;
    }
    // Wide and high: the key at the left, the notes at the right.
    let left = (w * 45 / 100).clamp(190, 300);
    panel(b, 0, left, h, &n, false);
    rows(b, left, 18, w - left - 18, h - 36, &n);
    action
}
