//! While the home is arranged nothing on it plays: each widget is drawn once, brought to the size it has there, and
//! from then on it is a picture that only has to be put somewhere. The pictures are kept until the arranging ends.

use crate::c::*;
use crate::dash::Kind;
use crate::lean;
use crate::lv::*;
use crate::moves::{span, Cut};
use core::ffi::{c_int, c_void};
use core::slice::{from_raw_parts, from_raw_parts_mut};
use core::sync::atomic::{AtomicUsize, Ordering};

type Size = (i32, i32);
/// A widget, or one of the keys that lie on all of them.
#[derive(Clone, Copy, PartialEq)]
pub enum What {
    Widget(Kind),
    Key(u8),
}
use What::*;
#[derive(Clone, Copy)]
pub struct Still {
    what: What,
    size: Size,
    /// Colours, where each row is solid, and how solid each pixel is.
    px: *mut u16,
}
/// All there are to pick from, and those on the board in the sizes they go through.
const MOST: usize = 200;
static KEPT: Afar<[Option<Still>; MOST]> = Afar::new();
/// The one that is being made, if it takes more than one picture of the glass.
static MAKING: Kept<Option<Making>> = Kept::new(None);

fn all() -> &'static mut [Option<Still>] {
    // One thread, and nobody holds on to it.
    KEPT.at([None; MOST]).map_or(&mut [], |k| unsafe { &mut *k })
}
fn place_of(what: What, to: Size) -> Option<&'static Option<Still>> {
    all().iter().find(|s| s.is_some_and(|s| s.what == what && s.size == to))
}
pub fn known(kind: Kind, to: Size) -> bool {
    place_of(Widget(kind), to).is_some()
}

/// A picture on its way: first the widget itself, beside the glass; then it is drawn, some rows at a time; then those
/// are brought to the size of the picture.
#[derive(Clone, Copy)]
struct Making {
    still: Still,
    full: Size,
    o: Obj,
    argb: *mut u32,
    drawn: i32,
    made: i32,
}
impl Making {
    fn begin(what: What, (w, h): Size, to: Size, show: impl FnOnce() -> Obj) -> Option<Making> {
        let n = (to.0 * to.1) as usize;
        let argb = unsafe { foil_big_alloc((w * h) as usize * 4) }.cast::<u32>();
        let px = unsafe { foil_big_alloc(3 * n + 4 * to.1 as usize) }.cast::<u16>();
        if argb.is_null() || px.is_null() {
            unsafe {
                foil_big_free(argb.cast());
                foil_big_free(px.cast());
            }
            return None;
        }
        Some(Making { still: Still { what, size: to, px }, full: (w, h), o: show(), argb, drawn: 0, made: 0 })
    }
    /// With `is_slow` its covers are unpacked on the side, and go_on() waits for them.
    fn of_widget(kind: Kind, full: Size, to: Size, is_slow: bool) -> Option<Making> {
        let wait = if is_slow { ui_art_here } else { ui_art_now };
        Making::begin(Widget(kind), full, to, || {
            // Beside the glass, so that nothing on it has to be drawn again.
            unsafe { wait(true) };
            let o = crate::home::draw_full(Obj::root(), kind, (-4000, 0, full.0, full.1));
            unsafe { wait(false) };
            o
        })
    }
    /// A little more of it. True when that was all.
    fn go_on(&mut self) -> bool {
        let (w, h) = self.full;
        if self.drawn < h {
            let rows = (h - self.drawn).min(24);
            unsafe { ui_look_rows(self.o.0, self.argb, w, h, self.drawn, rows) };
            self.drawn += rows;
            return false;
        }
        let rows = (self.still.size.1 - self.made).min(48);
        let work = Work { of: self, next: AtomicUsize::new(self.made as usize), end: (self.made + rows) as usize };
        unsafe { port_both(Some(make_rows), (&raw const work).cast_mut().cast()) };
        self.made += rows;
        self.made == self.still.size.1
    }
    fn finish(mut self) {
        while !self.go_on() {}
        self.end(true);
    }
    fn end(self, is_done: bool) {
        unsafe {
            lv_obj_delete(self.o.0);
            foil_big_free(self.argb.cast());
        }
        if let Widget(_) = self.still.what {
            crate::home::forget_players();
        }
        match all().iter_mut().find(|s| s.is_none()) {
            Some(free) if is_done => *free = Some(self.still),
            _ => unsafe { foil_big_free(self.still.px.cast()) },
        }
    }
}
struct Work<'a> {
    of: &'a Making,
    next: AtomicUsize,
    end: usize,
}
unsafe extern "C" fn make_rows(work: *mut c_void) {
    let work = &*work.cast::<Work>();
    let (m, (w, h)) = (work.of, work.of.full);
    let (tw, th) = (m.still.size.0 as usize, m.still.size.1 as usize);
    let from = from_raw_parts(m.argb, (w * h) as usize);
    loop {
        let y = work.next.fetch_add(1, Ordering::Relaxed);
        if y >= work.end {
            return;
        }
        // No two cores ever have the same row.
        let (colors, spans, solid) = m.still.parts();
        let solid = from_raw_parts_mut(solid.add(y * tw), tw);
        lean::shrink(from, (w as usize, h as usize), from_raw_parts_mut(colors.add(y * tw), tw), solid, (tw, th), y);
        *spans.add(y) = span(solid);
    }
}

