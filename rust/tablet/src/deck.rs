//! The record player one can put a hand on, on the page of the music and on the home, as it is in Solo: turn the
//! record and the song goes with it, throw it and it spins, tap it to stop, lift the arm and set it down somewhere
//! else, turn the dial, push the slider. For another song the record itself is changed.
//! The picture is vinyl.rs, the sound core/music_play.c.
//!
//! There is one player, however many screens show it: its pictures and where it stands outlive them.

use core::ffi::c_void;

use crate::c::*;
use crate::lv::*;
use crate::text::Text;
use crate::vinyl::{self, Arm, Disc, Flight, Guide, Moves, Plan, Scene, Tones, COVER, HIGHEST, PIXELS, SPAN, START, TALLEST, WIDEST};

/// 33 1/3 turns a minute, in degrees a second.
const TURNS: f32 = 200.0;
const FRAME_MS: u32 = 25;
/// A finger that went less than this only tapped.
const SLOP: f32 = 8.0;
const FASTEST: f32 = 9.0;
/// Set down no further than this before the first groove or behind it, the song starts at its beginning.
const NEAR: f32 = 5.0;
const BEHIND: f32 = 1.0;
/// Changing the record: the arm goes home, the old one flies out, the platter is empty, the new one comes.
const ARM_MS: f32 = 380.0;
const OUT_MS: f32 = 520.0;
const EMPTY_MS: f32 = 160.0;
const IN_MS: f32 = 760.0;
const RUMBLE_S: f32 = 0.35;

#[derive(Clone, Copy, PartialEq)]
enum Grip { Nothing, Record, Arm, Slider, Dial }

#[derive(Clone, Copy)]
struct Change {
    since: u32,
    /// To the next one the old record leaves to the left.
    onward: bool,
    landed: bool,
}

#[derive(Clone, Copy)]
struct Deck {
    obj: Obj,
    place: (i32, i32),
    /// How high it is on the glass.
    tall: usize,
    plan: Option<Plan>,
    ground: u32,
    /// Which of the beds that is.
    bed: usize,
    /// How far the record is turned, and how fast it turns, 1 being as it should.
    turned: f32,
    speed: f32,
    arm: f32,
    arm_speed: f32,
    lift: f32,
    lift_speed: f32,
    /// How high the arm was when its picture was made.
    drawn: f32,
    grip: Grip,
    /// The finger: where it came down, whether it went anywhere, where it was last and when.
    down: (f32, f32),
    moved: bool,
    last: f32,
    last_ms: u32,
    flick: f32,
    /// Where the finger points, and where the arm is that follows a slow finger only a little.
    points: f32,
    free: f32,
    fine: bool,
    snapped: bool,
    guide: f32,
    lamp: f32,
    dial: f32,
    /// Which song lies on the platter and where it is in the list, and what is printed on its label.
    song: u32,
    at: i32,
    /// Of which song, with a cover or not, and on what colour.
    face: Option<(u32, bool, u32)>,
    change: Option<Change>,
    came: u32,
    clock: f32,
    rumble: f32,
    was_down: bool,
    /// Where the needle was put, until the song is there too.
    put: Option<(f32, u32)>,
    still: bool,
    labels: [Obj; 3],
}
const NEW: Deck = Deck {
    obj: Obj::NONE, place: (0, 0), tall: 0, plan: None, ground: 0, bed: 0, turned: 20.0, speed: 0.0, arm: 0.0, arm_speed: 0.0, lift: 0.0, lift_speed: 0.0,
    drawn: -9.0, grip: Grip::Nothing, down: (0.0, 0.0), moved: false, last: 0.0, last_ms: 0, flick: 0.0, points: 0.0, free: 0.0, fine: false,
    snapped: false, guide: 0.0, lamp: 0.0, dial: -90.0, song: 0, at: 0, face: None, change: None, came: 0, clock: 0.0, rumble: RUMBLE_S,
    was_down: false, put: None, still: false, labels: [Obj::NONE; 3],
};
static DECK: Kept<Deck> = Kept::new(NEW);

