//! The record player one can put a hand on, on SOLO's page and on the home: turn the record and the song
//! goes with it, throw it and it spins, tap it to stop, lift the arm and set it down somewhere else.
//! The movement is SOLO's (turntable_motion.dart), the picture vinyl.rs, the sound core/solo_play.c.
//!
//! There is one player, however many screens show it: its pictures and where it stands outlive them.

use core::ffi::c_void;

use crate::c::*;
use crate::lv::*;
use crate::vinyl::{self, Arm, Plan, Scene, COVER, HIGHEST, PIXELS, SPAN, START};

/// 33 1/3 turns a minute, in degrees a second.
const TURNS: f32 = 200.0;
const FRAME_MS: u32 = 25;
/// A finger that went less than this only tapped.
const SLOP: f32 = 8.0;
const FASTEST: f32 = 9.0;
/// Set down no further than this before the first groove, the needle still finds it.
const NEAR: f32 = 5.0;
const OUT_MS: f32 = 300.0;
const EMPTY_MS: f32 = 90.0;
const IN_MS: f32 = 420.0;

#[derive(Clone, Copy, PartialEq)]
enum Grip { Nothing, Record, Arm }

#[derive(Clone, Copy)]
struct Deck {
    obj: Obj,
    size: usize,
    ground: u32,
    /// How far the record is turned, and how fast it turns, 1 being as it should.
    turned: f32,
    speed: f32,
    arm: f32,
    arm_speed: f32,
    lift: f32,
    /// What the arm was drawn as.
    drawn: (f32, f32),
    grip: Grip,
    /// The finger: where it came down, whether it went anywhere, where it was last and when.
    down: (f32, f32),
    moved: bool,
    last: f32,
    last_ms: u32,
    flick: f32,
    /// Which song lies on the platter, and since when it is being changed for another.
    song: u32,
    change: Option<u32>,
    came: u32,
    /// Where the needle was put, until the song is there too.
    put: Option<(f32, u32)>,
    still: bool,
}
const NEW: Deck = Deck {
    obj: Obj::NONE, size: 0, ground: 0, turned: 20.0, speed: 0.0, arm: 0.0, arm_speed: 0.0, lift: 0.0, drawn: (-1.0, 0.0), grip: Grip::Nothing,
    down: (0.0, 0.0), moved: false, last: 0.0, last_ms: 0, flick: 0.0, song: 0, change: None, came: 0, put: None, still: false,
};
static DECK: Kept<Deck> = Kept::new(NEW);

/// The far memory it draws in, taken once.
#[repr(C)]
struct Canvas {
    bed: [u16; PIXELS],
    record: [u16; PIXELS],
    out: [u16; PIXELS],
    arm: [u32; PIXELS],
    spans: [(u16, u16); HIGHEST],
}
static CANVAS: Kept<*mut Canvas> = Kept::new(core::ptr::null_mut());
/// Only one of these lives at a time: every caller is done with it before it returns.
fn canvas() -> Option<&'static mut Canvas> {
    if CANVAS.get().is_null() {
        CANVAS.set(unsafe { foil_big_alloc(core::mem::size_of::<Canvas>()) }.cast());
    }
    unsafe { CANVAS.get().as_mut() }
}

fn ms() -> u32 {
    unsafe { lv_tick_get() }
}
fn since(then: u32) -> u32 {
    ms().wrapping_sub(then)
}
fn number(n: &foil_solo_now_t) -> u32 {
    n.song.id.iter().take_while(|&&c| c != 0).fold(0, |all, &c| all.wrapping_mul(31).wrapping_add(c as u8 as u32))
}

