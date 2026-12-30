//! The widgets of the home that are played with: the games one leafs through, the hours one draws a finger
//! across, and the newest of the store as a hand of covers.

use core::ffi::c_void;

use crate::airs;
use crate::c::*;
use crate::games::{self, Game};
use crate::home::{ground, holds, is_editing, Do};
use crate::lv::*;
use crate::paper::Paper;
use crate::store::as_game;
use crate::text::Text;
use crate::widgets;

// ---------------------------------------------------------------- the games

const SIDE: usize = FOIL_ART_SIDE as usize;
/// The most games one leafs through here; all of them are in the app.
const LEAVES: i32 = 8;
/// A leaf that is let go this far over, or this fast, turns.
const FAR: i32 = 4;
const FAST: i32 = 9;
/// Leaves kept painted: the one that is seen and one to each side.
const PAINTED: usize = 3;

#[derive(Clone, Copy)]
struct Reel {
    sheet: Obj,
    px: *mut u16,
    w: i32,
    h: i32,
    title: Obj,
    under: Obj,
    dots: Obj,
    /// Which leaf, and how many pixels it is pushed aside.
    at: i32,
    aside: i32,
    fast: i32,
    is_held: bool,
    was_moved: bool,
}
const NO_REEL: Reel = Reel {
    sheet: Obj::NONE, px: core::ptr::null_mut(), w: 0, h: 0, title: Obj::NONE, under: Obj::NONE, dots: Obj::NONE,
    at: 0, aside: 0, fast: 0, is_held: false, was_moved: false,
};
static REEL: Kept<Reel> = Kept::new(NO_REEL);

/// A leaf as it was painted: which game, at what size, and with which cover.
#[derive(Clone, Copy)]
struct Leaf {
    px: *mut u16,
    room: usize,
    of: i32,
    size: (i32, i32),
    stamp: u32,
}
static LEAVES_AT: Kept<[Leaf; PAINTED]> = Kept::new([Leaf { px: core::ptr::null_mut(), room: 0, of: -1, size: (0, 0), stamp: 0 }; PAINTED]);

/// What was on the glass is gone. Which game was seen is remembered.
pub fn forget() {
    let r = REEL.get();
    REEL.set(Reel { at: r.at, ..NO_REEL });
}

/// The one played last comes first, the others in their order.
fn leaf(n: i32) -> Option<Game> {
    let first = games::last()?;
    if n == 0 {
        return Some(first);
    }
    games::all().filter(|g| g.index != first.index).nth(n as usize - 1)
}
fn count() -> i32 {
    (games::count() + games::last().is_some_and(|g| g.at.tool) as i32).min(LEAVES)
}

/// The painted leaf `n`, painted now if it is not yet.
fn painted(n: i32, r: &Reel) -> Option<&'static [u16]> {
    let g = leaf(n)?;
    let (need, stamp) = ((r.w * r.h) as usize, unsafe { foil_art_arrivals() } as u32);
    let mut all = LEAVES_AT.get();
    let slot = &mut all[n as usize % PAINTED];
    if slot.room < need {
        unsafe {
            if !slot.px.is_null() {
                foil_big_free(slot.px.cast());
            }
            *slot = Leaf { px: foil_big_alloc(need * 2).cast(), room: need, of: -1, size: (0, 0), stamp };
        }
        if slot.px.is_null() {
            slot.room = 0;
            LEAVES_AT.set(all);
            return None;
        }
    }
    let px = unsafe { core::slice::from_raw_parts_mut(slot.px, need) };
    if slot.of != g.index || slot.size != (r.w, r.h) || slot.stamp != stamp {
        let mut p = Paper { px, w: r.w as usize, h: r.h as usize };
        paint(&mut p, &g);
        (slot.of, slot.size, slot.stamp) = (g.index, (r.w, r.h), stamp);
    }
    LEAVES_AT.set(all);
    Some(px)
}
fn paint(p: &mut Paper, g: &Game) {
    let from = unsafe { ui_image_pixels(foil_art(g.at.file.as_ptr())) };
    if from.is_null() {
        // Until there is a cover: its colour, and the first letter in the middle.
        static LETTER: Afar<[u16; 96 * 96]> = Afar::new();
        let color = unsafe { ui_tile_color(g.name()) };
        let ground = shade(color, 30);
        p.fill(ground);
        let Some(letter) = LETTER.at([0; 96 * 96]) else { return };
        unsafe { ui_letter(letter.cast(), 96, g.name(), ground, color) };
        let letter = unsafe { &*letter };
        let (x, y) = (p.w.saturating_sub(96) / 2, p.h.saturating_sub(96) / 3);
        for (row, line) in letter.chunks_exact(96).enumerate() {
            if let Some(to) = p.px.get_mut((y + row) * p.w + x..(y + row) * p.w + x + 96) {
                to.copy_from_slice(line);
            }
        }
    } else {
        p.cover(unsafe { core::slice::from_raw_parts(from, SIDE * SIDE) }, SIDE);
    }
    p.dusk(p.h * 2 / 5);
}