/// What lies under everything that moves. It takes half a second to draw, so that of the home and that of the page are
/// both kept, and one more for the home while it is arranged.
#[repr(C)]
struct Bed {
    bare: [u16; PIXELS],
    shaded: [u16; PIXELS],
    light: [u8; vinyl::ROUND],
    way: [u8; vinyl::ROUND],
}
const BEDS: usize = 3;
/// Which of them is for what size and ground, and the one that was drawn last.
static MADE: Kept<([Option<(Plan, u32)>; BEDS], usize)> = Kept::new(([None; BEDS], 0));

fn bed_for(c: &mut Canvas, plan: Plan, ground: u32) -> usize {
    let (mut made, mut last) = MADE.get();
    if let Some(at) = made.iter().position(|m| *m == Some((plan, ground))) {
        return at;
    }
    last = (last + 1) % BEDS;
    made[last] = Some((plan, ground));
    MADE.set((made, last));
    let b = &mut c.beds[last];
    vinyl::bed(&plan, ground, &mut b.bare);
    vinyl::shaded(&plan, &b.bare, &mut b.shaded);
    vinyl::record(&plan, &mut b.light, &mut b.way);
    last
}

/// The far memory it draws in, taken once.
#[repr(C)]
struct Canvas {
    beds: [Bed; BEDS],
    out: [u16; PIXELS],
    /// That as the glass gets it, where its dots are not square.
    seen: [u16; WIDEST * TALLEST],
    arm: [u32; vinyl::ARM],
    face: [u16; COVER * COVER],
}
static CANVAS: Kept<*mut Canvas> = Kept::new(core::ptr::null_mut());
static TONES: Kept<Tones> = Kept::new(Tones::NEW);
/// Only one of these lives at a time: every caller is done with it before it returns.
fn canvas() -> Option<&'static mut Canvas> {
    if CANVAS.get().is_null() {
        CANVAS.set(unsafe { foil_big_alloc(core::mem::size_of::<Canvas>()) }.cast());
        unsafe { (*TONES.at()).set() };
    }
    unsafe { CANVAS.get().as_mut() }
}

fn ms() -> u32 {
    unsafe { lv_tick_get() }
}
fn since(then: u32) -> u32 {
    ms().wrapping_sub(then)
}
fn number(n: &foil_music_now_t) -> u32 {
    n.song.id.iter().take_while(|&&c| c != 0).fold(0, |all, &c| all.wrapping_mul(31).wrapping_add(c as u8 as u32))
}

/// A finger is on it: what it lies on must not be drawn anew.
pub fn is_held() -> bool {
    DECK.get().grip != Grip::Nothing
}
/// Where the needle would go down, while the arm is in the hand.
pub fn aimed_ms(n: &foil_music_now_t) -> Option<i32> {
    let d = DECK.get();
    if d.grip == Grip::Arm { place(d.arm, d.fine, n) } else { None }
}
fn place(arm: f32, fine: bool, n: &foil_music_now_t) -> Option<i32> {
    if arm < START - NEAR {
        return None;
    }
    let far = if arm <= START + if fine { 0.0 } else { BEHIND } { 0.0 } else { ((arm - START) / SPAN).min(1.0) };
    Some((far * n.song.seconds as f32 * 1000.0) as i32)
}

/// How much higher than wide a round thing has to be on this glass to be seen round, in thousandths.
pub fn shape() -> i32 {
    let dot = unsafe { ui_dot_shape() };
    if crate::frame::is_tall() { 1_000_000 / dot } else { dot }
}

fn plan_of(w: i32, h: i32) -> (Plan, i32) {
    let tall = h.min(HIGHEST as i32 * shape() / 1000);
    (Plan::new(w as usize, ((tall * 1000 + shape() / 2) / shape()) as usize), tall)
}
/// Draws what lies under a player of this size, so that its page comes at once when it is opened.
pub fn prepare((w, h): (i32, i32), ground: u32) {
    if let Some(c) = canvas() {
        bed_for(c, plan_of(w, h).0, ground);
    }
}

