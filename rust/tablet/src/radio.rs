//! The radio: the stations and the one that is tuned in, a portable in the tone of the theme, and the same on the home.
//! What is heard is core/radio.c, how it is drawn rust/paint/src/radio.rs.

use core::ffi::{c_char, c_void, CStr};

use crate::c::*;
use crate::dash::Kind;
use crate::frame::{is_tall, page_stage, EDGE, HEAD, TOP};
use crate::home::{holds_still, is_editing, Do};
use crate::juke::PASTELS;
use crate::lv::*;
use crate::music::SHELF as SHELF_W;
use crate::paper::Paper;
use crate::parts;
use crate::text::Text;
use paint::radio::{self as portable, Area, Look, Mark, Part, Place, Stock, Tone};
use paint::tuner::{nearest, Told, Tuner, TURN};
use paint::vinyl::angle;

/// What a press on the page does; `n` says with what.
#[derive(Clone, Copy)]
enum Key { Station, Star, Toggle, Back, Next, Shelf }
const KEYS: i32 = 8;
/// UI_RADIO_FIND of core/ui_kit.h.
const FIND: i32 = 1900;
impl Key {
    fn act(self, n: i32) -> Action {
        act(A_TOOL, self as i32 + n * KEYS)
    }
}

/// Which stations are listed: all, those with a star, or from here on those of one house.
static SHELF: Kept<i32> = Kept::new(0);
const STARRED: i32 = 1;
const HOUSES: i32 = 2;
static PUSHED: Kept<i32> = Kept::new(0);
/// The station the list was last brought to.
static FOLLOWED: Kept<i32> = Kept::new(-1);
static LIST: Kept<Obj> = Kept::new(Obj::NONE);
static SEEN: Kept<u32> = Kept::new(0);

pub fn now() -> foil_radio_now_t {
    let mut n = core::mem::MaybeUninit::<foil_radio_now_t>::zeroed();
    unsafe {
        foil_radio_now(n.as_mut_ptr());
        n.assume_init()
    }
}
fn stations() -> impl Iterator<Item = (i32, &'static foil_station_t)> {
    (0..unsafe { foil_station_count() }).filter_map(|i| Some((i, unsafe { foil_station(i).as_ref() }?)))
}
fn maker(s: &foil_station_t) -> &'static CStr {
    unsafe { CStr::from_ptr(s.maker) }
}
/// The houses in the order in which they come.
fn houses() -> impl Iterator<Item = &'static CStr> {
    // The one that was found elsewhere is of none of them.
    let found = c"found";
    stations().filter(move |&(i, s)| unsafe { CStr::from_ptr(s.key) } != found && (i == 0 || unsafe { foil_station(i - 1).as_ref() }.is_some_and(|before| maker(before) != maker(s)))).map(|(_, s)| maker(s))
}
fn color_of(s: &foil_station_t) -> u32 {
    PASTELS[houses().position(|h| h == maker(s)).unwrap_or(0) % PASTELS.len()]
}
fn is_starred(n: &foil_radio_now_t, i: i32) -> bool {
    n.stars >> i & 1 != 0
}
/// Everything that decides what is written, but not what moves.
fn stamp(n: &foil_radio_now_t) -> u32 {
    n.stars.wrapping_mul(0x9e37_79b1) ^ ((n.at as u32) << 3 | (n.playing as u32) << 2 | (n.waiting as u32) << 1 | n.failed as u32)
}
/// Where it is on the dial in Seoul, or that it is on none.
fn place_of(s: &foil_station_t) -> Text<24> {
    if s.mhz == 0 {
        return Text::new().add(word(c"Online only").to_bytes());
    }
    Text::new().num(s.mhz / 10, 1).add(b".").num(s.mhz % 10, 1).add(b" MHz")
}
/// What it is doing, and in which colour that is said.
fn doing(n: &foil_radio_now_t) -> (&'static CStr, u32) {
    let t = theme();
    if n.failed {
        (c"Could not play it", ALERT)
    } else if n.waiting {
        (c"Connecting", t.ink)
    } else if n.playing {
        (c"On air", t.good)
    } else {
        (c"Off", t.quiet)
    }
}

// ---------------------------------------------------------------- the needle

const MOST: usize = 32;
/// Behind the end of the scale those without a place in the air stand in a row, so far from each other.
const BEHIND: f32 = 1096.0;
const APART: f32 = 8.0;

/// Where each station is on the dial.
struct Spots {
    at: [f32; MOST],
    count: usize,
}
impl Spots {
    fn read() -> Spots {
        let mut s = Spots { at: [0.0; MOST], count: 0 };
        let mut behind = 0.0;
        for ((_, station), at) in stations().zip(&mut s.at) {
            *at = if station.mhz == 0 { BEHIND + APART * behind } else { station.mhz as f32 };
            behind += (station.mhz == 0) as i32 as f32;
            s.count += 1;
        }
        s
    }
    fn all(&self) -> &[f32] {
        &self.at[..self.count]
    }
    fn marks(&self) -> [Mark; MOST] {
        let mut marks = [Mark { at: -999.0, rgb: 0 }; MOST];
        for (((_, s), &at), m) in stations().zip(self.all()).zip(&mut marks) {
            *m = Mark { at, rgb: color_of(s) };
        }
        marks
    }
}

#[derive(Clone, Copy, PartialEq)]
enum Grip { Nothing, Knob, Window, Drum, Speaker, Back, Next, Rod, Body }

