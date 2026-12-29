//! The instruments and toys that are the round device's lock screens, as widgets. core/ui_face_art.c draws one in the
//! dots of that glass; here it is brought to the size there is, cut round, and the time is written over it.

use crate::airs;
use crate::c::*;
use crate::dash::Kind;
use crate::faces;
use crate::lv::*;
use crate::paper::Paper;
use crate::text::Text;
use crate::widgets::date_words;

/// How wide and high they are drawn.
const BASE: i32 = 466;
const MOST: usize = 16;
/// One of them moves on after so long, and between any two pictures there is time for the finger and the rest.
const EACH_MS: u32 = 66;
const LEAST_MS: u32 = 33;
/// From this size on there is room for more than the time.
const ROOMY: i32 = 300;

#[derive(Clone, Copy)]
struct Face {
    kind: Kind,
    obj: Obj,
    px: *mut u16,
    side: i32,
    card: u32,
    at: u32,
}
static FACES: Kept<[Option<Face>; MOST]> = Kept::new([None; MOST]);
/// Where they are drawn before they are brought to size, one after the other. Asked for once and kept.
static LARGE: Kept<*mut u16> = Kept::new(core::ptr::null_mut());
static NEXT: Kept<usize> = Kept::new(0);
/// When the last picture was done, and how long it is left at that.
static DONE: Kept<(u32, u32)> = Kept::new((0, 0));

pub fn forget() {
    FACES.set([None; MOST]);
}
pub fn drop(kind: Kind) {
    FACES.set(FACES.get().map(|f| f.filter(|f| f.kind != kind)));
}

pub fn put(b: Obj, kind: Kind, w: i32, h: i32) -> Action {
    let (Some(n), side) = (kind.art(), w.min(h) - 16) else { return go(S_CLOCK) };
    if let Some((obj, px)) = sheet(b, side, side) {
        obj.center();
        let face = Face { kind, obj, px: px.as_mut_ptr(), side, card: theme().card, at: unsafe { lv_tick_get() } };
        draw(&face);
        drop(kind);
        let mut all = FACES.get();
        if let Some(slot) = all.iter_mut().find(|f| f.is_none()) {
            *slot = Some(face);
        }
        FACES.set(all);
    }
    tell(b, n, side);
    go(S_CLOCK)
}

/// The time where it stands on that picture, and what else there is room for.
fn tell(b: Obj, n: i32, side: i32) {
    let (now, on) = (moment(), unsafe { &*ui_art_words(n) });
    let here = |v: i16| v as i32 * side / BASE;
    let hour = if unsafe { foil_settings.ampm } { (now.hour as i32 + 11) % 12 + 1 } else { now.hour as i32 };
    let part = |v: i32, digits| if now.set { Text::<8>::new().num(v, digits) } else { Text::new().add(b"--") };
    let font = bold(faces::near(here(on.size)));
    let row = b.row(2);
    row.text_at(part(hour, 1).as_ptr(), font, on.ink);
    row.text(c":", font, on.ink);
    row.text_at(part(now.minute as i32, 2).as_ptr(), font, on.second);
    row.align(LV_ALIGN_CENTER, 0, here(on.y));
    if n == ART_SKY as i32 {
        if let Some(air) = airs::now() {
            b.text_at(Text::<8>::new().num(air.temp, 1).add("°".as_bytes()).as_ptr(), bold(22), on.ink).align(LV_ALIGN_CENTER, 0, here(70));
        }
    }
    if side >= ROOMY && now.set {
        b.text_at(date_words(&now).as_ptr(), plain(), on.quiet).align(LV_ALIGN_CENTER, 0, here(on.day));
    }
}

fn draw(f: &Face) {
    let dots = (BASE * BASE) as usize;
    if LARGE.get().is_null() {
        LARGE.set(unsafe { foil_big_alloc(dots * 2) }.cast());
    }
    let (large, side) = (LARGE.get(), f.side as usize);
    // The sheet lives as long as its object, and only this thread draws here.
    let px = unsafe { core::slice::from_raw_parts_mut(f.px, side * side) };
    let mut p = Paper { px, w: side, h: side };
    if large.is_null() {
        return p.fill(f.card);
    }
    let Some(n) = f.kind.art() else { return };
    let seconds = unsafe { lv_tick_get() } % 3_600_000;
    unsafe { ui_art_paint(n, large, seconds as f32 / 1000.0 + 0.01) };
    shrink(unsafe { core::slice::from_raw_parts(large, dots) }, p.px, side);
    p.round(side as f32 / 2.0, f.card);
}
/// Each dot is the middle of the four that lie a quarter of its size from its own.
fn shrink(from: &[u16], to: &mut [u16], side: usize) {
    const ROOM: u32 = 0x07e0_f81f;
    let base = BASE as usize;
    let step = (base << 16) / side;
    let apart = |c: u16| (c as u32 | (c as u32) << 16) & ROOM;
    for (y, row) in to.chunks_exact_mut(side).enumerate() {
        let line = |at: usize| { let y = (at >> 16).min(base - 1); &from[y * base..(y + 1) * base] };
        let (up, down) = (line(y * step + step / 4), line(y * step + step * 3 / 4));
        let mut x = step / 4;
        for dot in row {
            let (a, b) = ((x >> 16).min(base - 1), ((x + step / 2) >> 16).min(base - 1));
            let sum = (apart(up[a]) + apart(up[b]) + apart(down[a]) + apart(down[b])) >> 2 & ROOM;
            *dot = (sum | sum >> 16) as u16;
            x += step;
        }
    }
}

/// One of those that are seen goes on, each in its turn.
pub fn tick() {
    let ms = unsafe { lv_tick_get() };
    let (done, rest) = DONE.get();
    if ms.wrapping_sub(done) < rest {
        return;
    }
    let (mut all, view) = (FACES.get(), crate::home::view());
    for i in (0..MOST).map(|i| (NEXT.get() + i) % MOST) {
        let Some(f) = &mut all[i] else { continue };
        let mut a = lv_area_t { x1: 0, y1: 0, x2: 0, y2: 0 };
        unsafe { lv_obj_get_coords(f.obj.0, &mut a) };
        if ms.wrapping_sub(f.at) < EACH_MS || a.y2 <= view.0 || a.y1 >= view.1 {
            continue;
        }
        draw(f);
        unsafe { lv_obj_invalidate(f.obj.0) };
        f.at = ms;
        let now = unsafe { lv_tick_get() };
        DONE.set((now, (now.wrapping_sub(ms) * 3 / 2).clamp(LEAST_MS, 200)));
        NEXT.set(i + 1);
        return FACES.set(all);
    }
}