/// Stands the player in this box of a plate of the colour `ground`.
pub fn put(on: Obj, (x, y): (i32, i32), (w, h): (i32, i32), ground: u32, n: &foil_music_now_t) -> Obj {
    let Some(c) = canvas() else { return Obj::NONE };
    let mut d = DECK.get();
    let (plan, tall) = plan_of(w, h);
    if d.plan != Some(plan) || d.ground != ground {
        (d.plan, d.ground, d.drawn) = (Some(plan), ground, -9.0);
        d.bed = bed_for(c, plan, ground);
    }
    if d.song == 0 {
        (d.song, d.at) = (number(n), n.at);
    }
    if d.obj.is_none() && n.playing && d.change.is_none() {
        // It ran while nobody looked: no need to set off now.
        (d.speed, d.arm, d.lamp, d.dial, d.was_down) = (n.pitch, goal(&d, n), 1.0, 0.0, true);
    }
    let obj = Obj(unsafe { ui_canvas(on.0, if tall as usize == plan.h { &c.out[..] } else { &c.seen[..] }.as_ptr(), plan.w as i32, tall) }).pos(x, y);
    obj.flag(LV_OBJ_FLAG_CLICKABLE).unflag(LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_SCROLL_CHAIN);
    for code in [LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST, LV_EVENT_DELETE] {
        obj.on(code, touched, 0);
    }
    d.tall = tall as usize;
    (d.obj, d.place, d.still, d.grip, d.guide) = (obj, (x, y), false, Grip::Nothing, 0.0);
    d.labels = [accent(), PAPER, INK].map(|color| tag(obj, color));
    DECK.set(d);
    paint(&mut d, n);
    DECK.set(d);
    obj
}
const PAPER: u32 = 0xf6f4ef;
/// A small word on a pill, for the way of the needle.
fn tag(on: Obj, color: u32) -> Obj {
    let pill = on.plate(0, 0, 60, 22, color, PILL).unflag(LV_OBJ_FLAG_CLICKABLE).flag(LV_OBJ_FLAG_HIDDEN);
    pill.text(c"", bold(14), if color == INK { accent() } else { INK }).center();
    pill
}

/// Where the arm belongs.
fn goal(d: &Deck, n: &foil_music_now_t) -> f32 {
    if d.change.is_some() || !(n.playing || n.held) || n.song.seconds <= 0 {
        return if let (Some((at, _)), None) = (d.put, d.change) { at } else { vinyl::REST };
    }
    START + SPAN * (n.ms as f32 / (n.song.seconds as f32 * 1000.0)).clamp(0.0, 1.0)
}
/// A damped spring: where it is and how fast it goes.
fn spring(at: &mut f32, speed: &mut f32, to: f32, dt: f32, stiff: f32, damp: f32) {
    let steps = (dt * 240.0) as i32 + 1;
    let h = dt / steps as f32;
    for _ in 0..steps {
        *speed += (-stiff * (*at - to) - damp * *speed) * h;
        *at += *speed * h;
    }
}
fn toward(v: &mut f32, to: f32, by: f32) {
    *v += (to - *v).clamp(-by, by);
}

