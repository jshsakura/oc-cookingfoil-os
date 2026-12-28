//! The games as a jukebox: sleeves in an arch across the page that follow the finger, are
//! thrown and spring into place. The one in front plays. stage.rs draws it.

use core::ffi::{c_char, c_void, CStr};

use crate::c::*;
use crate::frame::{is_tall, EDGE};
use crate::home::Do;
use crate::lv::{self, *};
use crate::parts;
use crate::stage::{self, Fall, Light, Scene, Sleeve, Work, PIXELS, TALL, WIDE};
use crate::text::Text;
use crate::{games, vinyl};

/// Inside the page's card, clear of its corners. On a glass that stands the card is narrower than the picture, of
/// which the middle is seen.
const LEFT: i32 = EDGE + 1;
fn top() -> i32 {
    if is_tall() { 94 + (lv::stage().page_h - 600) / 2 } else { 94 }
}
fn words_y() -> i32 {
    top() + TALL as i32 + 2
}
fn seen_wide() -> i32 {
    (lv::stage().page_w - 2 * LEFT).min(WIDE as i32)
}
fn hidden() -> i32 {
    (WIDE as i32 - seen_wide()) / 2
}
const MOVING_MS: u32 = 14;
const RESTING_MS: u32 = 30;
/// How far a finger goes from one sleeve to the next, and how far it may stray in a tap.
const PER_ITEM: f32 = 160.0;
const SLOP: f32 = 9.0;
const STIFF: f32 = 260.0;
const DAMP: f32 = 24.0;
/// The arch opens like a fan.
const OPEN_MS: f32 = 620.0;
/// The key grows when the fan is open so far.
const KEY_AT: f32 = 330.0;
const KEY_MS: f32 = 420.0;
/// From so many on they stand in a ring without an end.
const RING: i32 = 8;
const SLOTS: usize = 12;
const LETTER: usize = 220;
pub const PASTELS: [u32; 7] = [0xb9c8f0, 0xffc23d, 0x9fd3c7, 0xf4b6c2, 0xcdbdf2, 0xd6e9a8, 0xf6c9a0];

// ---------------------------------------------------------------- what stands there

/// The large pictures, in the order of tools/sleeves.py.
#[derive(Clone, Copy)]
#[repr(u8)]
enum Face { Shop }
static FACES: &[u8] = include_bytes!("sleeves.bin");
const FACE: usize = 96;

#[derive(Clone, Copy)]
enum What {
    Game(i32),
    /// Behind the last game: the way to more of them.
    Store,
}

fn count() -> i32 {
    games::count() + 1
}
/// The one played last comes first.
fn what(i: i32) -> What {
    if i >= games::count() {
        return What::Store;
    }
    let last = games::last().map_or(0, |g| g.index);
    What::Game(if i == 0 { last } else if i <= last { i - 1 } else { i })
}

/// How many there are and which comes first: when either changes, other covers stand in the places.
fn order() -> u32 {
    (count() as u32) << 16 | games::last().map_or(0, |g| g.index as u32)
}

struct Words {
    title: *const c_char,
    under: Text<120>,
}
fn words(it: What) -> Words {
    let ours = |title: &'static CStr, under: &'static CStr| Words { title: word(title).as_ptr(), under: Text::new().add(word(under).to_bytes()) };
    let none = || ours(c"CookingFoil", c"");
    unsafe {
        match it {
            What::Store => ours(c"Store", c"Get games from the hub"),
            What::Game(i) => games::all().nth(i as usize).map_or_else(none, |g| {
                let under = Text::new().add(word(CStr::from_ptr(ui_system_words(g.at))).to_bytes());
                let how = if g.was_last() { word(c"Continue playing") } else if g.has_save() { word(c"Saves") } else { c"" };
                Words { title: g.name(), under: if how.is_empty() { under } else { under.add("  ·  ".as_bytes()).add(how.to_bytes()) } }
            }),
        }
    }
}

