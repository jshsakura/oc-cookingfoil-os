//! Widgets that move by themselves and answer a finger. Each has a sheet of its own, drawn again and again
//! while the board is looked at: by both cores, and from the sheet right onto the glass.

use core::ffi::c_void;
use core::sync::atomic::{AtomicUsize, Ordering};

use crate::airs;
use crate::c::*;
use crate::dash::Kind;
use crate::home::ground;
use crate::juke::PASTELS;
use crate::lv::*;
use crate::paper::Paper;

use crate::play::{self, Hand, Life, Look};
use crate::tank::{Marks, Shoal, Shown, Tank};
use crate::music;
use crate::text::Text;
use crate::view;

const FRAME_MS: u32 = 33;
/// After a pause nothing moves further than this at once.
const LONGEST_MS: u32 = 100;
const FLIGHT_MS: f32 = 900.0;
const MOST: usize = 12;

#[derive(Clone, Copy)]
struct Toy {
    kind: Kind,
    obj: Obj,
    px: *mut u16,
    w: i32,
    h: i32,
    look: Look,
    ground: u32,
    hand: Hand,
    /// What it landed on, and since when it flies; for those that are thrown.
    side: u32,
    thrown: u32,
    is_flying: bool,
    /// What is written on it once it lies still.
    label: Obj,
}
static TOYS: Kept<[Option<Toy>; MOST]> = Kept::new([None; MOST]);
static LAST: Kept<u32> = Kept::new(0);
/// Too large to be carried about. Only the one that draws the widget touches it, and no widget is there twice.
static LIFE: Alone<Life> = Alone(core::cell::UnsafeCell::new(Life::NEW));
static TANK: Alone<Tank> = Alone(core::cell::UnsafeCell::new(Tank::NEW));
struct Alone<T>(core::cell::UnsafeCell<T>);
unsafe impl<T> Sync for Alone<T> {}

pub fn forget() {
    crate::arts::forget();
    TOYS.set([None; MOST]);
}
/// This one is about to be taken off the glass.
pub fn drop(kind: Kind) {
    crate::arts::drop(kind);
    TOYS.set(TOYS.get().map(|t| t.filter(|t| t.kind != kind)));
}

/// Does a finger on it play with it? Then it does not turn the page, and only a finger that rests starts the arranging.
pub fn is_played(kind: Kind) -> bool {
    matches!(kind, Kind::Breath | Kind::Life | Kind::Stars | Kind::Eyes | Kind::Fish | Kind::Bars | Kind::Wind | Kind::Humid | Kind::Scene | Kind::Planets)
}
/// Such a one: only a short tap still opens what it stands for.
pub fn plays(b: Obj, action: Action) {
    b.flag(LV_OBJ_FLAG_CLICKABLE).unflag(LV_OBJ_FLAG_GESTURE_BUBBLE);
    b.on(LV_EVENT_SHORT_CLICKED, on_action, action.0 as usize);
    crate::home::holds_still(b);
}
unsafe extern "C" fn on_action(e: *mut c_void) {
    ui_on_action(e);
}

fn look() -> Look {
    let t = theme();
    Look { card: t.card, line: t.line, pastels: PASTELS }
}
fn keep(toy: Toy) {
    drop(toy.kind);
    let mut all = TOYS.get();
    if let Some(slot) = all.iter_mut().find(|t| t.is_none()) {
        *slot = Some(toy);
    }
    TOYS.set(all);
}
fn made(b: Obj, kind: Kind, w: i32, h: i32) -> Option<Toy> {
    let (obj, px) = sheet(b, w, h)?;
    obj.pos(0, 0);
    let was = TOYS.get().iter().flatten().find(|t| t.kind == kind).map_or(Hand::AWAY, |t| t.hand);
    Some(Toy { kind, obj, px: px.as_mut_ptr(), w, h, look: look(), ground: ground(), hand: was, side: 0, thrown: 0, is_flying: false, label: Obj::NONE })
}

