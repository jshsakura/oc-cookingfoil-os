//! Voice notes: one red key that hears, what was said moving by while it does, and the notes to listen to. On the home
//! how much of that is there follows from the size; the page of the app has all of it. The notes themselves and what the
//! keys of the page do are core/ui_app_rec.c.

use core::ffi::{c_char, c_int, c_void};

use crate::c::*;
use crate::dash::Kind;
use crate::frame::{is_tall, page_stage, BODY, EDGE, TOP};
use crate::home::{holds, is_editing, Do};
use crate::lv::*;
use crate::paper::Paper;
use crate::parts;
use paint::mike;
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
    fn ui_rec_shape(i: c_int, levels: *mut u8, count: c_int) -> bool;
    fn ui_app_armed() -> bool;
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
    /// It is the whole of a note that is shown, so long; and how many of its bars were heard. 0 is none.
    whole: i32,
    heard: i32,
    /// A microphone stands in the middle, so high, and the wave goes from it to both sides; 0 is none, and then it comes
    /// in from the right.
    mike: i32,
}
const NOTHING: Shown = Shown { wave: Obj::NONE, px: core::ptr::null_mut(), size: (0, 0), ground: 0, time: Obj::NONE, second: -1, drawn: 0, whole: 0, heard: -1, mike: 0 };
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

fn draw_wave(s: &Shown, n: &Now, is_first: bool) {
    const PITCH: i32 = 7;
    const WIDE: f32 = 4.0;
    let (w, h) = s.size;
    let rgb = if n.state == HEARING { ALERT } else { accent() };
    let mut p = Paper { px: unsafe { core::slice::from_raw_parts_mut(s.px, (w * h) as usize) }, w: w as usize, h: h as usize };
    let levels = LEVELS.get();
    // The microphone stays as it is; on either side of it the ground is laid anew.
    let gap = if s.mike > 0 { (s.mike as f32 * mike::WIDE / 100.0) as i32 + 10 } else { 0 };
    if gap == 0 || is_first {
        p.fill(s.ground);
    } else {
        let side = w / 2 - gap;
        p.block(0, 0, side, h, s.ground);
        p.block(w - side, 0, side, h, s.ground);
    }
    let is_twofold = s.mike > 0;
    let room = if is_twofold { w / 2 - gap } else { w };
    let (count, middle) = ((room / PITCH) as usize, h as f32 / 2.0);
    for (i, &level) in levels.iter().rev().take(count).enumerate() {
        let along = WIDE / 2.0 + 1.0 + i as f32 * PITCH as f32;
        let reach = level as f32 / 100.0 * (middle - WIDE / 2.0 - 1.0);
        // What was said longer ago is paler, and with two sides it dies away as well.
        let past = i as f32 / count.max(1) as f32;
        let reach = if is_twofold { reach * (1.0 - 0.6 * past) } else { reach };
        let much = 100 - (past * 74.0) as u32;
        let ink = if level == 0 { theme().line } else { mix(s.ground, rgb, much) };
        let mut bar = |x: f32| p.line((x, middle - reach), (x, middle + reach), WIDE, ink);
        if is_twofold {
            bar(w as f32 / 2.0 - gap as f32 - along);
            bar(w as f32 / 2.0 + gap as f32 + along);
        } else {
            bar(w as f32 - 1.0 - along);
        }
    }
    if s.mike > 0 {
        let is_on = n.state == HEARING;
        let look = mike::Look { ground: s.ground, body: accent(), lamp: ALERT, is_on, glow: if is_on { 0.25 + n.level as f32 / 130.0 } else { 0.0 } };
        mike::draw(&mut p, (w as f32 / 2.0, ((h - s.mike) / 2) as f32), s.mike as f32, &look, !is_first);
    }
    unsafe { lv_obj_invalidate(s.wave.0) };
}