/// What a tap on the one in front does: it plays.
fn play(it: What) {
    unsafe {
        match it {
            What::Game(i) => {
                ui_play_game(i, games::waits(i));
            }
            What::Store => ui_go(S_STORE),
        }
    }
}
/// A tap on its name: more about it.
pub fn about_front() {
    let j = JUKE.get();
    match what(j.front) {
        What::Game(i) => unsafe { ui_show_game(i) },
        it => play(it),
    }
}

// ---------------------------------------------------------------- their pictures

#[derive(Clone, Copy)]
struct Slot {
    /// Which of the shelf, or -1.
    item: i32,
    side: usize,
    has_art: bool,
    tone: u32,
}
const NO_SLOT: Slot = Slot { item: -1, side: 0, has_art: false, tone: 0 };

/// The far memory, taken once.
#[repr(C)]
struct Far {
    out: [u16; PIXELS],
    art: [[u16; LETTER * LETTER]; SLOTS],
}
static FAR: Kept<*mut Far> = Kept::new(core::ptr::null_mut());
/// Only one of these lives at a time: every caller is done with it before it returns.
fn far() -> Option<&'static mut Far> {
    if FAR.get().is_null() {
        let far: *mut Far = unsafe { foil_big_alloc(core::mem::size_of::<Far>()) }.cast();
        FAR.set(far);
        unsafe { (*FALL.at()).set() };
    }
    unsafe { FAR.get().as_mut() }
}
static FALL: Kept<Fall> = Kept::new(Fall::NEW);
static LIGHT: Kept<Light> = Kept::new(Light::NEW);

fn color_of(item: i32) -> u32 {
    PASTELS[item as usize % PASTELS.len()]
}

/// The cover that is kept under its name, if it is here; else it is asked for.
fn art_of(it: What) -> Option<(*const u16, usize)> {
    unsafe {
        let kept = |file: *const c_char| {
            let p = ui_image_pixels(foil_art(file));
            (!p.is_null()).then_some((p, FOIL_ART_SIDE as usize))
        };
        match it {
            What::Game(i) => kept(games::all().nth(i as usize)?.at.file.as_ptr()),
            _ => None,
        }
    }
}

/// A large picture in ink, its light part white, in the middle of a pastel sleeve.
fn draw_face(face: Face, color: u32, out: &mut [u16]) {
    let (ground, ink) = (vinyl::plain(color), vinyl::plain(INK));
    out.fill(ground);
    let mut skip = face as usize * FACE * FACE;
    let mut at = 0;
    for pair in FACES.chunks_exact(2) {
        for _ in 0..pair[0] {
            if skip > 0 {
                skip -= 1;
                continue;
            }
            if at == FACE * FACE {
                return;
            }
            let (x, y) = (at % FACE + (LETTER - FACE) / 2, at / FACE + (LETTER - FACE) / 2);
            if let Some(to) = out.get_mut(y * LETTER + x) {
                let part = |a: u8| (a as u32 * 32 + 7) / 15;
                *to = vinyl::mix(vinyl::mix(ground, ink, part(pair[1] >> 4)), 0xffff, part(pair[1] & 15));
            }
            at += 1;
        }
    }
}

/// Puts the picture of one in a slot of its own. `far` is where the slots are.
fn load(j: &mut Juke, item: i32, far: &mut Far) {
    let held = j.slots.iter().position(|s| s.item == item);
    let at = held.unwrap_or_else(|| {
        // The one that stands farthest away gives way.
        let gone = |s: &Slot| if s.item < 0 { f32::MAX } else { away(j, s.item).abs() };
        (0..SLOTS).max_by(|&a, &b| gone(&j.slots[a]).total_cmp(&gone(&j.slots[b]))).unwrap_or(0)
    });
    let it = what(item);
    let to = &mut far.art[at];
    let color = color_of(item);
    if let Some((from, side)) = art_of(it) {
        let from = unsafe { core::slice::from_raw_parts(from, side * side) };
        to[..side * side].copy_from_slice(from);
        j.slots[at] = Slot { item, side, has_art: true, tone: stage::tone(from) };
        return;
    }
    if held.is_some() {
        return; // its letter is there already
    }
    match it {
        What::Store => draw_face(Face::Shop, color, to),
        _ => unsafe { ui_letter(to.as_mut_ptr(), LETTER as i32, words(it).title, color, INK) },
    }
    j.slots[at] = Slot { item, side: LETTER, has_art: false, tone: color };
}