/// Its sheet, over the whole widget, and its first picture.
pub fn put(b: Obj, kind: Kind, w: i32, h: i32) {
    let Some(toy) = made(b, kind, w, h) else { return };
    draw(&toy, &Now::read(0.0));
    keep(toy);
}
/// One that was thrown at `thrown` (0: never) and shows `side` when it has come down.
pub fn throw(b: Obj, kind: Kind, w: i32, h: i32, side: u32, thrown: u32) {
    let Some(toy) = made(b, kind, w, h) else { return };
    let is_flying = thrown != 0 && flown(thrown) < 1.0;
    let toy = Toy { side, thrown, is_flying, ..toy };
    draw(&toy, &Now::read(0.0));
    keep(toy);
}
/// `label` is seen when what was thrown lies still.
pub fn label(kind: Kind, label: Obj) {
    let mut all = TOYS.get();
    if let Some(toy) = all.iter_mut().flatten().find(|t| t.kind == kind) {
        toy.label = label;
        if toy.is_flying {
            label.flag(LV_OBJ_FLAG_HIDDEN);
        }
    }
    TOYS.set(all);
}
fn flown(since: u32) -> f32 {
    (unsafe { lv_tick_get() }.wrapping_sub(since) as f32 / FLIGHT_MS).min(1.0)
}

/// What is the same for all of them in one picture. Read before the other core helps.
struct Now {
    s: f32,
    dt: f32,
    seed: u32,
    finger: Option<(f32, f32)>,
    is_loud: bool,
    wind: f32,
    wet: f32,
    day: view::Day,
    date: i32,
}
impl Now {
    fn read(dt: f32) -> Now {
        let mut at = lv_point_t { x: 0, y: 0 };
        let (ms, is_down) = unsafe {
            let finger = lv_indev_get_next(core::ptr::null_mut());
            lv_indev_get_point(finger, &mut at);
            (lv_tick_get(), lv_indev_get_state(finger) == LV_INDEV_STATE_PRESSED)
        };
        let air = airs::now();
        Now {
            s: (ms % 3_600_000) as f32 / 1000.0,
            dt,
            seed: ms,
            finger: is_down.then_some((at.x as f32, at.y as f32)),
            is_loud: music::now().playing,
            wind: air.as_ref().map_or(4, |n| n.wind) as f32,
            wet: air.as_ref().map_or(0, |n| n.humidity) as f32 / 100.0,
            day: day(air.as_ref()),
            date: date(),
        }
    }
}

fn date() -> i32 {
    let now = moment();
    if now.set { crate::paper::day_number(unsafe { ui_year() }, now.month as i32, now.day as i32) } else { 20_815 }
}
/// What the view is told: noon and a clear sky until more is known.
fn day(air: Option<&foil_weather_t>) -> view::Day {
    let now = moment();
    let of = |minutes: i32, or: f32| if minutes > 0 { minutes as f32 / 60.0 } else { or };
    let sky = match air.map_or(SKY_CLEAR, |n| n.sky) {
        SKY_CLOUDY | SKY_PARTLY => view::Sky::Cloudy,
        SKY_FOG => view::Sky::Fog,
        SKY_RAIN => view::Sky::Rain,
        SKY_SNOW => view::Sky::Snow,
        SKY_STORM => view::Sky::Storm,
        _ => view::Sky::Clear,
    };
    view::Day {
        hour: if now.set { now.hour as f32 + now.minute as f32 / 60.0 } else { 12.0 },
        rise: of(air.map_or(0, |n| n.sunrise), 6.5),
        set: of(air.map_or(0, |n| n.sunset), 18.5),
        sky,
        wind: air.map_or(6, |n| n.wind).clamp(0, 40) as f32,
        moon: crate::paper::moon_age(date()),
    }
}

/// Where a widget is on the glass.
fn corner(o: Obj) -> (i32, i32) {
    let mut a = lv_area_t { x1: 0, y1: 0, x2: 0, y2: 0 };
    unsafe { lv_obj_get_coords(o.0, &mut a) };
    (a.x1, a.y1)
}