/// Lays the leaf that is seen and the one that comes beside it on the sheet.
fn lay(r: &Reel) {
    let (w, h) = (r.w as usize, r.h as usize);
    let px = unsafe { core::slice::from_raw_parts_mut(r.px, w * h) };
    let push = r.aside.clamp(-r.w, r.w);
    let Some(here) = painted(r.at, r) else { return px.fill(0) };
    let next = if push == 0 { None } else { painted(r.at - push.signum(), r) };
    let much = push.unsigned_abs() as usize;
    for (y, to) in px.chunks_exact_mut(w).enumerate() {
        let row = |of: &'static [u16]| &of[y * w..(y + 1) * w];
        let (left, right) = if push <= 0 { to.split_at_mut(w - much) } else { to.split_at_mut(much) };
        if push <= 0 {
            left.copy_from_slice(&row(here)[w - left.len()..]);
            if push == 0 { continue }
            match next { Some(n) => right.copy_from_slice(&row(n)[..much]), None => right.fill(0) }
        } else {
            right.copy_from_slice(&row(here)[..w - much]);
            match next { Some(n) => left.copy_from_slice(&row(n)[w - much..]), None => left.fill(0) }
        }
    }
    Paper { px, w, h }.round(CARD as f32, ground());
    unsafe { lv_obj_invalidate(r.sheet.0) };
}

const DOT: i32 = 8;
const LONG_DOT: i32 = 24;
fn tell(r: &Reel) {
    let Some(g) = leaf(r.at) else { return };
    if !r.title.is_none() {
        r.title.words(g.name());
        r.under.words(unsafe { ui_word(ui_system_words(g.at)) });
    }
    if r.dots.is_none() {
        return;
    }
    let mut x = 0;
    for i in 0..count() {
        let dot = Obj(unsafe { lv_obj_get_child(r.dots.0, i) });
        let wide = if i == r.at { LONG_DOT } else { DOT };
        dot.pos(x, 0).opacity(if i == r.at { 255 } else { 120 });
        unsafe { lv_obj_set_size(dot.0, wide, DOT) };
        x += wide + 6;
    }
}

unsafe extern "C" fn leafed(e: *mut c_void) {
    let mut r = REEL.get();
    match lv_event_get_code(e) {
        LV_EVENT_PRESSED => (r.is_held, r.was_moved, r.fast) = (true, false, 0),
        LV_EVENT_PRESSING => {
            let mut by = lv_point_t { x: 0, y: 0 };
            lv_indev_get_vect(lv_indev_active(), &mut by);
            r.fast = (r.fast + by.x) / 2;
            if by.x != 0 {
                r.aside += by.x;
                r.was_moved |= r.aside.abs() > 10;
                REEL.set(r);
                // Beyond the first and the last it gives way, but less and less.
                let is_end = (r.at == 0 && r.aside > 0) || (r.at == count() - 1 && r.aside < 0);
                lay(&Reel { aside: if is_end { r.aside / 3 } else { r.aside }, ..r });
            }
        }
        _ => {
            let to = r.at - r.aside.signum();
            let turns = r.aside.abs() * FAR > r.w || (r.fast.abs() > FAST && r.fast.signum() == r.aside.signum());
            if turns && (0..count()).contains(&to) {
                // The other leaf is the one now, still as far over as the finger left it.
                r.aside -= r.aside.signum() * r.w;
                r.at = to;
                tell(&r);
            } else if !(0..count()).contains(&to) {
                r.aside /= 3;
            }
            r.is_held = false;
        }
    }
    REEL.set(r);
}
unsafe extern "C" fn opened(_: *mut c_void) {
    let r = REEL.get();
    if let (false, Some(g)) = (r.was_moved, leaf(r.at)) {
        ui_go_to(act(A_DETAIL, g.index));
    }
}
/// The game that is seen begins.
pub fn play_leaf() {
    if let Some(g) = leaf(REEL.get().at) {
        let waits = g.was_last() && unsafe { foil_play_state() } == FOIL_PLAY_PAUSED;
        ui_go_to(if waits { go(S_PLAY) } else { act(A_PLAY, g.index) });
    }
}
fn ui_go_to(a: Action) {
    unsafe { ui_do(a.0) }
}
pub fn was_leafed() -> bool {
    REEL.get().was_moved
}