// ---------------------------------------------------------------- how it moves

#[derive(Clone, Copy)]
struct Juke {
    obj: Obj,
    caption: Obj,
    title: Obj,
    under: Obj,
    count: i32,
    stamp: u32,
    slots: [Slot; SLOTS],
    /// Which one stands in the middle, how fast that changes, and where it is to come to rest.
    pos: f32,
    speed: f32,
    to: f32,
    front: i32,
    /// Since when the fan opens.
    opened: u32,
    light: [f32; 3],
    lit: u32,
    held: bool,
    moved: bool,
    down: f32,
    last: (f32, u32),
    sink: f32,
    came: u32,
    art: i32,
    still: bool,
}
const NEW: Juke = Juke {
    obj: Obj::NONE, caption: Obj::NONE, title: Obj::NONE, under: Obj::NONE, count: 0, stamp: u32::MAX,
    slots: [NO_SLOT; SLOTS], pos: 0.0, speed: 0.0, to: 0.0, front: 0, opened: 0, light: [0.0; 3], lit: u32::MAX,
    held: false, moved: false, down: 0.0, last: (0.0, 0), sink: 0.0, came: 0, art: -1, still: false,
};
static JUKE: Kept<Juke> = Kept::new(NEW);

fn ms() -> u32 {
    unsafe { lv_tick_get() }
}
fn since(then: u32) -> u32 {
    ms().wrapping_sub(then)
}
fn round(v: f32) -> i32 {
    if v < 0.0 { (v - 0.5) as i32 } else { (v + 0.5) as i32 }
}
fn wrap(j: &Juke, i: i32) -> i32 {
    i.rem_euclid(j.count.max(1))
}
/// How far one stands from the middle; in a ring, the shorter way round.
fn away(j: &Juke, item: i32) -> f32 {
    let d = item as f32 - j.pos;
    if j.count < RING {
        return d;
    }
    let n = j.count as f32;
    let d = d % n;
    if d > n / 2.0 { d - n } else if d < -n / 2.0 { d + n } else { d }
}
/// A little too far, and back.
fn over_back(t: f32) -> f32 {
    let u = t.clamp(0.0, 1.0) - 1.0;
    1.0 + 2.4 * u * u * u + 1.4 * u * u
}
/// How far the fan is open, and the key grown.
fn opening(j: &Juke) -> (f32, f32) {
    let t = since(j.opened) as f32;
    (over_back(t / OPEN_MS), if t < KEY_AT { 0.0 } else { over_back((t - KEY_AT) / KEY_MS) })
}

pub fn forget() {
    let mut j = JUKE.get();
    (j.obj, j.caption, j.title, j.under, j.held) = (Obj::NONE, Obj::NONE, Obj::NONE, Obj::NONE, false);
    JUKE.set(j);
}

fn stock(j: &mut Juke) {
    j.stamp = order();
    j.count = count();
    j.slots = [NO_SLOT; SLOTS];
    if j.count < RING {
        j.pos = j.pos.clamp(0.0, (j.count - 1) as f32);
    }
    j.to = round(j.pos) as f32;
    j.front = -1;
}

/// The name of the one in front, which comes up from below.
fn say(j: &mut Juke) {
    let w = words(what(j.front));
    let fit = |label: Obj, text: *const c_char, font: *const c_void, most: i32, y: i32| unsafe {
        lv_label_set_long_mode(label.0, LV_LABEL_LONG_MODE_DOTS);
        let wide = ui_text_width(text, font).min(most);
        lv_obj_set_size(label.0, wide + 2, lv_font_get_line_height(font));
        label.words(text);
        label.pos((seen_wide() - wide) / 2, y);
    };
    fit(j.title, w.title, bold(30), seen_wide() - 80, 0);
    fit(j.under, w.under.as_ptr(), plain(), seen_wide() - 80, 39);
    unsafe { ui_slide(j.caption.0, words_y() + 16, words_y(), 280) };
}