/// The share of both cores: whoever is free takes the next one.
struct Work {
    toys: [Option<Toy>; MOST],
    corners: [(i32, i32); MOST],
    /// Those that may be written onto the glass, being seen as a whole.
    whole: [bool; MOST],
    next: AtomicUsize,
    now: Now,
    /// The first pixel of the panel, the others lying before it; or null.
    glass: *mut u16,
    across: usize,
}
extern "C" fn help(work: *mut c_void) {
    let work = unsafe { &*work.cast::<Work>() };
    loop {
        let i = work.next.fetch_add(1, Ordering::Relaxed);
        let Some(toy) = work.toys.get(i) else { return };
        let Some(toy) = toy else { continue };
        draw(toy, &Now { finger: local(work.now.finger, work.corners[i]), ..work.now });
        if !work.glass.is_null() && work.whole[i] && !has_words(toy.kind) {
            show(toy, work.corners[i], work.glass, work.across);
        }
    }
}
fn local(finger: Option<(f32, f32)>, (x, y): (i32, i32)) -> Option<(f32, f32)> {
    finger.map(|(fx, fy)| (fx - x as f32, fy - y as f32))
}
/// From its sheet onto the glass, which stands on its head.
fn show(toy: &Toy, (x, y): (i32, i32), glass: *mut u16, across: usize) {
    let w = toy.w as usize;
    for row in 0..toy.h as usize {
        unsafe {
            let from = core::slice::from_raw_parts(toy.px.add(row * w), w);
            let to = glass.sub((y as usize + row) * across + x as usize + w - 1);
            let put = |part: core::ops::Range<usize>| {
                let mut to = to.add(w - part.end);
                for &c in from[part].iter().rev() {
                    to.write(c);
                    to = to.add(1);
                }
            };
            put(0..w);
        }
    }
}

/// Rows from `y` on, onto the glass whose corner is `glass`: it lies the other way round, its last dot first.
///
/// # Safety
/// The glass is held, and `px` is as wide as it.
pub unsafe fn onto_glass(glass: *mut u16, px: &[u16], w: usize, y: usize, (from, end): (usize, usize)) {
    for (i, row) in px.chunks_exact(w).enumerate() {
        let to = core::slice::from_raw_parts_mut(glass.sub((y + i) * w + end - 1), end - from);
        crate::paper::turned(to, &row[from..end]);
    }
}
/// One of the pictures without a finger, as large as the sheet; `as_if` it were another hour and weather.
pub fn scene(p: &mut Paper, kind: Kind, as_if: Option<(f32, view::Sky)>, dt: f32) {
    let now = Now::read(dt);
    let (hand, s) = (&Hand::AWAY, now.s);
    match kind {
        Kind::Planets => view::planets(p, now.date, hand, s),
        Kind::Stars => play::stars(p, hand, s),
        Kind::Fish => {
            let tank = unsafe { &mut *TANK.0.get() };
            tank.step(p.w as f32, p.h as f32, hand, s, dt);
            if let Some(kept) = Bed::of(p) {
                kept.lay(p, 0, tank, s, &Marks::ALL);
            }
        }
        _ => {
            let day = as_if.map_or(now.day, |(hour, sky)| view::Day { hour, sky, rise: 6.5, set: 18.5, ..now.day });
            view::view(p, &day, hand, s);
        }
    }
}

/// Is all of it seen? Only then it may be written onto the panel.
fn is_inside(toy: &Toy, (x, y): (i32, i32), (top, foot): (i32, i32)) -> bool {
    x >= 0 && y >= top && x + toy.w <= screen_size().0 && y + toy.h <= foot
}