/// All of a note from left to right, what was heard of it in colour.
fn draw_note(s: &mut Shown, ms: i32) {
    const PITCH: i32 = 7;
    const WIDE: f32 = 4.0;
    let (w, h) = s.size;
    let count = (w / PITCH).min(PAST as i32);
    let heard = (ms as i64 * count as i64 / s.whole.max(1) as i64) as i32;
    if s.heard == heard {
        return;
    }
    s.heard = heard;
    let mut p = Paper { px: unsafe { core::slice::from_raw_parts_mut(s.px, (w * h) as usize) }, w: w as usize, h: h as usize };
    p.fill(s.ground);
    let (middle, from) = (h as f32 / 2.0, (w - count * PITCH) as f32 / 2.0 + PITCH as f32 / 2.0);
    let rest = mix(s.ground, theme().ink, 30);
    for (i, &level) in LEVELS.get().iter().take(count as usize).enumerate() {
        let (x, reach) = (from + i as f32 * PITCH as f32, level as f32 / 100.0 * (middle - WIDE / 2.0 - 1.0));
        p.line((x, middle - reach), (x, middle + reach), WIDE, if (i as i32) < heard { accent() } else { rest });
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
    if s.whole > 0 {
        if !s.wave.is_none() {
            draw_note(&mut s, n.ms);
        }
    } else {
        let mut levels = LEVELS.get();
        levels.rotate_left(1);
        levels[PAST - 1] = n.level.clamp(4, 100) as u8;
        LEVELS.set(levels);
        if !s.wave.is_none() {
            draw_wave(&s, &n, false);
        }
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
    red(key(b, at, size, t.line, t.quiet, HEAR), size, n);
}
fn red(k: Obj, size: i32, n: &Now) {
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
    wave_of(b, (x, y, w, h), n, 0);
}
/// The same from the middle to both sides, out of a microphone.
fn studio(b: Obj, (x, y, w, h): (i32, i32, i32, i32), n: &Now) {
    wave_of(b, (x, y, w, h), n, h);
}
fn whole_note(b: Obj, (x, y, w, h): (i32, i32, i32, i32), n: &Now, ms: i32) {
    let Some((obj, px)) = sheet(b, w, h) else { return };
    obj.pos(x, y).on(LV_EVENT_DELETE, gone, 0);
    let mut levels = [0; PAST];
    unsafe { ui_rec_shape(n.open, levels.as_mut_ptr(), (w / 7).min(PAST as i32)) };
    LEVELS.set(levels);
    let mut s = Shown { wave: obj, px: px.as_mut_ptr(), size: (w, h), ground: theme().card, whole: ms.max(1), ..SHOWN.get() };
    draw_note(&mut s, if n.state == PLAYING { n.ms } else { 0 });
    SHOWN.set(s);
}
fn wave_of(b: Obj, (x, y, w, h): (i32, i32, i32, i32), n: &Now, mike: i32) {
    let Some((obj, px)) = sheet(b, w, h) else { return };
    obj.pos(x, y).on(LV_EVENT_DELETE, gone, 0);
    let s = Shown { wave: obj, px: px.as_mut_ptr(), size: (w, h), ground: theme().card, mike, ..SHOWN.get() };
    if !matches!(n.state, HEARING | PLAYING) {
        LEVELS.set([0; PAST]);
    }
    draw_wave(&s, n, true);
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
        // Where there is room for it, the microphone as well.
        if high >= 100 && room >= 220 {
            studio(b, (left, from, room, high), n);
        } else {
            wave(b, left, from, room / 7 * 7, high, n);
        }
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

// ---------------------------------------------------------------- the page of the app

/// The keys of the page, as core/ui_app_rec.c has them; from 0 on it is a note of the list.
const P_ADD: i32 = 1000;
const P_SAVE: i32 = 1001;
const P_DROP: i32 = 1002;
const P_DELETE: i32 = 1003;

/// How far the list was pushed, kept while the page is drawn anew; and how many notes there were then.
static PUSHED: Kept<(i32, i32)> = Kept::new((0, -1));
unsafe extern "C" fn pushed(e: *mut c_void) {
    PUSHED.set((lv_obj_get_scroll_y(lv_event_get_target(e)), PUSHED.get().1));
}

/// The notes at the left and what hears them at the right; on a glass that stands that one is above them.
#[no_mangle]
extern "C" fn ui_tab_voice(is_new: bool) {
    const IN: i32 = 14;
    page_stage();
    let n = now();
    parts::page(c"Voice notes", Some(n.count).filter(|&c| c > 0));
    SHOWN.set(NOTHING);
    if is_new || PUSHED.get().1 != n.count {
        PUSHED.set((0, n.count));
    }
    let page = stage();
    let (x, y) = (EDGE + IN, BODY + parts::LINE + IN);
    let (w, h) = (page.page_w - 2 * x, page.page_h - TOP - IN - y);
    if is_tall() {
        let high = (h * 60 / 100).min(470);
        recorder((x, y, w, high), &n);
        notes((x, y + high + IN, w, h - high), &n);
    } else {
        let wide = w * 46 / 100;
        notes((x, y, w - wide - IN, h + IN), &n);
        recorder((x + w - wide, y, wide, h), &n);
    }
}
#[no_mangle]
extern "C" fn ui_tab_voice_tick() {
    tick();
}

/// What it does and for how long, and what is heard. Under that the red key; or, of the note that was chosen, the key that
/// plays it between the one that throws it away and a small red one for the next.
fn recorder((x, y, w, h): (i32, i32, i32, i32), n: &Now) {
    const LARGE: i32 = 104;
    const SMALL: i32 = 60;
    let t = theme();
    let b = Obj::root().plate(x, y, w, h, t.card, CARD);
    let centered = |l: Obj| unsafe { lv_obj_set_style_text_align(l.0, LV_TEXT_ALIGN_CENTER, 0) };
    let hears = matches!(n.state, STARTING | HEARING);
    let chosen = note(n.open).filter(|_| !hears);
    let plays = chosen.is_some() && n.state == PLAYING;
    let is_asked = chosen.is_some() && unsafe { ui_app_armed() };
    centered(match &chosen {
        Some(_) if is_asked => b.line(c"Press again to delete".as_ptr(), plain(), ALERT, 20, 24, w - 40),
        Some((words, _)) => b.own_line(words.as_ptr(), plain(), if plays { t.ink } else { t.quiet }, 20, 24, w - 40),
        None => {
            let (state, ink) = doing(n);
            b.line(state.as_ptr(), plain(), ink, 20, 24, w - 40)
        }
    });
    let length = chosen.as_ref().map_or(0, |c| c.1);
    let time = b.line(clock(length).as_ptr(), bold(64), if hears || chosen.is_some() { t.ink } else { t.quiet }, 20, 54, w - 40);
    centered(time);
    time_or(time, n);

    let (middle, at) = (w / 2, h - 26 - LARGE / 2);
    let (from, end) = (54 + 84, at - LARGE / 2 - 22);
    let room = w - 48;
    match &chosen {
        Some((_, ms)) => whole_note(b, (24, from, room, end - from), n, *ms),
        None => studio(b, (24, from, room, end - from), n),
    }

    let disc = |middle: i32, size: i32, ground: u32, down: u32, what: i32| {
        b.plate(middle - size / 2, at - size / 2, size, size, ground, PILL).press(down, act(A_TOOL, what))
    };
    let aside = LARGE / 2 + 24 + SMALL / 2;
    if hears {
        disc(middle - aside, SMALL, t.line, t.quiet, P_DROP).icon(fixed!(foil_icon_trash), t.ink).center();
    }
    if chosen.is_none() {
        return red(disc(middle, LARGE, t.line, t.quiet, if hears { P_SAVE } else { P_ADD }), LARGE, n);
    }
    let play = disc(middle, LARGE, accent(), accent_down(), n.open);
    if plays {
        play.plate(0, 0, 34, 34, INK, 6).unflag(LV_OBJ_FLAG_CLICKABLE).center();
    } else {
        play.icon(fixed!(foil_icon_play), INK).scale(SCALE_ONE * 3 / 2).align(LV_ALIGN_CENTER, 4, 0);
    }
    let (ground, down, ink) = if is_asked { (ALERT, shade(ALERT, 80), 0xffffff) } else { (t.line, t.quiet, t.ink) };
    disc(middle - aside, SMALL, ground, down, P_DELETE).icon(fixed!(foil_icon_trash), ink).center();
    red(disc(middle + aside, SMALL, t.line, t.quiet, P_ADD), SMALL, n);
}

/// All there are, the newest first.
fn notes((x, y, w, h): (i32, i32, i32, i32), n: &Now) {
    const ROW: i32 = 74;
    const HIGH: i32 = ROW - 8;
    let t = theme();
    let list = Obj::root().plate(x, y, w, h, t.paper, 0);
    if n.count == 0 {
        list.icon_duo(fixed!(foil_icon_wave)).align(LV_ALIGN_CENTER, 0, -30);
        list.text(c"No voice notes yet", plain(), t.quiet).align(LV_ALIGN_CENTER, 0, 22);
        return;
    }
    list.flag(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    unsafe {
        lv_obj_set_scroll_dir(list.0, LV_DIR_VER);
        lv_obj_set_scrollbar_mode(list.0, LV_SCROLLBAR_MODE_OFF);
        lv_obj_set_style_pad_bottom(list.0, 14, 0);
    }
    for i in 0..n.count {
        let Some((words, ms)) = note(i) else { break };
        let is_chosen = n.open == i;
        let plays = is_chosen && n.state == PLAYING;
        let r = list.plate(0, i * ROW, w, HIGH, if is_chosen { t.line } else { t.card }, KEY_ROUND).press(t.line, act(A_TOOL, i));
        let tile = r.plate(10, 10, 46, 46, if plays { accent() } else if is_chosen { t.card } else { t.line }, KEY_ROUND).unflag(LV_OBJ_FLAG_CLICKABLE);
        if plays {
            tile.plate(0, 0, 16, 16, INK, 3).unflag(LV_OBJ_FLAG_CLICKABLE).center();
        } else {
            tile.icon(fixed!(foil_icon_play), accent()).align(LV_ALIGN_CENTER, 2, 0);
        }
        r.own_line(words.as_ptr(), bold(20), t.ink, 70, 9, w - 82);
        r.own_line(clock(ms).as_ptr(), plain(), t.quiet, 70, 35, w - 82);
    }
    unsafe {
        lv_obj_update_layout(list.0);
        lv_obj_scroll_to_y(list.0, PUSHED.get().0.min(lv_obj_get_scroll_bottom(list.0)).max(0), false);
    }
    list.on(LV_EVENT_SCROLL, pushed, 0);
}