pub fn draw() {
    let mut j = JUKE.get();
    let Some(far) = far() else { return };
    parts::page(c"My games", Some(games::count()));
    let (t, root) = (theme(), Obj::root());
    GROUND.set(t.paper);
    let frame = root.plate(LEFT, top(), seen_wide(), TALL as i32, t.paper, 0);
    j.obj = Obj(unsafe { ui_canvas(frame.0, far.out.as_ptr(), WIDE as i32, TALL as i32) }).pos(-hidden(), 0);
    j.obj.flag(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_USER_3).unflag(LV_OBJ_FLAG_GESTURE_BUBBLE);
    for code in [LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST] {
        j.obj.on(code, touched, 0);
    }
    j.caption = root.plate(LEFT, words_y(), seen_wide(), 70, t.paper, 0).opacity(0);
    j.caption.press(t.paper, Do::Front.action(0)).opacity(0);
    j.title = j.caption.text(c"", bold(30), t.ink);
    j.under = j.caption.text(c"", plain(), t.quiet);
    if games::count() > 0 {
        let keys = root.row(8);
        parts::round(keys, fixed!(foil_icon_grid), Some(Do::Grid.action(1)));
        parts::round(keys, fixed!(foil_icon_save), Some(go(S_SAVES)));
        parts::corner(keys, lv::stage().page_w - EDGE, crate::frame::TOP);
    }
    (j.lit, j.held, j.sink) = (u32::MAX, false, 0.0);
    if j.stamp != order() {
        j.pos = 0.0;
        stock(&mut j);
    }
    j.pos = j.to;
    j.speed = 0.0;
    j.front = -1;
    j.opened = ms();
    if unsafe { ui_frozen() } {
        j.opened = ms().wrapping_sub(5000);
    }
    j.came = ms();
    j.still = false;
    settle_front(&mut j);
    for d in [0, 1, -1] {
        load_one(&mut j, d, far);
    }
    j.light = vinyl::split(front_tone(&j));
    paint(&mut j, far, false, core::ptr::null_mut());
    JUKE.set(j);
}

fn load_one(j: &mut Juke, d: i32, far: &mut Far) {
    let item = if j.count < RING { j.front + d } else { wrap(j, j.front + d) };
    if (0..j.count).contains(&item) && !j.slots.iter().any(|s| s.item == item) {
        load(j, item, far);
    }
}

fn settle_front(j: &mut Juke) {
    let front = if j.count < RING { round(j.pos).clamp(0, j.count - 1) } else { wrap(j, round(j.pos)) };
    if front != j.front {
        j.front = front;
        say(j);
    }
}
fn front_tone(j: &Juke) -> u32 {
    j.slots.iter().find(|s| s.item == j.front).map_or(color_of(j.front.max(0)), |s| s.tone)
}

extern "C" fn help(work: *mut c_void) {
    unsafe { (*work.cast::<Work>()).help() }
}

/// The colour it is drawn on.
static GROUND: Kept<u32> = Kept::new(0);

/// `glass`: the panel's own memory at the first pixel of the stage, or null to only draw the picture.
fn paint(j: &mut Juke, far: &mut Far, fast: bool, glass: *mut u16) {
    let ground = GROUND.get();
    let (fan, key) = opening(j);
    let mut sleeves = [Sleeve { pixels: None, side: 0, color: 0, away: 0.0, key: 0.0, sink: 0.0 }; SLOTS];
    let mut n = 0;
    let middle = round(j.pos);
    let around = if j.count < RING { 4 } else { 4.min((j.count - 1) / 2) };
    for i in middle - around..=middle + around {
        let item = if j.count < RING { i } else { wrap(j, i) };
        let real = i as f32 - j.pos;
        if !(0..j.count).contains(&item) || real.abs() > stage::REACH {
            continue;
        }
        let slot = j.slots.iter().position(|s| s.item == item);
        sleeves[n] = Sleeve {
            pixels: slot.map(|s| &far.art[s][..]),
            side: slot.map_or(0, |s| j.slots[s].side),
            color: color_of(item),
            away: real * fan,
            key: (1.0 - real.abs() * 2.0).max(0.0) * key,
            sink: if item == j.front { j.sink } else { 0.0 },
        };
        n += 1;
    }
    // Far ones first. While they lie on one pile it is still their place that counts.
    let sleeves = &mut sleeves[..n];
    sleeves.sort_unstable_by(|a, b| b.away.abs().total_cmp(&a.away.abs()));
    if fan < 0.02 {
        sleeves.sort_unstable_by(|a, b| a.key.total_cmp(&b.key));
    }
    let color = (j.light[0] as u32) << 16 | (j.light[1] as u32) << 8 | j.light[2] as u32;
    let light = unsafe { &mut *LIGHT.at() };
    if color != j.lit {
        light.set(ground, color);
        j.lit = color;
    }
    let scene = Scene { light, fall: unsafe { &*FALL.at() }, sleeves, ground, fast, key: vinyl::plain(lv::accent()) };
    let work = Work::new(scene, &mut far.out, glass);
    unsafe { port_both(Some(help), (&raw const work).cast_mut().cast()) };
}