pub fn tick() {
    let ms = unsafe { lv_tick_get() };
    let gone = ms.wrapping_sub(LAST.get());
    let mut all = TOYS.get();
    if gone < FRAME_MS || all.iter().flatten().next().is_none() {
        return;
    }
    LAST.set(ms);
    let now = Now::read(gone.min(LONGEST_MS) as f32 / 1000.0);
    let size = screen_size();
    let view = if crate::locks::is_on() { (0, size.1) } else { crate::home::view() };
    let mut whole = [false; MOST];
    let mut corners = [(0, 0); MOST];
    let mut moving = [None; MOST];
    let (mut top, mut foot) = (i32::MAX, 0);
    for (i, slot) in all.iter_mut().enumerate() {
        let Some(toy) = slot else { continue };
        let at = corner(toy.obj);
        // One that has been pushed out of sight rests.
        if at.1 + toy.h <= view.0 || at.1 >= view.1 || (!is_played(toy.kind) && !toy.is_flying) {
            continue;
        }
        whole[i] = is_inside(toy, at, view);
        let inside = |&(x, y): &(f32, f32)| x >= 0.0 && y >= 0.0 && x < toy.w as f32 && y < toy.h as f32;
        let finger = local(now.finger, at);
        // Once it is on it, it may leave and is still felt; one that came down elsewhere is not.
        let felt = if toy.hand.is_down { finger } else { finger.filter(inside).filter(|_| !WAS_DOWN.get()) };
        toy.hand = toy.hand.step(felt, now.dt);
        if toy.is_flying && flown(toy.thrown) >= 1.0 {
            toy.is_flying = false;
            if !toy.label.is_none() {
                toy.label.unflag(LV_OBJ_FLAG_HIDDEN);
            }
        }
        corners[i] = at;
        moving[i] = Some(*toy);
        (top, foot) = (top.min(at.1.max(0)), foot.max((at.1 + toy.h).min(size.1)));
    }
    WAS_DOWN.set(now.finger.is_some());
    TOYS.set(all);
    if foot == 0 {
        return;
    }
    let glass = unsafe { port_glass_hold(0, 0) };
    let work = Work { toys: moving, corners, whole, next: AtomicUsize::new(0), now, glass, across: size.0 as usize };
    unsafe { port_both(Some(help), (&raw const work).cast_mut().cast()) };
    if !glass.is_null() {
        unsafe { port_glass_free(top, foot - top) };
    }
    // Words on it are LVGL's: that draws those itself, and so all of them where there is no such glass, and
    // what has just come to rest, whose words were hidden.
    let is_landed = |t: &Toy| !is_played(t.kind) && !t.is_flying;
    for (toy, _) in moving.iter().zip(whole).filter_map(|(t, whole)| t.as_ref().map(|t| (t, whole))).filter(|(t, whole)| glass.is_null() || !whole || has_words(t.kind) || is_landed(t)) {
        unsafe { lv_obj_invalidate(toy.obj.0) };
    }
}
/// Was a finger on the glass in the picture before?
static WAS_DOWN: Kept<bool> = Kept::new(false);
fn has_words(kind: Kind) -> bool {
    matches!(kind, Kind::Wind | Kind::Humid)
}

/// What never moves in the tank and the pictures of its fish: drawn once, and kept while it is asked for in the same
/// size.
#[derive(Clone, Copy)]
pub struct Bed {
    px: *mut u16,
    w: usize,
    h: usize,
}
impl Bed {
    /// For a tank as large as `p`. Without room for it there is only water, and it is on `p`.
    fn of(p: &mut Paper) -> Option<Bed> {
        static KEPT: Kept<Bed> = Kept::new(Bed { px: core::ptr::null_mut(), w: 0, h: 0 });
        let (all, fish) = ((p.w * p.h).next_multiple_of(2), Shoal::room(p.w, p.h));
        let was = KEPT.get();
        if (was.w, was.h) == (p.w, p.h) && !was.px.is_null() {
            return Some(was);
        }
        unsafe { foil_big_free(was.px.cast()) };
        let bed = Bed { px: unsafe { foil_big_alloc(all * 2 + fish * 5) }.cast(), w: p.w, h: p.h };
        KEPT.set(bed);
        if bed.px.is_null() {
            p.fade(0x3fb6cf, 0x0a3a5e);
            return None;
        }
        let (px, mut shoal) = unsafe {
            (core::slice::from_raw_parts_mut(bed.px, all), Shoal { px: core::slice::from_raw_parts_mut(bed.px.add(all).cast(), fish), is: core::slice::from_raw_parts_mut(bed.px.add(all + 2 * fish).cast(), fish) })
        };
        shoal.is.fill(0); // the room comes as it was left
        shoal.px.fill(0);
        let much = Shoal::rough(p.w, p.h);
        let rough: *mut u16 = unsafe { foil_big_alloc(much * 2) }.cast();
        if !rough.is_null() {
            shoal.draw(p.w, p.h, unsafe { core::slice::from_raw_parts_mut(rough, much) });
            unsafe { foil_big_free(rough.cast()) };
        }
        Tank::bed(&mut Paper { px: &mut px[..p.w * p.h], w: p.w, h: p.h });
        Some(bed)
    }
    /// The tank on a strip of it from row `top` on. Any number of cores may do so at once.
    fn lay(&self, p: &mut Paper, top: usize, tank: &Tank, s: f32, marks: &Marks) {
        let (all, fish) = ((self.w * self.h).next_multiple_of(2), Shoal::room(self.w, self.h));
        // Nobody writes there after `of`.
        let (bed, px, is) = unsafe {
            (core::slice::from_raw_parts(self.px, all), core::slice::from_raw_parts(self.px.add(all).cast(), fish), core::slice::from_raw_parts(self.px.add(all + 2 * fish).cast(), fish))
        };
        for (from, to) in marks.runs(top, self.w) {
            for (row, bed) in p.px.chunks_exact_mut(self.w).zip(bed[top * self.w..].chunks_exact(self.w)) {
                row[from..to].copy_from_slice(&bed[from..to]);
            }
        }
        tank.draw(p, top, &Shown { px, is }, s);
    }
}
/// The tank as it is at one moment, to be drawn strip by strip.
#[derive(Clone, Copy)]
pub struct Swum {
    bed: Bed,
    s: f32,
    /// What is not as it was in the picture before.
    pub marks: Marks,
}
impl Swum {
    /// `p` is only taken when there is no room for the tank.
    /// `p` still has the picture before, unless `is_whole`.
    pub fn on(p: &mut Paper, dt: f32, is_whole: bool) -> Option<Swum> {
        static LAST: Kept<Marks> = Kept::new(Marks::ALL);
        let s = Now::read(dt).s;
        let tank = unsafe { &mut *TANK.0.get() };
        tank.step(p.w as f32, p.h as f32, &Hand::AWAY, s, dt);
        let now = tank.marks(s);
        let last = LAST.replace(now);
        Bed::of(p).map(|bed| Swum { bed, s, marks: if is_whole { Marks::ALL } else { now.with(last) } })
    }
    pub fn lay(&self, p: &mut Paper, top: usize) {
        self.bed.lay(p, top, unsafe { &*TANK.0.get() }, self.s, &self.marks);
    }
}