/// A finger is on it: what it lies on must not be drawn anew.
pub fn is_held() -> bool {
    DECK.get().grip != Grip::Nothing
}
/// Where the needle would go down, while the arm is in the hand.
pub fn aimed_ms(n: &foil_solo_now_t) -> Option<i32> {
    let d = DECK.get();
    if d.grip == Grip::Arm { Some(place(d.arm, n)?) } else { None }
}
fn place(arm: f32, n: &foil_solo_now_t) -> Option<i32> {
    (arm >= START - NEAR).then(|| (((arm - START - 0.5) / SPAN).clamp(0.0, 1.0) * n.song.seconds as f32 * 1000.0) as i32)
}

/// How wide and high a player with a record this size is.
pub fn room(size: i32) -> (i32, i32) {
    let p = Plan::new(size as usize);
    (p.w as i32, p.h as i32)
}

/// Stands the player on a plate of the colour `ground`.
pub fn put(on: Obj, x: i32, y: i32, size: i32, ground: u32, n: &foil_solo_now_t) -> Obj {
    let Some(c) = canvas() else { return Obj::NONE };
    let mut d = DECK.get();
    let plan = Plan::new(size as usize);
    if d.size != size as usize || d.ground != ground {
        (d.size, d.ground) = (size as usize, ground);
        vinyl::bed(&plan, ground, &mut c.bed);
        vinyl::record(&plan, &mut c.record);
        c.arm.fill(0);
        c.spans.fill((0, 0));
        d.drawn.0 = -1.0;
    }
    if d.song == 0 {
        d.song = number(n);
    }
    if d.obj.is_none() && n.playing {
        // It ran while nobody looked: no need to set off now.
        (d.speed, d.arm) = (1.0, goal(&d, n));
    }
    let obj = Obj(unsafe { ui_canvas(on.0, c.out.as_ptr(), plan.w as i32, plan.h as i32) }).pos(x, y);
    obj.flag(LV_OBJ_FLAG_CLICKABLE).unflag(LV_OBJ_FLAG_GESTURE_BUBBLE);
    for code in [LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST, LV_EVENT_DELETE] {
        obj.on(code, touched, 0);
    }
    (d.obj, d.still, d.grip) = (obj, false, Grip::Nothing);
    DECK.set(d);
    paint(&mut d, n);
    DECK.set(d);
    obj
}

/// Where the arm belongs.
fn goal(d: &Deck, n: &foil_solo_now_t) -> f32 {
    if d.change.is_some() || !(n.playing || n.held) || n.song.seconds <= 0 {
        return if let Some((at, _)) = d.put { at } else { vinyl::REST };
    }
    START + SPAN * (n.ms as f32 / (n.song.seconds as f32 * 1000.0)).clamp(0.0, 1.0)
}

/// One frame, when it is time for one. Called all the time.
pub fn tick(n: &foil_solo_now_t) {
    let mut d = DECK.get();
    if d.obj.is_none() || since(d.came) < FRAME_MS {
        return;
    }
    let dt = (since(d.came) as f32 / 1000.0).min(0.05);
    d.came = ms();
    if d.put.is_some_and(|(_, when)| since(when) > 1500 || n.playing) {
        d.put = None;
    }
    let now = number(n);
    if now != d.song && d.change.is_none() && d.grip == Grip::Nothing {
        if d.song == 0 || now == 0 { d.song = now } else { d.change = Some(ms()) }
    }
    if n.held {
        d.speed = n.speed;
    } else if n.speed != 0.0 && n.speed != 1.0 {
        d.speed = n.speed; // thrown: as it sounds
    } else {
        // The motor: up to speed in 0.8 seconds, to rest in one.
        let to = if n.playing && !n.waiting { 1.0 } else { 0.0 };
        let most = dt / if to > d.speed { 0.8 } else { 1.0 };
        d.speed += (to - d.speed).clamp(-most, most);
    }
    if d.grip != Grip::Record {
        d.turned = (d.turned + d.speed * TURNS * dt) % 360.0;
    }
    let to = goal(&d, n);
    if d.grip != Grip::Arm {
        // A spring that goes a little past where it belongs.
        const STIFF: f32 = 70.0;
        const DAMP: f32 = 12.0;
        for _ in 0..4 {
            let h = dt / 4.0;
            d.arm_speed += (-STIFF * (d.arm - to) - DAMP * d.arm_speed) * h;
            d.arm += d.arm_speed * h;
        }
    }
    let up = if d.grip == Grip::Arm || (d.arm - to).abs() > 1.2 { 1.0 } else { 0.0 };
    d.lift += (up - d.lift) * (dt * 14.0).min(1.0);
    let moves = d.speed != 0.0 || d.grip != Grip::Nothing || d.change.is_some() || (d.arm - to).abs() > 0.02 || d.lift > 0.02;
    if moves || !d.still {
        paint(&mut d, n);
        unsafe { lv_obj_invalidate(d.obj.0) };
    }
    d.still = !moves;
    DECK.set(d);
}