pub fn reel(b: Obj, w: i32, h: i32) -> Action {
    let still = act(A_DASH, Do::Still as i32);
    if count() == 0 {
        b.icon(fixed!(foil_icon_store), accent()).align(LV_ALIGN_CENTER, 0, -44);
        b.text(c"No games yet", bold(24), theme().ink).center();
        // Its first line stands where the only one of a wide card does; a narrow card has two.
        let words = b.text(c"Get games from the store", plain(), theme().quiet);
        unsafe {
            lv_obj_set_width(words.0, w - 24);
            lv_obj_set_style_text_align(words.0, LV_TEXT_ALIGN_CENTER, 0);
        }
        words.align(LV_ALIGN_TOP_MID, 0, h / 2 + 22);
        return go(S_STORE);
    }
    let Some((o, px)) = sheet(b, w, h) else { return still };
    let is_small = w < 300;
    let key = if is_small { 56 } else { 76 };
    let mut r = Reel { sheet: o.pos(0, 0), px: px.as_mut_ptr(), w, h, at: REEL.get().at.clamp(0, count() - 1), ..NO_REEL };
    let foot = if is_small { 16 } else { 24 };
    let room = w - 2 * foot - key - 12;
    let name = if is_small { 20 } else { 30 };
    r.title = b.line(c"".as_ptr(), bold(name), WHITE, foot, h - foot - 28 - name * 6 / 5, room);
    r.under = b.line(c"".as_ptr(), plain(), 0xe5e1d8, foot, h - foot - 24, room);
    if !is_small && count() > 1 {
        r.dots = b.inner(count() * (DOT + 6) + LONG_DOT, DOT).align(LV_ALIGN_TOP_RIGHT, -foot, foot + 4);
        (0..count()).for_each(|_| { r.dots.plate(0, 0, DOT, DOT, WHITE, PILL); });
    }
    if !is_editing() {
        let says = if leaf(0).is_some_and(|g| g.was_last()) { c"Continue playing" } else { c"My games" };
        // A cover may be as light as the words.
        Obj(unsafe { ui_chip(b.0, word(says).as_ptr(), theme().card, theme().ink) }).pos(foot - 6, foot - 6);
    }
    let k = b.plate(w - key - foot + 4, h - key - foot + 4, key, key, accent(), PILL);
    k.icon(fixed!(foil_icon_play), INK).align(LV_ALIGN_CENTER, 2, 0);
    REEL.set(r);
    tell(&r);
    lay(&r);
    if !is_editing() {
        k.press(accent_down(), Do::Leaf.action(0));
        b.flag(LV_OBJ_FLAG_CLICKABLE).unflag(LV_OBJ_FLAG_GESTURE_BUBBLE);
        for code in [LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST] {
            b.on(code, leafed, 0);
        }
        b.on(LV_EVENT_SHORT_CLICKED, opened, 0);
        holds(b);
    }
    still
}

/// A leaf that was let go comes to rest. One that is at rest has its neighbours painted, one at a time.
fn reel_tick(ms: u32) {
    let mut r = REEL.get();
    if r.sheet.is_none() || r.is_held {
        return;
    }
    if r.aside == 0 {
        // The first turn should not have to wait for its picture.
        let _ = [r.at + 1, r.at - 1].into_iter().filter(|n| (0..count()).contains(n)).find(|&n| {
            let was = LEAVES_AT.get()[n as usize % PAINTED];
            painted(n, &r).is_some() && was.of != LEAVES_AT.get()[n as usize % PAINTED].of
        });
        return;
    }
    let step = r.aside * ms.min(60) as i32 / 90;
    r.aside -= if step == 0 { r.aside.signum() } else { step };
    if r.aside.abs() < 2 {
        r.aside = 0;
    }
    REEL.set(r);
    lay(&r);
}

const FRAME_MS: u32 = 16;
static LAST: Kept<u32> = Kept::new(0);
pub fn tick() {
    let now = unsafe { lv_tick_get() };
    let gone = now.wrapping_sub(LAST.get());
    if gone >= FRAME_MS {
        LAST.set(now);
        reel_tick(gone);
    }
}

// ---------------------------------------------------------------- the weather