/// What a hand does with it, and how it moves by itself.
#[derive(Clone, Copy)]
struct Hand {
    tuner: Tuner,
    grip: Grip,
    /// Where the finger was, as an angle or as a place, and when.
    last: f32,
    last_ms: u32,
    came: (i32, i32),
    moved: bool,
    sway: f32,
    sway_speed: f32,
    look: Look,
    is_ready: bool,
}
static HAND: Kept<Hand> = Kept::new(Hand {
    tuner: Tuner::NEW,
    grip: Grip::Nothing,
    last: 0.0,
    last_ms: 0,
    came: (0, 0),
    moved: false,
    sway: 0.0,
    sway_speed: 0.0,
    look: Look::REST,
    is_ready: false,
});
/// The needle starts where it belongs, not at the end of the dial.
fn ready() -> Hand {
    let mut h = HAND.get();
    if !h.is_ready {
        h.tuner.at = Spots::read().at[now().at as usize % MOST];
        h.look.at = h.tuner.at;
        h.is_ready = true;
        HAND.set(h);
    }
    h
}

// ---------------------------------------------------------------- what is on the glass

const FRAME_MS: u32 = 33;
/// The numbers that are seen on the drum at once.
const NUMBERS: usize = 6;

#[derive(Clone, Copy)]
struct Sheet {
    obj: Obj,
    px: *mut u16,
    w: usize,
    h: usize,
}
impl Sheet {
    const NONE: Sheet = Sheet { obj: Obj::NONE, px: core::ptr::null_mut(), w: 0, h: 0 };
    /// Only while its object is there: gone() and forget() see to that.
    fn paper(&self) -> Paper<'static> {
        Paper { px: unsafe { core::slice::from_raw_parts_mut(self.px, self.w * self.h) }, w: self.w, h: self.h }
    }
}
#[derive(Clone, Copy)]
struct Shown {
    body: Sheet,
    at: Place,
    tone: Tone,
    /// Alone on its page, not one of many things on the home.
    is_page: bool,
    drum: Sheet,
    names: [Obj; MOST],
    /// Each with the number that is written on it.
    numbers: [(Obj, i32); NUMBERS],
    /// What is written beside it, which changes under the hand, and for which place it was written.
    name: Obj,
    place: Obj,
    told: i32,
    drawn: u32,
    fresh: bool,
}
const NOTHING: Shown = Shown {
    body: Sheet::NONE,
    at: Place { x: 0.0, y: 0.0, scale: 1.0, near: false },
    tone: Tone { ground: 0, body: 0, is_dark: false },
    is_page: false,
    drum: Sheet::NONE,
    names: [Obj::NONE; MOST],
    numbers: [(Obj::NONE, -1); NUMBERS],
    name: Obj::NONE,
    place: Obj::NONE,
    told: -1,
    drawn: 0,
    fresh: false,
};
static SHOWN: Kept<Shown> = Kept::new(NOTHING);

/// The screen is about to change: nothing on it may be touched any more.
pub fn forget() {
    SHOWN.set(NOTHING);
    LIST.set(Obj::NONE);
    let_go(true);
}
unsafe extern "C" fn gone(e: *mut c_void) {
    if SHOWN.get().body.obj.0 == lv_event_get_target(e) {
        SHOWN.set(NOTHING);
        let_go(true);
    }
}
fn tone_on(ground: u32) -> Tone {
    let light = (ground >> 16 & 255) * 3 + (ground >> 8 & 255) * 6 + (ground & 255);
    Tone { ground, body: accent(), is_dark: light < 1100 }
}
fn touches(o: Obj) {
    o.flag(LV_OBJ_FLAG_CLICKABLE).unflag(LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_SCROLL_CHAIN);
    for code in [LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST] {
        o.on(code, touched, 0);
    }
}
/// Dots that are never seen themselves, but drawn from. They outlast the screen they were made on: with every station the
/// page is built anew, and nothing about the portable is another then.
#[derive(Clone, Copy)]
struct Store {
    px: *mut u16,
    len: usize,
}
impl Store {
    const NONE: Store = Store { px: core::ptr::null_mut(), len: 0 };
    /// So many dots; none when there is no memory for them. True when they are the ones that were there.
    fn take(&mut self, len: usize) -> bool {
        if self.len == len {
            return true;
        }
        self.leave();
        self.px = unsafe { foil_big_alloc(len * 2) }.cast();
        self.len = if self.px.is_null() { 0 } else { len };
        false
    }
    fn leave(&mut self) {
        unsafe { foil_big_free(self.px.cast()) };
        *self = Store::NONE;
    }
    fn dots(&self) -> &'static mut [u16] {
        if self.len == 0 { &mut [] } else { unsafe { core::slice::from_raw_parts_mut(self.px, self.len) } }
    }
}
#[derive(Clone, Copy)]
struct Spare {
    /// What the portable keeps of itself, for this place on its sheet.
    room: Store,
    at: Place,
    stock: Stock,
    /// The drum without its lines, and in what light.
    bed: Store,
    lit: (Tone, usize, f32),
    /// What of it stands still, as it lies on its sheet: the longest part of drawing it. It stays when the radio goes,
    /// for the menu shows it every time it opens.
    face: Store,
    faced: (Place, Tone, f32, usize),
    seen: u32,
}
const NO_TONE: Tone = Tone { ground: 0, body: 0, is_dark: false };
static SPARE: Kept<Spare> = Kept::new(Spare { room: Store::NONE, at: NOTHING.at, stock: Stock::NEW, bed: Store::NONE, lit: (NO_TONE, 0, -1.0), face: Store::NONE, faced: (NOTHING.at, NO_TONE, 0.0, 0), seen: 0 });
/// So long after the last radio went from the glass the memory goes back.
const SPARE_MS: u32 = 1500;
fn tidy() {
    let mut k = SPARE.get();
    if k.room.len + k.bed.len == 0 {
        return;
    }
    let ms = unsafe { lv_tick_get() };
    if !SHOWN.get().body.obj.is_none() {
        k.seen = ms;
    } else if ms.wrapping_sub(k.seen) > SPARE_MS {
        k.room.leave();
        k.bed.leave();
    }
    SPARE.set(k);
}
fn put(on: Obj, from: (i32, i32), (w, h): (i32, i32), ground: u32, is_page: bool) {
    put_at(on, from, (w, h), Place::within(0.0, 0.0, w as f32, h as f32), ground, is_page);
}
/// The card is the portable itself from so near that only its speaker is seen, with its middle there and so large.
fn put_near(on: Obj, size: (i32, i32), (x, y): (i32, i32), r: i32) {
    put_at(on, (0, 0), size, Place::near(x as f32, y as f32, r as f32), theme().paper, false);
}
fn put_at(on: Obj, (x, y): (i32, i32), (w, h): (i32, i32), at: Place, ground: u32, is_page: bool) {
    let hand = ready();
    let Some((obj, px)) = sheet(on, w, h) else { return };
    obj.pos(x, y).on(LV_EVENT_DELETE, gone, 0);
    let body = Sheet { obj, px: px.as_mut_ptr(), w: w as usize, h: h as usize };
    let tone = tone_on(ground);
    let mut p = body.paper();
    if is_page || !is_editing() {
        touches(obj);
        if !is_page {
            holds_still(obj);
        }
    }
    SHOWN.set(Shown { body, at, tone, is_page, fresh: true, ..NOTHING });
    let mut k = SPARE.get();
    if !k.room.take(Stock::room(at)) || k.at != at {
        (k.at, k.stock) = (at, Stock::NEW);
    }
    let face = (at, tone, hand.look.sway, body.w);
    let is_there = k.face.take(body.w * body.h) && k.faced == face;
    if is_there {
        p.px.copy_from_slice(k.face.dots());
    } else {
        p.fill(ground);
        Stock::stand(&mut p, at, tone, hand.look);
        if k.face.len == p.px.len() {
            k.face.dots().copy_from_slice(p.px);
            k.faced = face;
        }
    }
    k.stock.wake(&mut p, at, tone, hand.look, &Spots::read().marks(), k.room.dots());
    if at.near {
        p.round(CARD as f32, ground);
    }
    k.seen = unsafe { lv_tick_get() };
    SPARE.set(k);
}