/// One frame, when it is time for one. Called all the time.
pub fn tick(n: &foil_music_now_t) {
    let mut d = DECK.get();
    if d.obj.is_none() {
        if d.change.is_some() {
            // Nobody looks any more: the new one simply lies there.
            (d.change, d.song, d.at) = (None, number(n), n.at);
            DECK.set(d);
            unsafe { foil_music_lift(false) };
        }
        return;
    }
    if since(d.came) < FRAME_MS || unsafe { port_revealing() } {
        return;
    }
    let dt = (since(d.came) as f32 / 1000.0).min(0.05);
    d.came = ms();
    d.clock = (d.clock + dt) % 1000.0;
    if d.put.is_some_and(|(_, when)| since(when) > 1500 || n.playing) {
        d.put = None;
    }
    let now = number(n);
    if now != d.song && d.change.is_none() && d.grip == Grip::Nothing {
        if d.song == 0 || now == 0 {
            (d.song, d.at) = (now, n.at);
        } else {
            d.change = Some(Change { since: ms(), onward: n.at >= d.at, landed: false });
            unsafe { foil_music_lift(true) };
        }
    }
    if n.held {
        d.speed = n.speed;
    } else if n.speed != 0.0 && n.speed != n.pitch {
        d.speed = n.speed; // thrown: as it sounds
    } else {
        // The motor: up to speed in 0.8 seconds, to rest in one.
        let to = if n.playing && !n.waiting && d.change.is_none() { n.pitch } else { 0.0 };
        let by = dt / if to > d.speed { 0.8 } else { 1.0 };
        toward(&mut d.speed, to, by);
    }
    if d.grip != Grip::Record {
        d.turned = (d.turned + d.speed * TURNS * dt) % 360.0;
    }
    let to = goal(&d, n);
    if d.grip != Grip::Arm {
        spring(&mut d.arm, &mut d.arm_speed, to, dt, 70.0, 12.05);
    }
    let up = if d.grip == Grip::Arm || (d.arm - to).abs() > 1.2 { 1.0 } else { 0.0 };
    spring(&mut d.lift, &mut d.lift_speed, up, dt, 260.0, 10.3);
    // The needle comes down, and the player trembles for a moment.
    let is_down = d.grip != Grip::Arm && d.lift < 0.25 && d.arm >= START - 0.5;
    if is_down && !d.was_down {
        d.rumble = 0.0;
    }
    d.was_down = is_down;
    let on = n.playing;
    toward(&mut d.lamp, on as i32 as f32, dt / 0.3);
    let dial = if on { 0.0 } else { -90.0 };
    d.dial += (dial - d.dial) * (dt * 11.0).min(1.0);
    let guide = (d.grip == Grip::Arm) as i32 as f32;
    toward(&mut d.guide, guide, dt / if guide > 0.0 { 0.14 } else { 0.36 });
    let moves = d.speed != 0.0 || d.grip != Grip::Nothing || d.change.is_some() || d.rumble < RUMBLE_S || d.guide > 0.0
        || (d.arm - to).abs() > 0.02 || d.lift.abs() > 0.01 || d.lift_speed.abs() > 0.05
        || d.lamp != on as i32 as f32 || (d.dial - dial).abs() > 0.5;
    if d.rumble < RUMBLE_S {
        d.rumble += dt;
        shake(&d);
    }
    if moves || !d.still {
        paint(&mut d, n);
        unsafe { lv_obj_invalidate(d.obj.0) };
        tags(&d, n);
    }
    d.still = !moves;
    DECK.set(d);
}

/// It trembles fast and is still again soon.
fn shake(d: &Deck) {
    let t = d.rumble;
    let much = if t < RUMBLE_S { 2.4 * (1.0 - t / RUMBLE_S) * (1.0 - t / RUMBLE_S) } else { 0.0 };
    let by = |rate: f32, part: f32| { let v = much * part * vinyl::sin(t * 360.0 * rate); (v + if v < 0.0 { -0.5 } else { 0.5 }) as i32 };
    d.obj.pos(d.place.0 + by(31.0, 1.0), d.place.1 + by(23.0, 0.6));
}

/// The next look at it draws it again: a cover came.
pub fn stir() {
    DECK.set(Deck { still: false, ..DECK.get() });
}

/// Where the record is while it is changed for another.
fn disc_now(d: &mut Deck, n: &foil_music_now_t) -> Disc {
    let Some(mut change) = d.change else { return Disc::Lies };
    let t = since(change.since) as f32 - ARM_MS;
    let side = if change.onward { 1.0 } else { -1.0 };
    let fly = |away: f32, lift: f32, to: f32| {
        Disc::Flies(Flight { x: 380.0 * away * to, y: -150.0 * vinyl::sin(180.0 * away.clamp(0.0, 1.0)), scale: 1.0 + 0.18 * lift, spin: -side * 540.0 * away })
    };
    if t < 0.0 {
        return Disc::Lies;
    }
    if t < OUT_MS {
        let t = t / OUT_MS;
        let up = 1.0 - (t * 3.0).min(1.0);
        return fly(t * t * t, 1.0 - up * up, -side);
    }
    if !change.landed {
        (d.song, d.at) = (number(n), n.at);
        change.landed = true;
        d.change = Some(change);
    }
    let t = t - OUT_MS;
    if t < EMPTY_MS {
        return Disc::Gone;
    }
    let t = (t - EMPTY_MS) / IN_MS;
    if t >= 1.0 {
        d.change = None;
        d.rumble = 0.0;
        unsafe { foil_music_lift(false) };
        return Disc::Lies;
    }
    // From the other side, a little too far and back.
    let u = t - 1.0;
    let near = 1.0 + 2.70158 * u * u * u + 1.70158 * u * u;
    let low = ((t - 0.7) / 0.3).clamp(0.0, 1.0);
    fly(1.0 - near, 1.0 - low * low, side)
}

