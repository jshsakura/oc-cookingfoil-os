//! While the home is arranged nothing on it plays: each widget is drawn once, brought to the size it has there, and
//! from then on it is a picture that LVGL only has to put somewhere. The pictures are kept until the arranging ends.

use crate::c::*;
use crate::dash::Kind;
use crate::lean;
use crate::lv::*;

#[derive(Clone, Copy)]
pub struct Still {
    kind: Kind,
    size: (i32, i32),
    /// Colours, and behind them how solid each pixel is.
    px: *mut u16,
    /// That of its ground, for what a card drawn larger shows beside the picture.
    pub color: u32,
}
/// All there are to pick from, and those on the board in the sizes they go through.
const MOST: usize = 200;
static KEPT: Afar<[Option<Still>; MOST]> = Afar::new();

fn all() -> &'static mut [Option<Still>] {
    // One thread, and nobody holds on to it.
    KEPT.at([None; MOST]).map_or(&mut [], |k| unsafe { &mut *k })
}
pub fn known(kind: Kind, to: (i32, i32)) -> Option<Still> {
    all().iter().flatten().find(|s| s.kind == kind && s.size == to).copied()
}
/// The widget as it is at `size`, drawn as large as `to`.
pub fn of(kind: Kind, (w, h): (i32, i32), to: (i32, i32)) -> Option<Still> {
    if let Some(s) = known(kind, to) {
        return Some(s);
    }
    let free = all().iter_mut().find(|s| s.is_none())?;
    // Beside the glass, so that nothing on it has to be drawn again.
    unsafe { ui_art_now(true) };
    let o = crate::home::draw_full(Obj::root(), kind, (-4000, 0, w, h));
    unsafe { ui_art_now(false) };
    let argb = unsafe { ui_look(o.0, w, h) };
    unsafe { lv_obj_delete(o.0) };
    crate::home::forget_players();
    if argb.is_null() {
        return None;
    }
    let (all, n) = ((w * h) as usize, (to.0 * to.1) as usize);
    let px = unsafe { foil_big_alloc(3 * n + 2) }.cast::<u16>();
    let mut color = 0;
    if !px.is_null() {
        unsafe {
            let from = core::slice::from_raw_parts(argb, all);
            color = from[(2 * w + w / 2) as usize] & 0xff_ffff;
            let (colors, solid) = (core::slice::from_raw_parts_mut(px, n), core::slice::from_raw_parts_mut(px.add(n).cast::<u8>(), n));
            lean::shrink(from, (w as usize, h as usize), colors, solid, (to.0 as usize, to.1 as usize));
        }
    }
    unsafe { foil_big_free(argb.cast()) };
    if px.is_null() {
        return None;
    }
    *free = Some(Still { kind, size: to, px, color });
    *free
}
impl Still {
    /// Its colours, and how solid they are.
    pub fn dots(&self) -> &'static [u16] {
        unsafe { core::slice::from_raw_parts(self.px, (3 * self.size.0 * self.size.1) as usize / 2 + 1) }
    }
    pub fn on(&self, b: Obj) -> Obj {
        Obj(unsafe { ui_still(b.0, self.px, self.size.0, self.size.1) })
    }
}
/// None of them is on the glass any more.
pub fn free() {
    for s in all() {
        if let Some(s) = s.take() {
            unsafe { foil_big_free(s.px.cast()) };
        }
    }
}