const DRUM_H: i32 = 104;
/// The fine dial. It belongs to the portable that was put there before.
fn put_drum(on: Obj, x: i32, y: i32, w: i32, ground: u32, touch: bool) {
    let mut s = SHOWN.get();
    let Some((obj, px)) = sheet(on, w, DRUM_H) else { return };
    if s.body.obj.is_none() {
        return;
    }
    obj.pos(x, y);
    s.drum = Sheet { obj, px: px.as_mut_ptr(), w: w as usize, h: DRUM_H as usize };
    s.tone.ground = ground;
    let tag = |font: *const c_void| {
        let l = obj.own_text(c"".as_ptr(), font, WHITE).flag(LV_OBJ_FLAG_HIDDEN);
        unsafe {
            lv_obj_set_width(l.0, TAG);
            lv_obj_set_style_text_align(l.0, LV_TEXT_ALIGN_CENTER, 0);
        }
        l
    };
    for ((_, station), name) in stations().zip(&mut s.names) {
        *name = tag(plain());
        name.words(station.maker);
    }
    s.numbers = core::array::from_fn(|_| (tag(bold(18)), -1));
    // The needle hangs before all of it, and throws a shade.
    let middle = w / 2;
    for (x, y, wide, tall, rgb) in [(middle + 1, 8, 4, DRUM_H - 16, 0x08080a), (middle - 2, 6, 4, DRUM_H - 12, portable::NEEDLE), (middle - 7, 4, 14, 5, portable::NEEDLE)] {
        obj.plate(x, y, wide, tall, rgb, 2).unflag(LV_OBJ_FLAG_CLICKABLE);
    }
    if touch {
        touches(obj);
    }
    s.fresh = true;
    SHOWN.set(s);
}
const TAG: i32 = 64;