/// The hours that are known: now and every third after it.
const SPAN: i32 = 3 * FOIL_HOURS as i32;
#[derive(Clone, Copy)]
struct Sky {
    px: *mut u16,
    sheet: Obj,
    temp: Obj,
    when: Obj,
    w: i32,
    h: i32,
    ahead: i32,
}
static SKY: Kept<Sky> = Kept::new(Sky { px: core::ptr::null_mut(), sheet: Obj::NONE, temp: Obj::NONE, when: Obj::NONE, w: 0, h: 0, ahead: 0 });

/// The temperature so many hours ahead, in tenths.
fn warmth(now: &foil_weather_t, ahead: i32) -> i32 {
    let known = |i: i32| if i == 0 { now.temp } else { now.next[(i as usize - 1).min(now.next.len() - 1)].temp };
    let (i, part) = (ahead / 3, ahead % 3);
    (known(i) * (3 - part) + known((i + 1).min(SPAN / 3)) * part) * 10 / 3
}

/// How warm the next hours are, as a line that begins now.
pub fn trend(b: Obj, (x, y): (i32, i32), w: i32, h: i32, now: &foil_weather_t) {
    let Some((o, px)) = sheet(b, w, h) else { return };
    let t = theme();
    let mut p = Paper { px, w: w as usize, h: h as usize };
    p.fill(t.card);
    let all = (0..=SPAN).map(|n| warmth(now, n));
    let (low, high) = (all.clone().min().unwrap_or(0), all.clone().max().unwrap_or(0));
    let mut line = [(0.0, 0.0); SPAN as usize + 1];
    for (i, (to, t)) in line.iter_mut().zip(all).enumerate() {
        let up = (t - low) as f32 / (high - low).max(20) as f32;
        *to = (7.0 + (w - 14) as f32 * i as f32 / SPAN as f32, h as f32 - 8.0 - (h - 16) as f32 * up);
    }
    for pair in line.windows(2) {
        p.line(pair[0], pair[1], 2.5, t.quiet);
    }
    p.disc(line[0].0, line[0].1, 6.0, accent());
    o.pos(x, y).unflag(LV_OBJ_FLAG_CLICKABLE);
}

fn draw_sky(s: &Sky) {
    let Some(now) = airs::now() else { return };
    let hour = (moment().hour as i32 + s.ahead) % 24;
    let is_day = (7..=17).contains(&hour);
    let (head, foot) = match hour {
        6 | 7 | 17 | 18 => (0x4b4a86, 0xee8a62),
        8..=16 => (0x2f78c4, 0x8cc3e6),
        _ => (0x111a3c, 0x3a4a7e),
    };
    let (w, h) = (s.w as f32, s.h as f32);
    let mut p = Paper { px: unsafe { core::slice::from_raw_parts_mut(s.px, (s.w * s.h) as usize) }, w: s.w as usize, h: s.h as usize };
    p.fade(head, foot);
    if !is_day {
        for (x, y) in [(0.08, 0.42), (0.27, 0.5), (0.52, 0.12), (0.63, 0.46), (0.9, 0.36), (0.42, 0.33), (0.95, 0.55)] {
            p.veil(x * w, y * h, 1.8, WHITE, 0.8);
        }
    }
    // The sun and the moon go across as the finger does.
    let along = s.ahead as f32 / SPAN as f32;
    p.disc(w * (0.62 + 0.2 * along), h * 0.33, (h * 0.15).min(34.0), if is_day { GOLD } else { 0xf3ecd4 });
    let all = (0..=SPAN).map(|n| warmth(&now, n));
    let (low, high) = (all.clone().min().unwrap_or(0), all.clone().max().unwrap_or(0));
    let mut line = [(0.0, 0.0); SPAN as usize + 1];
    for (i, (to, t)) in line.iter_mut().zip(all).enumerate() {
        *to = (w * i as f32 / SPAN as f32, h * (0.86 - 0.24 * (t - low) as f32 / (high - low).max(20) as f32));
    }
    p.under(&line, h, crate::lv::shade(foot, 118));
    for pair in line.windows(2) {
        p.line(pair[0], pair[1], 3.0, WHITE);
    }
    let at = line[s.ahead as usize];
    p.disc(at.0.clamp(9.0, w - 9.0), at.1, 8.0, accent());
    p.round(CARD as f32, ground());
    s.temp.words(airs::degrees(warmth(&now, s.ahead) / 10).as_ptr());
    let words = Text::<24>::new().form(word(c"%d:00"), Text::<16>::new().num(hour, 1).bytes());
    s.when.words(if s.ahead == 0 { word(c"Now").as_ptr() } else { words.as_ptr() });
    unsafe { lv_obj_invalidate(s.sheet.0) };
}