/// The next look at it draws it again: a cover came.
pub fn stir() {
    DECK.set(Deck { still: false, ..DECK.get() });
}

/// How far out of its place the record is while it is changed. None when the platter is empty.
fn aside(d: &mut Deck, n: &foil_solo_now_t, wide: f32) -> Option<i32> {
    let Some(began) = d.change else { return (d.song != 0).then_some(0) };
    let t = since(began) as f32;
    if t < OUT_MS {
        let t = t / OUT_MS;
        return Some((-wide * t * t * t) as i32);
    }
    d.song = number(n);
    if t < OUT_MS + EMPTY_MS {
        return None;
    }
    let t = (t - OUT_MS - EMPTY_MS) / IN_MS;
    if t >= 1.0 {
        d.change = None;
        return Some(0);
    }
    // In from the other side, a little too far and back.
    let left = 1.0 - t;
    Some((wide * left * left * (left * 2.2 - 1.2)) as i32)
}

fn paint(d: &mut Deck, n: &foil_solo_now_t) {
    let Some(c) = canvas() else { return };
    let plan = Plan::new(d.size);
    if (d.arm - d.drawn.0).abs() > 0.08 || (d.lift - d.drawn.1).abs() > 0.05 {
        Arm { pixels: &mut c.arm, spans: &mut c.spans }.draw(&plan, d.arm, d.lift);
        d.drawn = (d.arm, d.lift);
    }
    let was = d.song;
    let aside = aside(d, n, plan.w as f32 + 20.0);
    // The cover of the song that goes is no longer at hand; its sleeve's colour is.
    let shows_new = was == number(n) || d.song == number(n);
    let label = if shows_new && n.song.cover { unsafe { ui_image_pixels(foil_solo_label(n.song.id.as_ptr())) } } else { core::ptr::null() };
    let cover = (!label.is_null()).then(|| unsafe { core::slice::from_raw_parts(label, COVER * COVER) });
    let sleeve = if shows_new { crate::solo::sleeve(n.song.id.as_ptr()) } else { BUTTER };
    let scene = Scene { bed: &c.bed, record: &c.record, arm: &c.arm, spans: &c.spans, cover, sleeve };
    vinyl::frame(&plan, &scene, d.turned, aside, &mut c.out);
}

// ---------------------------------------------------------------- the hand

/// Where the finger is, from the middle of the record; and on the picture itself.
fn finger(d: &Deck) -> ((f32, f32), (f32, f32)) {
    let plan = Plan::new(d.size);
    let mut p = lv_point_t { x: 0, y: 0 };
    let mut a = lv_area_t { x1: 0, y1: 0, x2: 0, y2: 0 };
    unsafe {
        lv_indev_get_point(lv_indev_active(), &mut p);
        lv_obj_get_coords(d.obj.0, &mut a);
    }
    let (x, y) = ((p.x - a.x1) as f32, (p.y - a.y1) as f32);
    ((x - plan.x, y - plan.y), (x, y))
}