fn dimmed(rgb: u32, much: f32) -> u32 {
    shade(rgb, (much.clamp(0.0, 1.0) * 100.0) as i32)
}
fn turn_drum(s: &mut Shown, look: &Look, spots: &Spots) {
    let w = s.drum.w as f32;
    let mut p = s.drum.paper();
    let mut k = SPARE.get();
    // While the light comes on or goes out, in steps: the lines and the letters over it do the rest.
    let glow = (look.glow * 8.0 + 0.5) as i32 as f32 / 8.0;
    let (was_there, light) = (k.bed.take(s.drum.w * s.drum.h), (s.tone, s.drum.w, glow));
    if k.bed.len == 0 {
        portable::drum_bed(&mut p, s.tone, look.glow);
    } else {
        if !was_there || k.lit != light {
            k.lit = light;
            portable::drum_bed(&mut Paper { px: k.bed.dots(), w: s.drum.w, h: s.drum.h }, s.tone, glow);
        }
        p.px.copy_from_slice(k.bed.dots());
    }
    SPARE.set(k);
    portable::drum_lines(&mut p, look.at, look.glow, &spots.marks()[..spots.count]);
    let lay = |l: Obj, seen: Option<(f32, f32)>, y: i32, rgb: u32| {
        let half = TAG as f32 / 2.0;
        match seen.filter(|&(x, _)| x > 22.0 && x < w - 22.0) {
            Some((x, round)) => {
                l.pos((x - half) as i32, y).ink(dimmed(rgb, round * round)).unflag(LV_OBJ_FLAG_HIDDEN);
            }
            None if unsafe { !lv_obj_has_flag(l.0, LV_OBJ_FLAG_HIDDEN) } => {
                l.flag(LV_OBJ_FLAG_HIDDEN);
            }
            None => {}
        }
    };
    let bright = 0.62 + 0.38 * look.glow;
    for (((_, station), &at), &l) in stations().zip(spots.all()).zip(&s.names) {
        let near = (1.0 - (at - look.at).abs() / 5.0).clamp(0.0, 1.0);
        // Under the needle nothing could be read, and there it stands beside the portable anyway.
        lay(l, portable::on_drum(w, look.at, at).filter(|&(x, _)| (x - w / 2.0).abs() > 24.0), 6, dimmed(color_of(station), bright.max(near)));
    }
    let first = (look.at / 10.0) as i32 - NUMBERS as i32 / 2 + 1;
    for number in first..first + NUMBERS as i32 {
        // A number stays on its label while it goes by: to write one costs more than to move it.
        let (l, written) = &mut s.numbers[number.rem_euclid(NUMBERS as i32) as usize];
        if *written != number {
            *written = number;
            l.words(Text::<8>::new().num(number, 1).as_ptr());
        }
        let is_there = (FOIL_DIAL_FROM as i32 / 10..=FOIL_DIAL_TO as i32 / 10).contains(&number);
        lay(*l, portable::on_drum(w, look.at, number as f32 * 10.0).filter(|_| is_there), 46, dimmed(0xf6f4ef, bright));
    }
    unsafe { lv_obj_invalidate(s.drum.obj.0) };
}

/// The words beside it follow the needle: what is there, or that there is nothing.
fn retell(s: &mut Shown, h: &Hand, spots: &Spots) {
    if s.name.is_none() || (!h.tuner.is_held && !h.tuner.is_loose && s.told < 0) {
        return;
    }
    let tenth = (h.tuner.at + 0.5) as i32;
    if tenth == s.told {
        return;
    }
    s.told = tenth;
    let here = nearest(spots.all(), h.tuner.at).filter(|&i| (spots.at[i] - h.tuner.at).abs() < 1.6).and_then(|i| unsafe { foil_station(i as i32).as_ref() });
    s.name.words(here.map_or(c"· · ·".as_ptr(), |s| unsafe { ui_word(s.name) }));
    if !s.place.is_none() {
        let on_scale = tenth <= FOIL_DIAL_TO as i32 + 6;
        let words = if on_scale { Text::<24>::new().num(tenth / 10, 1).add(b".").num(tenth % 10, 1).add(b" MHz") } else { Text::new().add(word(c"Online only").to_bytes()) };
        s.place.words(words.as_ptr());
    }
}

/// Only this part of a sheet goes to the glass once more.
fn show_again(s: Sheet, a: Area) {
    unsafe {
        let mut at = core::mem::zeroed::<lv_area_t>();
        lv_obj_get_coords(s.obj.0, &mut at);
        let part = lv_area_t { x1: at.x1 + a.x0, y1: at.y1 + a.y0, x2: at.x1 + a.x1 - 1, y2: at.y1 + a.y1 - 1 };
        lv_obj_invalidate_area(s.obj.0, &part);
    }
}

/// The needle has weight, the dial lights up, the speaker moves with what is heard and the antenna swings.
fn move_on() {
    let mut s = SHOWN.get();
    let ms = unsafe { lv_tick_get() };
    if s.body.obj.is_none() || ms.wrapping_sub(s.drawn) < FRAME_MS || unsafe { port_revealing() } {
        return;
    }
    let dt = (ms.wrapping_sub(s.drawn) as f32 / 1000.0).min(0.06);
    s.drawn = ms;
    let (n, spots) = (now(), Spots::read());
    let mut h = ready();
    let was_loose = h.tuner.is_loose;
    let told = h.tuner.step(dt, spots.all(), spots.at[n.at as usize % MOST]);
    if was_loose || h.tuner.is_held {
        unsafe { foil_radio_between(h.tuner.off(spots.at[n.at as usize % MOST])) };
    }
    if told.caught.is_some() {
        h.sway_speed += 60.0;
    }
    // The antenna: a thin rod on a spring.
    h.sway_speed += (-h.sway * 260.0 - h.sway_speed * 4.2) * dt.min(0.034);
    h.sway = (h.sway + h.sway_speed * dt.min(0.034)).clamp(-14.0, 5.0);
    if h.sway.abs() < 0.05 && h.sway_speed.abs() < 0.8 {
        (h.sway, h.sway_speed) = (0.0, 0.0);
    }
    let near = |v: f32, to: f32, by: f32| if (to - v).abs() < 0.01 { to } else { v + (to - v) * by };
    let down = |g: Grip| (h.grip == g) as i32 as f32;
    let was = h.look;
    h.look = Look {
        at: h.tuner.at,
        glow: near(was.glow, if n.waiting { 0.45 } else { n.playing as i32 as f32 }, 0.2),
        // While a hand turns the dial the speaker moves in every third picture: the eye is on the needle.
        beat: if h.tuner.is_held && ms / FRAME_MS % 3 != 0 {
            was.beat
        } else {
            near(was.beat, if h.grip == Grip::Speaker { -1.0 } else { (n.level as f32 / 70.0).min(1.0) }, 0.55)
        },
        sway: h.sway,
        keys: [near(was.keys[0], down(Grip::Back), 0.6), near(was.keys[1], down(Grip::Next), 0.6)],
    };
    HAND.set(h);
    knock(told);
    if h.look != was || s.fresh {
        let marks = spots.marks();
        let mut p = s.body.paper();
        if h.look.sway != was.sway {
            let foot = portable::rod(&mut p, s.at, s.tone, h.look.sway);
            show_again(s.body, Area { x0: 0, y0: 0, x1: s.body.w as i32, y1: foot as i32 });
        }
        let hurries = h.tuner.is_held || h.tuner.is_loose;
        let mut k = SPARE.get();
        let touched = k.stock.turn(&mut p, s.at, s.tone, (was, h.look), &marks[..spots.count], k.room.dots(), hurries);
        SPARE.set(k);
        touched.into_iter().flatten().for_each(|a| show_again(s.body, a));
        if !s.drum.obj.is_none() && (h.look.at != was.at || h.look.glow != was.glow || s.fresh) {
            turn_drum(&mut s, &h.look, &spots);
        }
        s.fresh = false;
    }
    retell(&mut s, &h, &spots);
    SHOWN.set(s);
}
fn knock(told: Told) {
    unsafe {
        if told.passed {
            foil_radio_notch();
        }
        if let Some(i) = told.caught {
            foil_radio_tune(i as i32);
        }
    }
}