/// `now.finger` counts from the corner of the widget.
fn draw(toy: &Toy, now: &Now) {
    let (w, h) = (toy.w as usize, toy.h as usize);
    // The sheet lives as long as its object, and only one core draws it.
    let mut p = Paper { px: unsafe { core::slice::from_raw_parts_mut(toy.px, w * h) }, w, h };
    let (hand, look, s) = (&toy.hand, &toy.look, now.s);
    match toy.kind {
        Kind::Breath => play::breath(&mut p, hand, s),
        Kind::Life => play::life(&mut p, unsafe { &mut *LIFE.0.get() }, look, hand, now.finger.filter(|_| hand.is_down), now.seed, now.dt),
        Kind::Stars => play::stars(&mut p, hand, s),
        Kind::Scene => view::view(&mut p, &now.day, hand, s),
        Kind::Planets => view::planets(&mut p, now.date, hand, s),
        Kind::Eyes => play::eyes(&mut p, hand, now.finger, s),
        Kind::Fish => {
            let tank = unsafe { &mut *TANK.0.get() };
            tank.step(toy.w as f32, toy.h as f32, hand, s, now.dt);
            if let Some(kept) = Bed::of(&mut p) {
                kept.lay(&mut p, 0, tank, s, &Marks::ALL);
            }
        }
        Kind::Bars => play::bars(&mut p, look, hand, s, now.is_loud),
        Kind::Wind => play::wind(&mut p, look, hand, s, now.wind),
        Kind::Dice => play::dice(&mut p, look, toy.side, if toy.is_flying { flown(toy.thrown) } else { 1.0 }),
        Kind::Coin => play::coin(&mut p, look, toy.side == 0, if toy.is_flying { flown(toy.thrown) } else { 1.0 }),
        _ => play::water(&mut p, look, hand, s, now.wet),
    }
    p.round(CARD as f32, toy.ground);
}

/// What is written over those that tell something.
pub fn words(b: Obj, kind: Kind, w: i32, h: i32) -> Action {
    let t = theme();
    let Some(now) = airs::now() else { return airs::opens() };
    if kind == Kind::Humid {
        let words = Text::<8>::new().num(now.humidity, 1).add(b"%");
        crate::faces::told(b, w, h, words.as_ptr(), c"Humidity", WHITE, 0xdfeaf2);
    } else {
        let words = Text::<16>::new().num(now.wind, 1).add(b" km/h");
        if h > 170 {
            b.text_at(words.as_ptr(), bold(22), t.ink).align(LV_ALIGN_BOTTOM_MID, 0, -34);
            b.text(c"Wind", plain(), t.quiet).align(LV_ALIGN_BOTTOM_MID, 0, -11);
        } else {
            b.text(c"Wind", plain(), t.quiet).pos(16, 16);
            b.text_at(words.as_ptr(), bold(20), t.ink).align(LV_ALIGN_BOTTOM_LEFT, 16, -14);
        }
    }
    airs::opens()
}