/// Is this place where one takes hold of the arm rather than of the record?
fn on_arm(d: &Deck, at: (f32, f32)) -> bool {
    let plan = Plan::new(d.size);
    let near = |to: (f32, f32), r: f32| (at.0 - to.0) * (at.0 - to.0) + (at.1 - to.1) * (at.1 - to.1) < r * r;
    let tip = plan.tip(d.arm);
    // Half way up it is as good as the head.
    near(tip, 34.0) || near(((tip.0 + plan.px) / 2.0, (tip.1 + plan.py) / 2.0), 22.0) || at.0 > plan.px - 10.0
}

unsafe extern "C" fn touched(e: *mut c_void) {
    let mut d = DECK.get();
    let code = lv_event_get_code(e);
    if lv_event_get_target(e) != d.obj.0 {
        return; // one that is about to go, on a page that was left
    }
    match code {
        LV_EVENT_DELETE => {
            if d.grip == Grip::Record && d.moved {
                foil_solo_let_go(0.0);
            }
            (d.obj, d.grip) = (Obj::NONE, Grip::Nothing);
        }
        LV_EVENT_PRESSED => press(&mut d),
        LV_EVENT_PRESSING => drag(&mut d),
        _ => release(&mut d),
    }
    DECK.set(d);
}

fn press(d: &mut Deck) {
    let (from_middle, at) = finger(d);
    let r = d.size as f32 / 2.0;
    let on_record = from_middle.0 * from_middle.0 + from_middle.1 * from_middle.1 < r * r;
    d.grip = if d.song != 0 && on_arm(d, at) { Grip::Arm } else if on_record { Grip::Record } else { Grip::Nothing };
    (d.down, d.moved, d.flick, d.last_ms) = (at, false, 0.0, ms());
    d.last = vinyl::angle(from_middle.0, from_middle.1);
}

fn drag(d: &mut Deck) {
    let (from_middle, at) = finger(d);
    let (dx, dy) = (at.0 - d.down.0, at.1 - d.down.1);
    let began = !d.moved && dx * dx + dy * dy > SLOP * SLOP;
    match d.grip {
        Grip::Arm if d.moved || began => {
            d.moved = true;
            d.arm = Plan::new(d.size).arm_to(at.0, at.1);
            d.arm_speed = 0.0;
        }
        Grip::Record if d.moved || began => {
            if began {
                d.last = vinyl::angle(from_middle.0, from_middle.1);
                d.last_ms = ms();
                d.moved = unsafe { foil_solo_grab() };
                if !d.moved {
                    d.grip = Grip::Nothing;
                }
                return;
            }
            turn(d, from_middle);
        }
        _ => {}
    }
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
    // The chip has news only every 10 ms or so; a finger that stays is still after some of them.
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
    unsafe { foil_solo_turn(seconds, d.flick) };
}

fn release(d: &mut Deck) {
    let grip = core::mem::replace(&mut d.grip, Grip::Nothing);
    unsafe {
        let mut n = core::mem::MaybeUninit::<foil_solo_now_t>::zeroed();
        foil_solo_now(n.as_mut_ptr());
        let n = n.assume_init();
        match grip {
            Grip::Nothing => {}
            _ if !d.moved => {
                // A tap. With nothing on the platter it is the first song of the library.
                if n.song.id[0] != 0 {
                    foil_solo_toggle();
                } else if foil_solo_count() > 0 {
                    foil_solo_play(0);
                } else {
                    ui_app_show(&raw const ui_app_solo);
                }
            }
            Grip::Record => foil_solo_let_go(if since(d.last_ms) > 60 { 0.0 } else { d.flick }),
            Grip::Arm => match place(d.arm, &n) {
                Some(at) => {
                    d.put = Some((d.arm.max(START), ms()));
                    foil_solo_seek(at);
                    if !n.playing {
                        foil_solo_toggle();
                    }
                }
                None if n.playing => foil_solo_toggle(),
                None => {}
            },
        }
    }
    d.moved = false;
}