/// One frame, when it is time for one. Called all the time while the games are on the glass.
pub fn tick() {
    let mut j = JUKE.get();
    if j.obj.is_none() || unsafe { port_revealing() } {
        // The fan waits until the page has opened.
        if !j.obj.is_none() && since(j.opened) < 2000 {
            j.opened = ms().wrapping_sub(OPEN_MS as u32 / 4);
            JUKE.set(j);
        }
        return;
    }
    if since(j.came) < if j.still { RESTING_MS } else { MOVING_MS } {
        return;
    }
    let Some(far) = far() else { return };
    let dt = (since(j.came) as f32 / 1000.0).min(0.05);
    j.came = ms();
    let mut moves = since(j.opened) < (KEY_AT + KEY_MS) as u32 + 60 || j.held;

    if !j.held && j.stamp != order() {
        stock(&mut j);
        moves = true;
    }
    if !j.held {
        for _ in 0..4 {
            let h = dt / 4.0;
            j.speed += (STIFF * (j.to - j.pos) - DAMP * j.speed) * h;
            j.pos += j.speed * h;
        }
        if (j.to - j.pos).abs() < 0.002 && j.speed.abs() < 0.02 {
            (j.pos, j.speed) = (j.to, 0.0);
        } else {
            moves = true;
        }
    }
    let sink = if j.held && !j.moved { 1.0 } else { 0.0 };
    if (sink - j.sink).abs() > 0.02 {
        j.sink += (sink - j.sink) * (dt * 22.0).min(1.0);
        moves = true;
    } else {
        j.sink = sink;
    }
    settle_front(&mut j);
    moves |= gather(&mut j, far);

    let to = vinyl::split(front_tone(&j));
    for (l, to) in j.light.iter_mut().zip(to) {
        if (to - *l).abs() > 1.5 {
            *l += (to - *l) * (dt * 6.0).min(1.0);
            moves = true;
        }
    }
    // At rest there is nothing to draw, once the last picture is done in full.
    if !moves && j.still {
        return JUKE.set(j);
    }
    j.still = !moves;
    unsafe {
        let glass = if is_tall() { core::ptr::null_mut() } else { port_glass_hold(stage_x(), top()) };
        paint(&mut j, far, moves, glass);
        if !glass.is_null() {
            port_glass_free(top(), TALL as i32);
        } else {
            lv_obj_invalidate(j.obj.0);
        }
    }
    JUKE.set(j);
}

/// Brings in one picture at a time, the nearest first. True when one came.
fn gather(j: &mut Juke, far: &mut Far) -> bool {
    for d in [0, 1, -1, 2, -2, 3, -3, 4, -4] {
        let item = if j.count < RING { j.front + d } else { wrap(j, j.front + d) };
        if (0..j.count).contains(&item) && !j.slots.iter().any(|s| s.item == item) {
            load(j, item, far);
            return true;
        }
    }
    let art = unsafe { foil_art_arrivals() };
    if art == j.art || j.held {
        return false;
    }
    // Covers came: those that wait for one look again, one each time.
    for s in 0..SLOTS {
        let slot = j.slots[s];
        if slot.item >= 0 && !slot.has_art {
            load(j, slot.item, far);
            if j.slots[s].has_art {
                return true;
            }
        }
    }
    j.art = art;
    false
}
// ---------------------------------------------------------------- the hand