// ---------------------------------------------------------------- the hand

unsafe extern "C" fn touched(e: *mut c_void) {
    let (s, code, target) = (SHOWN.get(), lv_event_get_code(e), lv_event_get_target(e));
    let is_drum = s.drum.obj.0 == target;
    if s.body.obj.is_none() || !(is_drum || s.body.obj.0 == target) {
        return;
    }
    let mut p = lv_point_t { x: 0, y: 0 };
    let mut a = lv_area_t { x1: 0, y1: 0, x2: 0, y2: 0 };
    lv_indev_get_point(lv_indev_active(), &mut p);
    lv_obj_get_coords(target, &mut a);
    let at = ((p.x - a.x1) as f32, (p.y - a.y1) as f32);
    match code {
        LV_EVENT_PRESSED => press(&s, is_drum, at, (p.x, p.y)),
        LV_EVENT_PRESSING => drag(&s, at, (p.x, p.y)),
        LV_EVENT_RELEASED => release(&s),
        _ => let_go(true),
    }
}
/// What the finger's place means for the grip it has.
fn reading(s: &Shown, grip: Grip, (x, y): (f32, f32)) -> f32 {
    match grip {
        Grip::Knob => {
            let (x, y) = s.at.from_knob(x, y);
            angle(x, y)
        }
        Grip::Window => s.at.read(x),
        _ => portable::off_drum(s.drum.w as f32, x),
    }
}
fn press(s: &Shown, is_drum: bool, at: (f32, f32), came: (i32, i32)) {
    let mut h = ready();
    let grip = if is_drum {
        Grip::Drum
    } else {
        match s.at.part(at.0, at.1) {
            Some(Part::Knob) => Grip::Knob,
            Some(Part::Window) => Grip::Window,
            Some(Part::Speaker) => Grip::Speaker,
            Some(Part::Back) => Grip::Back,
            Some(Part::Next) => Grip::Next,
            Some(Part::Rod) => Grip::Rod,
            _ => Grip::Body,
        }
    };
    (h.grip, h.came, h.moved) = (grip, came, false);
    (h.last, h.last_ms) = (reading(s, grip, at), unsafe { lv_tick_get() });
    if matches!(grip, Grip::Knob | Grip::Window | Grip::Drum) {
        // A hand on it stops it.
        (h.tuner.is_held, h.tuner.speed) = (true, 0.0);
    }
    if grip == Grip::Rod {
        h.sway_speed += 90.0;
    }
    HAND.set(h);
}
fn drag(s: &Shown, at: (f32, f32), p: (i32, i32)) {
    let mut h = HAND.get();
    h.moved |= (p.0 - h.came.0).abs() + (p.1 - h.came.1).abs() > 8;
    let ms = unsafe { lv_tick_get() };
    let took = ms.wrapping_sub(h.last_ms);
    let to = reading(s, h.grip, at);
    let by = match h.grip {
        Grip::Knob => {
            let mut by = to - h.last;
            by -= if by > 180.0 { 360.0 } else if by < -180.0 { -360.0 } else { 0.0 };
            let (x, y) = s.at.from_knob(at.0, at.1);
            // Right in the middle the least movement would be a whole turn.
            if x * x + y * y < 64.0 { 0.0 } else { by * TURN / 360.0 }
        }
        // The needle runs after the finger, and the drum goes with it.
        Grip::Window if h.moved => (to - h.tuner.at) * 0.45,
        Grip::Drum => h.last - to,
        _ => 0.0,
    };
    if !h.moved || (by == 0.0 && took < 40) {
        return HAND.set(h);
    }
    (h.last, h.last_ms) = (to, ms);
    if matches!(h.grip, Grip::Knob | Grip::Window | Grip::Drum) {
        let spots = Spots::read();
        let told = h.tuner.turn(by, took as f32 / 1000.0, spots.all());
        HAND.set(h);
        return knock(told);
    }
    HAND.set(h);
}
/// The hand is gone, or what it held is.
fn let_go(rested: bool) {
    let mut h = HAND.get();
    if h.tuner.is_held {
        let still = rested || unsafe { lv_tick_get() }.wrapping_sub(h.last_ms) > 70;
        h.tuner.let_go(still || h.grip == Grip::Window);
    }
    h.grip = Grip::Nothing;
    HAND.set(h);
}
fn release(s: &Shown) {
    let h = HAND.get();
    if !h.moved {
        let mut h = h;
        match h.grip {
            // A tap in the window or on the drum: the needle goes there, and the nearest station has it.
            Grip::Window => h.tuner.at = h.last,
            Grip::Drum => h.tuner.at += h.last,
            _ => {}
        }
        HAND.set(h);
    }
    let_go(false);
    if h.moved {
        return;
    }
    unsafe {
        match h.grip {
            Grip::Speaker => foil_radio_toggle(),
            Grip::Back => foil_radio_step(-1),
            Grip::Next => foil_radio_step(1),
            Grip::Body if !s.is_page => ui_app_show(&raw const ui_app_radio),
            _ => {}
        }
    }
}
fn is_held() -> bool {
    HAND.get().grip != Grip::Nothing
}