unsafe extern "C" fn swept(e: *mut c_void) {
    let mut s = SKY.get();
    let code = lv_event_get_code(e);
    let ahead = if code == LV_EVENT_PRESSING {
        let (mut at, mut b) = (lv_point_t { x: 0, y: 0 }, lv_area_t { x1: 0, y1: 0, x2: 0, y2: 0 });
        lv_indev_get_point(lv_indev_active(), &mut at);
        lv_obj_get_coords(s.sheet.0, &mut b);
        ((at.x - b.x1) * SPAN + s.w / 2).div_euclid(s.w).clamp(0, SPAN)
    } else {
        0
    };
    if ahead != s.ahead {
        s.ahead = ahead;
        SKY.set(s);
        draw_sky(&s);
    }
}

/// The sky as it is, and the next hours under a finger.
pub fn weather(b: Obj, w: i32, h: i32) -> Action {
    if airs::now().is_none() {
        return airs::nothing(b, w);
    }
    let Some((o, px)) = sheet(b, w, h) else { return airs::opens() };
    let large = if h > 170 { 46 } else { 36 };
    let temp = b.text(c"", bold(large), WHITE).pos(20 + widgets::key_room(), 12);
    let when = b.text(c"", bold(18), WHITE).align(LV_ALIGN_TOP_RIGHT, -20, 14);
    if h > 170 && !is_editing() {
        let sky = airs::now().map_or(0, |n| n.sky as i32);
        b.line(unsafe { ui_sky_words(sky) }, plain(), WHITE, 21, 64, w / 2 - 12);
    }
    let s = Sky { px: px.as_mut_ptr(), sheet: o.pos(0, 0), temp, when, w, h, ahead: 0 };
    SKY.set(s);
    draw_sky(&s);
    if !is_editing() {
        b.flag(LV_OBJ_FLAG_CLICKABLE).unflag(LV_OBJ_FLAG_GESTURE_BUBBLE);
        for code in [LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST] {
            b.on(code, swept, 0);
        }
    }
    airs::opens()
}

// ---------------------------------------------------------------- the newest of the store

/// How many covers are in the hand.
const HAND: i32 = 3;
static FRONT: Kept<i32> = Kept::new(0);
pub fn front_stamp() -> u32 {
    FRONT.get() as u32
}
/// One from behind comes to the front.
pub fn bring(i: i32) {
    FRONT.set(i);
}
pub fn fresh(b: Obj, w: i32, h: i32) -> Action {
    const HEAD: i32 = 48;
    let (t, of) = (theme(), FOIL_ROW_NEW);
    let (arrivals, count) = unsafe {
        foil_row_want(of);
        (foil_row_seen(), foil_row_count(of))
    };
    b.text(c"New in the store", bold(20), t.ink).pos(18 + widgets::key_room(), 13);
    let ready = unsafe { foil_hub_state() } == FOIL_HUB_READY;
    if count == 0 {
        b.badge(fixed!(foil_icon_shop), 56).align(LV_ALIGN_CENTER, 0, 0);
        let words = if arrivals > 0 { c"No new games" } else if ready { c"Loading" } else { c"Shows once connected" };
        b.text(words, plain(), t.quiet).align(LV_ALIGN_BOTTOM_MID, 0, -20);
        return go(if ready { S_STORE } else { S_HUB });
    }
    let n = count.min(HAND);
    let front = FRONT.get().clamp(0, n - 1);
    let side = (h - HEAD - 22).min(w * 6 / 10);
    let mid = (w / 2, HEAD + (h - HEAD - 10) / 2);
    // Those behind first, so that the front one lies on them.
    for k in (0..n).rev() {
        let i = (front + k) % n;
        let Some(item) = (unsafe { foil_row_item(of, i).as_ref() }) else { continue };
        let size = if k == 0 { side } else { side * 4 / 5 };
        let x = mid.0 - size / 2 + [0, w / 2 - size / 2 - 14, size / 2 + 14 - w / 2][k as usize];
        let (tile, has_art) = games::cover(b, &as_game(item), x, mid.1 - size / 2, size, 44);
        if !has_art {
            unsafe { foil_art_want(item.file.as_ptr(), item.id.as_ptr()) };
        }
        if is_editing() {
            tile.unflag(LV_OBJ_FLAG_CLICKABLE);
            continue;
        }
        let action = if k == 0 { Do::Row.action(of as i32 * widgets::STEP_ROW + i) } else { Do::Bring.action(i) };
        holds(tile.press(shade(unsafe { ui_tile_color(item.name.as_ptr()) }, 85), action));
    }
    go(S_STORE)
}