/// Where the page begins on the glass.
fn stage_x() -> i32 {
    lv::stage().page_x + LEFT - hidden()
}
fn finger() -> (f32, f32) {
    let mut p = lv_point_t { x: 0, y: 0 };
    unsafe { lv_indev_get_point(lv_indev_active(), &mut p) };
    ((p.x - stage_x()) as f32, (p.y - top()) as f32)
}

unsafe extern "C" fn touched(e: *mut c_void) {
    let mut j = JUKE.get();
    if lv_event_get_target(e) != j.obj.0 {
        return;
    }
    let (x, y) = finger();
    match lv_event_get_code(e) {
        LV_EVENT_PRESSED => {
            // One that is caught in flight is held, not pressed.
            j.moved = j.speed.abs() > 0.6;
            (j.held, j.down, j.last, j.speed) = (true, x, (x, ms()), 0.0);
        }
        LV_EVENT_PRESSING if j.held => drag(&mut j, x),
        LV_EVENT_PRESSING => {}
        code => {
            j.held = false;
            if !j.moved && code == LV_EVENT_RELEASED {
                JUKE.set(j);
                return tap(j, x, y);
            }
            if since(j.last.1) > 70 {
                j.speed = 0.0;
            }
            let to = round(j.pos + j.speed * 0.18);
            // Thrown, it goes at least to the next one.
            let to = if j.speed.abs() > 1.2 && to == round(j.to) { to + if j.speed > 0.0 { 1 } else { -1 } } else { to };
            rest_at(&mut j, to);
        }
    }
    JUKE.set(j);
}

fn rest_at(j: &mut Juke, to: i32) {
    j.to = if j.count < RING { to.clamp(0, j.count - 1) } else { to } as f32;
    // A ring is wound back now and then, so that the numbers stay small.
    let n = j.count as f32;
    if j.count >= RING && j.to.abs() > n * 4.0 {
        let back = (j.to / n) as i32 as f32 * n;
        (j.to, j.pos) = (j.to - back, j.pos - back);
    }
}

/// The next one to the middle, for a hand that has arrows and no finger. False at the end of the row.
#[no_mangle]
extern "C" fn ui_tab_turn(by: i32) -> bool {
    let mut j = JUKE.get();
    let to = round(j.to) + by;
    if j.obj.is_none() || j.count < 2 || (j.count < RING && !(0..j.count).contains(&to)) {
        return false;
    }
    rest_at(&mut j, to);
    JUKE.set(j);
    true
}

fn drag(j: &mut Juke, x: f32) {
    if !j.moved {
        if (x - j.down).abs() < SLOP {
            return;
        }
        (j.moved, j.last) = (true, (x, ms()));
        return;
    }
    let took = since(j.last.1);
    let by = -(x - j.last.0) / PER_ITEM;
    // The chip has news only every 10 ms or so.
    if by == 0.0 && took < 30 {
        return;
    }
    j.last = (x, ms());
    // Past the end it follows only half way.
    let out = j.count < RING && ((j.pos < 0.0 && by < 0.0) || (j.pos > (j.count - 1) as f32 && by > 0.0));
    j.pos += if out { by * 0.35 } else { by };
    let speed = by * 1000.0 / took.max(4) as f32;
    j.speed += (speed - j.speed) * 0.6;
}

/// The one in front plays, any other comes to the middle.
fn tap(mut j: Juke, x: f32, y: f32) {
    let middle = round(j.pos);
    let mut found: Option<(i32, f32)> = None;
    for i in middle - 4..=middle + 4 {
        let away = i as f32 - j.pos;
        if (j.count < RING && !(0..j.count).contains(&i)) || away.abs() > stage::REACH || !stage::is_on(away, x, y) {
            continue;
        }
        if found.is_none_or(|f| away.abs() < f.1) {
            found = Some((i, away.abs()));
        }
    }
    let Some((i, far)) = found else { return };
    if far < 0.5 {
        return play(what(j.front));
    }
    rest_at(&mut j, i);
    JUKE.set(j);
}