/// The arrow, or a square: what comes from the air cannot wait.
fn draw_toggle(key: Obj, playing: bool, side: i32) {
    if playing {
        key.plate(0, 0, side, side, INK, 5).unflag(LV_OBJ_FLAG_CLICKABLE).center();
    } else {
        key.icon(fixed!(foil_icon_play), INK).center();
    }
}

// ---------------------------------------------------------------- the page

#[no_mangle]
extern "C" fn ui_tab_radio() {
    page_stage();
    let n = now();
    SEEN.set(stamp(&n));
    let (page, t) = (stage(), theme());
    let tall = is_tall();
    // As the songs and their player lie, so that the one takes the place of the other.
    let left = EDGE + SHELF_W + 12;
    let deck = if tall { (EDGE, TOP, page.page_w - 2 * EDGE, 348) } else { (left, TOP, page.page_w - EDGE - left, page.page_h - 2 * TOP) };
    draw_deck(Obj::root().plate(deck.0, deck.1, deck.2, deck.3, t.card, CARD), deck.2, deck.3, &n);
    let (y, wide) = if tall { (TOP + deck.3 + 12, deck.2) } else { (TOP, SHELF_W) };
    draw_list((EDGE, y, wide, page.page_h - TOP - y), &n);
}

/// The portable with its station, its fine dial and its keys: one under the other, or side by side where it is wide.
fn draw_deck(on: Obj, w: i32, h: i32, n: &foil_radio_now_t) {
    let Some(s) = (unsafe { foil_station(n.at).as_ref() }) else { return };
    let t = theme();
    let is_flat = w > h;
    let picture = if is_flat { (278, 200) } else { (362, 260) };
    put(on, if is_flat { (20, 14) } else { ((w - picture.0) / 2, 14) }, picture, t.card, true);
    let (x, y, room) = if is_flat { (318, 20, w - 318 - 20) } else { (28, 284, w - 56) };
    let (state, ink) = doing(n);
    let beside = room - STAR - 10;
    let name = on.line(s.name, bold(if is_flat { 22 } else { 25 }), t.ink, x, y, if is_flat { room } else { beside });
    let row = y + if is_flat { 34 } else { 36 };
    star(on, n, n.at, t.line).pos(x + room - STAR, if is_flat { row + 2 } else { y + 6 });
    let place = on.line(place_of(s).as_ptr(), bold(18), t.quiet, x, row, 104);
    if is_flat {
        on.line(state.as_ptr(), plain(), ink, x, row + 28, beside);
    } else {
        on.line(state.as_ptr(), plain(), ink, x + 112, row - 1, beside - 112);
    }
    let drum = if is_flat { (20, h - DRUM_H - 16, w - 40) } else { (28, 362, w - 56) };
    put_drum(on, drum.0, drum.1, drum.2, t.card, true);
    let shown = SHOWN.get();
    SHOWN.set(Shown { name, place, ..shown });

    let (middle, at, large, small) = if is_flat { (x + room / 2, 176, 66, 50) } else { (w / 2, 518, 76, 56) };
    let side = |icon: Fixed, x: i32, key: Key| {
        on.plate(x - small / 2, at - small / 2, small, small, t.line, PILL).press(t.quiet, key.act(0)).icon(icon, t.ink).center();
    };
    let far = large / 2 + small / 2 + if is_flat { 10 } else { 24 };
    side(fixed!(foil_icon_back), middle - far, Key::Back);
    side(fixed!(foil_icon_next), middle + far, Key::Next);
    let play = on.plate(middle - large / 2, at - large / 2, large, large, accent(), PILL).press(accent_down(), Key::Toggle.act(0));
    draw_toggle(play, n.playing, large * 5 / 16);
}

const STAR: i32 = 44;
/// Between what it lies on and what is written on that: there, but not lit.
fn faint(on: u32) -> u32 {
    portable::blend(on, theme().quiet, if on == theme().card { 0.35 } else { 0.5 })
}
fn star(on: Obj, n: &foil_radio_now_t, i: i32, ground: u32) -> Obj {
    let k = on.plate(0, 0, STAR, STAR, ground, KEY_ROUND).press(theme().quiet, Key::Star.act(i));
    k.icon(fixed!(foil_icon_star), if is_starred(n, i) { accent() } else { faint(ground) }).center();
    k
}

/// Is it on the shelf that is looked at?
fn is_listed(n: &foil_radio_now_t, shelf: i32, i: i32, s: &foil_station_t) -> bool {
    match shelf {
        0 => true,
        STARRED => is_starred(n, i),
        _ => houses().nth((shelf - HOUSES) as usize).is_some_and(|h| h == maker(s)),
    }
}