/// The widget as it is at `size`, drawn as large as `to`, is there at once.
pub fn make(kind: Kind, size: Size, to: Size) -> bool {
    if !known(kind, to) {
        drop_making();
        if let Some(m) = Making::of_widget(kind, size, to, false) {
            m.finish();
        }
    }
    known(kind, to)
}
/// The same a little at a time, no longer than so many ms at once but for its beginning. True when there is no more to do.
pub fn make_slowly(kind: Kind, size: Size, to: Size, ms: u32) -> bool {
    if known(kind, to) {
        return true;
    }
    if MAKING.get().is_some_and(|m| m.still.what != Widget(kind) || m.still.size != to) {
        drop_making();
    }
    let Some(mut m) = MAKING.replace(None) else {
        let m = Making::of_widget(kind, size, to, true);
        MAKING.set(m);
        return m.is_none();
    };
    if m.drawn == 0 && unsafe { ui_art_comes(m.o.0) } {
        MAKING.set(Some(m));
        return false;
    }
    let began = unsafe { lv_tick_get() };
    while unsafe { lv_tick_get() }.wrapping_sub(began) < ms {
        if m.go_on() {
            // To put it on the glass is the work of the next time.
            m.end(true);
            return false;
        }
    }
    MAKING.set(Some(m));
    false
}
pub fn drop_making() {
    if let Some(m) = MAKING.replace(None) {
        m.end(false);
    }
}
/// The screen goes, and what was drawn beside the glass with it.
pub fn forget() {
    if let Some(m) = MAKING.replace(None) {
        unsafe {
            foil_big_free(m.argb.cast());
            foil_big_free(m.still.px.cast());
        }
    }
}

impl Still {
    fn parts(&self) -> (*mut u16, *mut [u16; 2], *mut u8) {
        let n = (self.size.0 * self.size.1) as usize;
        let spans = unsafe { self.px.add(n) }.cast::<[u16; 2]>();
        (self.px, spans, unsafe { spans.add(self.size.1 as usize) }.cast())
    }
    fn cut(&self) -> Cut<'_> {
        let (w, h) = (self.size.0 as usize, self.size.1 as usize);
        let (colors, spans, solid) = self.parts();
        unsafe { Cut { colors: from_raw_parts(colors, w * h), solid: from_raw_parts(solid, w * h), spans: from_raw_parts(spans, h), size: (w, h) } }
    }
}
/// The picture of that size on `b`. It can be given any other size there.
pub fn on(b: Obj, kind: Kind, size: Size) -> Obj {
    lay(b, Widget(kind), size)
}
/// A key as `show` draws it beside the glass: drawn once, a picture on every card.
pub fn key(b: Obj, n: u8, side: i32, show: impl FnOnce(Obj)) {
    let size = (side, side);
    if place_of(Key(n), size).is_none() {
        let made = Making::begin(Key(n), size, size, || {
            let o = Obj::root().plate(-4000, 0, side, side, 0, 0).opacity(0);
            show(o);
            o
        });
        if let Some(m) = made {
            m.finish();
        }
    }
    lay(b, Key(n), size);
}
fn lay(b: Obj, what: What, size: Size) -> Obj {
    let of = place_of(what, size).map_or(core::ptr::null(), |s| &raw const *s);
    Obj(unsafe { ui_rows(b.0, size.0, size.1, Some(draw), of.cast()) })
}

/// One strip of it: both cores take its rows by turns.
struct Strip<'a> {
    cut: Cut<'a>,
    to: *mut u16,
    stride: usize,
    /// Its left, top, width and height within the picture, which is `size` now.
    part: (usize, usize, usize, usize),
    size: (usize, usize),
    next: AtomicUsize,
}
unsafe extern "C" fn strip_rows(strip: *mut c_void) {
    const ROWS: usize = 4;
    let s = &*strip.cast::<Strip>();
    let (x, y, w, h) = s.part;
    loop {
        let from = s.next.fetch_add(ROWS, Ordering::Relaxed);
        if from >= h {
            return;
        }
        for row in from..(from + ROWS).min(h) {
            s.cut.row(y + row, x, s.size, from_raw_parts_mut(s.to.add(row * s.stride), w));
        }
    }
}
unsafe extern "C" fn draw(of: *const c_void, to: *mut u16, stride: c_int, part: *const lv_area_t, w: c_int, h: c_int) {
    let Some(Some(still)) = of.cast::<Option<Still>>().as_ref() else { return };
    let p = &*part;
    let (wide, high) = ((p.x2 - p.x1 + 1) as usize, (p.y2 - p.y1 + 1) as usize);
    let strip = Strip { cut: still.cut(), to, stride: stride as usize, part: (p.x1 as usize, p.y1 as usize, wide, high), size: (w as usize, h as usize), next: AtomicUsize::new(0) };
    let work = (&raw const strip).cast_mut().cast();
    if wide * high < 3000 { strip_rows(work) } else { port_both(Some(strip_rows), work) }
}

/// None of them is on the glass any more.
pub fn free() {
    for s in all() {
        if let Some(s) = s.take() {
            unsafe { foil_big_free(s.px.cast()) };
        }
    }
}