/// What is printed on the label: the cover, or the first letter of the song on butter.
fn print(d: &mut Deck, n: &foil_music_now_t, to: &mut [u16; COVER * COVER]) {
    if d.song != number(n) {
        return; // that of the song that goes stays until its record is gone
    }
    let label = if n.song.cover { unsafe { ui_image_pixels(foil_music_label(n.song.id.as_ptr())) } } else { core::ptr::null() };
    let face = Some((d.song, !label.is_null(), accent()));
    if d.face == face {
        return;
    }
    d.face = face;
    if !label.is_null() {
        to.copy_from_slice(unsafe { core::slice::from_raw_parts(label, COVER * COVER) });
    } else if d.song == 0 {
        to.fill(vinyl::plain(accent()));
    } else {
        unsafe { ui_letter(to.as_mut_ptr(), COVER as i32, n.song.title.as_ptr(), accent(), INK) };
    }
}

fn paint(d: &mut Deck, n: &foil_music_now_t) {
    let (Some(c), Some(plan)) = (canvas(), d.plan) else { return };
    if (d.lift - d.drawn).abs() > 0.08 || (d.lift == 0.0 && d.drawn != 0.0) {
        Arm { pixels: &mut c.arm }.draw(&plan, d.lift);
        d.drawn = d.lift;
    }
    let disc = disc_now(d, n);
    print(d, n, &mut c.face);
    // A needle on a turning record is never quite still.
    let wave = |rate: f32, from: f32| vinyl::sin((360.0 * rate * d.clock + from) % 360.0);
    let wobble = 0.30 * wave(0.9, 0.0) + 0.16 * wave(2.3, 74.0) + 0.08 * wave(5.7, 23.0) + 0.14 * vinyl::sin(d.turned);
    let wobble = if n.playing && d.change.is_none() { wobble * (1.0 - d.lift).clamp(0.0, 1.0) * d.speed.abs().min(1.0) } else { 0.0 };
    let m = Moves {
        turned: d.turned,
        sway: 10.3 * vinyl::sin((d.clock * 40.1) % 360.0),
        shine: 0.55 + 0.45 * d.speed.abs().min(1.0),
        arm: d.arm + wobble,
        disc,
        guide: Guide { shown: d.guide, snapped: d.snapped },
        lamp: d.lamp,
        dial: d.dial,
        pitch: (n.pitch - 1.0) / FOIL_PITCH,
    };
    let bed = &c.beds[d.bed];
    let scene = Scene { bed: &bed.bare, shaded: &bed.shaded, light: &bed.light, way: &bed.way, tones: unsafe { &*TONES.at() }, arm: &c.arm, cover: &c.face };
    vinyl::frame(&plan, &scene, &m, &mut c.out);
    if d.tall != plan.h {
        vinyl::stretch(&c.out, plan.w, plan.h, &mut c.seen, d.tall);
    }
}
const FOIL_PITCH: f32 = 0.08;

/// The beginning, the end and where the needle is, in words beside its way.
fn tags(d: &Deck, n: &foil_music_now_t) {
    let Some(plan) = d.plan else { return };
    let is_shown = d.grip == Grip::Arm && plan.unit > 0.75;
    let say = |o: Obj, words: Text<24>, (x, y): (f32, f32), shown: bool| unsafe {
        if !shown {
            o.flag(LV_OBJ_FLAG_HIDDEN);
            return;
        }
        Obj(lv_obj_get_child(o.0, 0)).words(words.as_ptr());
        let wide = ui_text_width(words.as_ptr(), bold(14)) + 18;
        lv_obj_set_width(o.0, wide);
        o.pos(x as i32 - wide, y as i32 * shape() / 1000).unflag(LV_OBJ_FLAG_HIDDEN);
    };
    let clock = |ms: i32, tenths: bool| {
        let t = Text::<24>::new().num(ms / 60000, 1).add(b":").num(ms / 1000 % 60, 2);
        if tenths { t.add(b".").num(ms / 100 % 10, 1) } else { t }
    };
    let (start, end, tip) = (plan.tip(START), plan.tip(START + SPAN), plan.tip(d.arm));
    let whole = n.song.seconds * 1000;
    say(d.labels[0], clock(0, false), (start.0 + 30.0, start.1 + 14.0), is_shown);
    say(d.labels[1], clock(whole, false), (end.0 - 12.0, end.1 + 8.0), is_shown);
    let at = place(d.arm, d.fine, n);
    let on = is_shown && !d.snapped && d.arm >= START;
    say(d.labels[2], clock(at.unwrap_or(0), d.fine), (tip.0 - 14.0, tip.1 - 38.0), on);
}