fn draw_list((x, y, w, h): (i32, i32, i32, i32), n: &foil_radio_now_t) {
    const IN: i32 = 14;
    const ROW: i32 = 66;
    const CHIP: i32 = 44;
    let (t, shelf) = (theme(), SHELF.get());
    let card = Obj::root().plate(x, y, w, h, t.card, CARD);
    let listed = || stations().filter(|&(i, s)| is_listed(n, shelf, i, s));
    parts::heard(true, Some(listed().count() as i32), x, y);
    // The stations of the whole world: a page in front of this one (core/ui_app_radio_find.c).
    parts::on_card(|| {
        let keys = Obj::root().row(0);
        parts::round(keys, fixed!(foil_icon_search), Some(act(A_TOOL, FIND)));
        parts::corner(keys, x + w, y);
    });

    let count = HOUSES + houses().count() as i32;
    let pitch = (w - 2 * IN + 6) / count;
    for i in 0..count {
        let is_chosen = i == shelf;
        let (ground, ink) = if is_chosen { (accent(), INK) } else { (t.line, t.ink) };
        let k = card.plate(IN + i * pitch, HEAD, pitch - 6, CHIP, ground, KEY_ROUND).press(if is_chosen { accent_down() } else { t.quiet }, Key::Shelf.act(i));
        match i {
            0 => k.text(c"All", plain(), ink).center(),
            STARRED => k.icon(fixed!(foil_icon_star), ink).center(),
            _ => k.own_text(houses().nth((i - HOUSES) as usize).unwrap_or(c"").as_ptr(), plain(), ink).center(),
        };
    }

    let top = HEAD + CHIP + 10;
    if listed().next().is_none() {
        let words = card.text(c"Tap the star of a station\nand it gathers here", plain(), t.quiet);
        unsafe { lv_obj_set_style_text_align(words.0, LV_TEXT_ALIGN_CENTER, 0) };
        words.align(LV_ALIGN_CENTER, 0, top / 2);
        return;
    }
    let list = card.plate(IN, top, w - 2 * IN, h - top, t.card, 0).flag(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    unsafe {
        lv_obj_set_scroll_dir(list.0, LV_DIR_VER);
        lv_obj_set_scrollbar_mode(list.0, LV_SCROLLBAR_MODE_OFF);
        lv_obj_set_style_pad_bottom(list.0, IN, 0);
    }
    let wide = w - 2 * IN;
    for (row, (i, s)) in listed().enumerate() {
        let is_on = i == n.at;
        let ground = if is_on { t.line } else { t.card };
        let r = list.plate(0, row as i32 * ROW, wide, ROW - 6, ground, KEY_ROUND).press(t.line, Key::Station.act(i));
        let tile = r.plate(8, 7, 46, 46, color_of(s), KEY_ROUND).unflag(LV_OBJ_FLAG_CLICKABLE);
        if maker(s).is_empty() { tile.icon(fixed!(foil_icon_radio), INK).center() } else { tile.own_text(s.maker, bold(18), INK).center() };
        let room = wide - 68 - STAR - 14;
        r.line(s.name, bold(20), t.ink, 68, 7, room);
        let (words, ink) = doing(n);
        if is_on && (n.playing || n.failed) {
            r.line(words.as_ptr(), plain(), ink, 68, 33, room);
        } else {
            r.line(place_of(s).as_ptr(), plain(), t.quiet, 68, 33, room);
        }
        star(r, n, i, ground).pos(wide - STAR - 8, 8);
    }
    unsafe {
        lv_obj_update_layout(list.0);
        // The one that was just tuned in comes into sight.
        let mut to = PUSHED.get();
        if let Some(row) = listed().position(|(i, _)| i == n.at).filter(|_| FOLLOWED.replace(n.at) != n.at) {
            to = to.clamp((row as i32 + 1) * ROW - (h - top - IN), row as i32 * ROW);
        }
        lv_obj_scroll_to_y(list.0, to.min(lv_obj_get_scroll_bottom(list.0)).max(0), false);
    }
    LIST.set(list);
}

#[no_mangle]
extern "C" fn ui_tab_radio_key(key: i32) {
    let (what, about) = (key % KEYS, key / KEYS);
    let is = |k: Key| what == k as i32;
    let list = LIST.get();
    if !list.is_none() {
        PUSHED.set(unsafe { lv_obj_get_scroll_y(list.0) });
    }
    unsafe {
        if is(Key::Shelf) {
            SHELF.set(about);
            PUSHED.set(0);
        } else if is(Key::Station) {
            // The one that plays, once more: silence.
            if about == now().at { foil_radio_toggle() } else { foil_radio_play(about) }
        } else if is(Key::Star) {
            foil_radio_star(about);
        } else if is(Key::Toggle) {
            foil_radio_toggle();
        } else {
            foil_radio_step(if is(Key::Next) { 1 } else { -1 });
        }
    }
    again();
}

/// Called all the time, whatever is on the glass.
#[no_mangle]
extern "C" fn ui_tab_radio_tick(showing: bool) {
    move_on();
    tidy();
    // Nothing is taken away under a finger.
    if !showing || is_held() || HAND.get().tuner.is_loose || stamp(&now()) == SEEN.get() {
        return;
    }
    let list = LIST.get();
    if !list.is_none() {
        PUSHED.set(unsafe { lv_obj_get_scroll_y(list.0) });
    }
    again();
}

// ---------------------------------------------------------------- the widget on the home

pub fn widget_stamp() -> u32 {
    stamp(&now())
}
fn key_on(b: Obj, x: i32, y: i32, size: i32, ground: u32, down: u32, what: i32) -> Obj {
    let k = b.plate(x - size / 2, y - size / 2, size, size, ground, PILL);
    if is_editing() { k.unflag(LV_OBJ_FLAG_CLICKABLE) } else { k.press(down, Do::Radio.action(what)) }
}
fn keys_of(b: Obj, n: &foil_radio_now_t, x: i32, y: i32) {
    let t = theme();
    key_on(b, x - 72, y, 48, t.paper, t.line, 2).icon(fixed!(foil_icon_back), t.ink).center();
    draw_toggle(key_on(b, x, y, 60, accent(), accent_down(), 0), n.playing, 20);
    key_on(b, x + 72, y, 48, t.paper, t.line, 1).icon(fixed!(foil_icon_next), t.ink).center();
}
/// Its name, and under that where it is or what it is doing.
fn told(n: &foil_radio_now_t, s: &foil_station_t) -> (*const c_char, Text<24>, u32) {
    let (state, ink) = doing(n);
    if n.playing || n.failed { (s.name, Text::new().add(word(state).to_bytes()), ink) } else { (s.name, place_of(s), theme().quiet) }
}

pub fn widget(b: Obj, w: i32, h: i32) -> Action {
    let (t, n) = (theme(), now());
    let action = Do::Open.action(Kind::Radio as i32);
    let Some(s) = (unsafe { foil_station(n.at).as_ref() }) else { return action };
    let (name, under, ink) = told(&n, s);
    let ground = t.card;
    if w > 400 && h > 400 && w > h {
        // The stage of a tablet that stands: the portable and its words side by side, the fine dial under both.
        let wide = w * 11 / 20;
        put(b, (24, 18), (wide - 24, h - DRUM_H - 58), ground, false);
        put_drum(b, 24, h - DRUM_H - 22, w - 48, ground, !is_editing());
        let (x, room, top) = (wide + 22, w - wide - 22 - 20, (h - DRUM_H - 22) / 2 - 74);
        b.line(name, bold(26), t.ink, x, top, room);
        b.line(under.as_ptr(), plain(), ink, x, top + 38, room);
        keys_of(b, &n, x + room / 2, top + 116);
        return action;
    }
    if w > 400 && h > 400 {
        // On the stage: the portable, its station, its keys.
        let foot = 296;
        put(b, (28, 16), (w - 56, h - foot - 28), ground, false);
        put_drum(b, 24, h - 210, w - 48, ground, !is_editing());
        let words = |l: Obj| unsafe { lv_obj_set_style_text_align(l.0, LV_TEXT_ALIGN_CENTER, 0) };
        words(b.line(name, bold(26), t.ink, 28, h - foot, w - 56));
        words(b.line(under.as_ptr(), plain(), ink, 28, h - foot + 38, w - 56));
        keys_of(b, &n, w / 2, h - 54);
        return action;
    }
    // From here on the card is the portable itself, from so near that only its speaker is seen. A tap on that plays and
    // stops.
    let shy = portable::blend(INK, accent(), 0.28);
    if h < 200 && w < 400 {
        // The smallest: the speaker, and beside it whose station it is and where.
        let r = h / 2 - 12;
        put_near(b, (w, h), (r + 12, h / 2), r);
        let (x, room) = (2 * r + 24, w - 2 * r - 32);
        let short = if maker(s).is_empty() || room > 140 { s.name } else { s.maker };
        b.line(short, bold(22), INK, x, h / 2 - 32, room);
        let where_at: Text<8> = if s.mhz == 0 { Text::new().add(b"Net") } else { Text::new().num(s.mhz / 10, 1).add(b".").num(s.mhz % 10, 1) };
        b.line(where_at.as_ptr(), plain(), shy, x, h / 2 + 2, room);
        return action;
    }
    if w - h < 200 {
        put_near(b, (w, h), (w / 2, h / 2), w.min(h) * 44 / 100);
        return action;
    }
    // Beside it: what is tuned in, and let into the same front the fine dial to turn to another.
    let r = h.min(230) * 43 / 100;
    put_near(b, (w, h), (r + 16, h / 2), r);
    let (x, room) = (2 * r + 34, w - 2 * r - 34 - 18);
    let is_tall = h >= DRUM_H + 90;
    let top = if is_tall { h - DRUM_H - 20 } else { h - DRUM_H + 24 };
    if is_tall {
        b.line(name, bold(22), INK, x, (top - 58) / 2, room);
        b.line(under.as_ptr(), plain(), shy, x, (top - 58) / 2 + 30, room);
        b.plate(x - 6, top - 6, room + 12, DRUM_H + 12, 0x0b0b0e, 20).unflag(LV_OBJ_FLAG_CLICKABLE);
        put_drum(b, x, top, room, 0x0b0b0e, !is_editing());
    } else {
        // No room for the dial: the name, and the keys to the next.
        b.line(name, bold(26), INK, x, h / 2 - 36, room - 128);
        b.line(under.as_ptr(), plain(), shy, x, h / 2 + 2, room - 128);
        key_on(b, w - 106, h / 2, 48, INK, shy, 2).icon(fixed!(foil_icon_back), accent()).center();
        key_on(b, w - 46, h / 2, 48, INK, shy, 1).icon(fixed!(foil_icon_next), accent()).center();
    }
    action
}
pub fn widget_key(n: i32) {
    unsafe { if n == 0 { foil_radio_toggle() } else { foil_radio_step(if n == 1 { 1 } else { -1 }) } }
}