// ---------------------------------------------------------------- the hand

/// Where the finger is, from the middle of the record; and on the picture itself.
fn finger(d: &Deck, plan: &Plan) -> ((f32, f32), (f32, f32)) {
    let mut p = lv_point_t { x: 0, y: 0 };
    let mut a = lv_area_t { x1: 0, y1: 0, x2: 0, y2: 0 };
    unsafe {
        lv_indev_get_point(lv_indev_active(), &mut p);
        lv_obj_get_coords(d.obj.0, &mut a);
    }
    let (x, y) = ((p.x - a.x1) as f32, ((p.y - a.y1) * 1000 / shape()) as f32);
    ((x - plan.x, y - plan.y), (x, y))
}

/// What is taken hold of here.
fn grip_at(d: &Deck, plan: &Plan, from_middle: (f32, f32), at: (f32, f32)) -> Grip {
    let (x, y) = plan.back(at.0, at.1);
    let near = |to: (f32, f32), r: f32| (at.0 - to.0) * (at.0 - to.0) + (at.1 - to.1) * (at.1 - to.1) < r * r;
    if x > vinyl::SLIDER.0 - 16.0 && y > vinyl::SLIDER.1 - 38.0 && plan.unit > 0.75 {
        return Grip::Slider;
    }
    if x < 52.0 && y > 292.0 {
        return Grip::Dial;
    }
    if d.song != 0 && ((x >= 268.0 && y < 256.0) || near(plan.tip(d.arm), 30.0)) {
        return Grip::Arm;
    }
    let r = 147.0 * plan.unit;
    if from_middle.0 * from_middle.0 + from_middle.1 * from_middle.1 < r * r { Grip::Record } else { Grip::Nothing }
}

unsafe extern "C" fn touched(e: *mut c_void) {
    let mut d = DECK.get();
    let code = lv_event_get_code(e);
    if lv_event_get_target(e) != d.obj.0 {
        return; // one that is about to go, on a page that was left
    }
    let Some(plan) = d.plan else { return };
    match code {
        LV_EVENT_DELETE => {
            if d.grip == Grip::Record && d.moved {
                foil_music_let_go(0.0);
            }
            (d.obj, d.grip) = (Obj::NONE, Grip::Nothing);
        }
        LV_EVENT_PRESSED => press(&mut d, &plan),
        LV_EVENT_PRESSING => drag(&mut d, &plan),
        _ => release(&mut d),
    }
    DECK.set(d);
}

fn press(d: &mut Deck, plan: &Plan) {
    let (from_middle, at) = finger(d, plan);
    d.grip = if d.change.is_some() { Grip::Nothing } else { grip_at(d, plan, from_middle, at) };
    (d.down, d.moved, d.flick, d.last_ms) = (at, false, 0.0, ms());
    d.last = if d.grip == Grip::Slider { at.1 } else { vinyl::angle(from_middle.0, from_middle.1) };
}

fn drag(d: &mut Deck, plan: &Plan) {
    let (from_middle, at) = finger(d, plan);
    let (dx, dy) = (at.0 - d.down.0, at.1 - d.down.1);
    let began = !d.moved && dx * dx + dy * dy > SLOP * SLOP;
    match d.grip {
        Grip::Arm if d.moved || began => {
            follow(d, plan.arm_to(at.0, at.1), began);
            d.moved = true;
        }
        Grip::Record if d.moved || began => {
            if began {
                d.last = vinyl::angle(from_middle.0, from_middle.1);
                d.last_ms = ms();
                d.moved = unsafe { foil_music_grab() };
                if !d.moved {
                    d.grip = Grip::Nothing;
                }
                return;
            }
            turn(d, from_middle);
        }
        Grip::Slider => {
            let by = (d.last - at.1) / (vinyl::SLIDES * plan.unit) * FOIL_PITCH;
            if by != 0.0 {
                d.moved = true;
                // It clicks into the middle, so that the song's own speed is found again.
                let to = d.flick + by;
                (d.last, d.flick) = (at.1, to);
                let mut n = core::mem::MaybeUninit::<foil_music_now_t>::zeroed();
                unsafe {
                    foil_music_now(n.as_mut_ptr());
                    let pitch = n.assume_init().pitch + to;
                    if (pitch - 1.0).abs() < 0.004 {
                        foil_music_pitch(1.0);
                    } else {
                        foil_music_pitch(pitch);
                        d.flick = 0.0;
                    }
                }
            }
        }
        _ => {}
    }
}

/// The arm comes to the finger at once and then goes with it; the slower the hand, the less.
fn follow(d: &mut Deck, points: f32, began: bool) {
    if began {
        (d.free, d.fine, d.snapped) = (points, false, false);
    } else {
        let took = since(d.last_ms).max(1) as f32 / 1000.0;
        let by = points - d.points;
        // The chip has news only every 10 ms or so; a finger that stays is still after some of them.
        if by == 0.0 && took < 0.04 {
            return;
        }
        let gain = (0.04 + 0.96 * ((by / took).abs() - 3.0) / 27.0).clamp(0.04, 1.0);
        if d.snapped && by > 0.0 {
            d.free = d.free.max(START);
        }
        d.free = (d.free + by * gain).clamp(vinyl::REST, vinyl::INMOST);
        if by != 0.0 {
            d.fine = gain < 0.5;
        }
    }
    (d.points, d.last_ms) = (points, ms());
    // Near the first groove it clicks into it.
    d.snapped = d.free >= START - NEAR && d.free <= START + if d.fine { 0.0 } else { BEHIND };
    d.arm = if d.snapped { START } else { d.free };
    d.arm_speed = 0.0;
}

fn turn(d: &mut Deck, from_middle: (f32, f32)) {
    let took = since(d.last_ms);
    let to = vinyl::angle(from_middle.0, from_middle.1);
    let mut by = to - d.last;
    if by > 180.0 {
        by -= 360.0;
    } else if by < -180.0 {
        by += 360.0;
    }
    if by == 0.0 && took < 40 {
        return;
    }
    (d.last, d.last_ms) = (to, ms());
    // Right in the middle the least movement would be a whole turn.
    if from_middle.0 * from_middle.0 + from_middle.1 * from_middle.1 < 144.0 {
        return;
    }
    let seconds = by / TURNS;
    let speed = (seconds * 1000.0 / took.max(4) as f32).clamp(-FASTEST, FASTEST);
    d.flick += (speed - d.flick) * 0.6;
    d.turned = (d.turned + by) % 360.0;
    unsafe { foil_music_turn(seconds, d.flick) };
}

fn release(d: &mut Deck) {
    let grip = core::mem::replace(&mut d.grip, Grip::Nothing);
    unsafe {
        let mut n = core::mem::MaybeUninit::<foil_music_now_t>::zeroed();
        foil_music_now(n.as_mut_ptr());
        let n = n.assume_init();
        match grip {
            Grip::Nothing => {}
            Grip::Slider => {
                if !d.moved && since(d.last_ms) < 400 {
                    foil_music_pitch(1.0); // a tap gives the song its own speed back
                }
            }
            _ if !d.moved => {
                // A tap. With nothing on the platter it is the first song of the library.
                if n.song.id[0] != 0 {
                    foil_music_toggle();
                } else if foil_music_count() > 0 {
                    foil_music_play(0);
                } else {
                    ui_app_show(&raw const ui_app_music);
                }
            }
            Grip::Dial => {}
            Grip::Record => foil_music_let_go(if since(d.last_ms) > 60 { 0.0 } else { d.flick }),
            Grip::Arm => match place(d.arm, d.fine, &n) {
                Some(at) => {
                    d.put = Some((d.arm.max(START), ms()));
                    foil_music_seek(at);
                    if !n.playing {
                        foil_music_toggle();
                    }
                }
                None if n.playing => foil_music_toggle(),
                None => {}
            },
        }
    }
    (d.moved, d.fine, d.snapped) = (false, false, false);
}
