//! A moving picture for core/backdrop.c: the reader of paint::gif, with what it takes kept in room that C owns.

use paint::gif::{cover, Gif, Room};
use paint::paper::Paper;

struct Moving {
    gif: Gif,
    room: Room,
}

#[no_mangle]
extern "C" fn foil_moving_room() -> usize {
    core::mem::size_of::<Moving>()
}

/// # Safety
/// `at` has foil_moving_room() bytes, aligned as malloc does it; `data` has `size`.
#[no_mangle]
unsafe extern "C" fn foil_moving_open(at: *mut core::ffi::c_void, data: *const u8, size: usize, w: *mut u32, h: *mut u32) -> bool {
    let Some(gif) = Gif::open(core::slice::from_raw_parts(data, size)) else { return false };
    // All of the room is plain numbers, so zeros will do.
    core::ptr::write_bytes(at as *mut u8, 0, core::mem::size_of::<Moving>());
    core::ptr::addr_of_mut!((*(at as *mut Moving)).gif).write(gif);
    (*w, *h) = (gif.w as u32, gif.h as u32);
    true
}

/// The next picture onto the sheet, and how many thousandths it stays; 0 when there is none.
/// # Safety
/// `at` was opened with the same `data`; `sheet` has `dots`.
#[no_mangle]
unsafe extern "C" fn foil_moving_step(at: *mut core::ffi::c_void, data: *const u8, size: usize, sheet: *mut u16, dots: usize) -> u32 {
    let m = &mut *(at as *mut Moving);
    m.gif.step(core::slice::from_raw_parts(data, size), core::slice::from_raw_parts_mut(sheet, dots), &mut m.room).unwrap_or(0)
}

/// # Safety
/// `out` has `side` x `side` dots, `sheet` `w` x `h`.
#[no_mangle]
unsafe extern "C" fn foil_moving_cover(out: *mut u16, side: u32, sheet: *const u16, w: u32, h: u32) {
    let (side, w, h) = (side as usize, w as usize, h as usize);
    let mut p = Paper { px: core::slice::from_raw_parts_mut(out, side * side), w: side, h: side };
    cover(&mut p, 0, (side, side), core::slice::from_raw_parts(sheet, w * h), w, h);
}

/// The speaker of the radio (paint::radio) with its middle at (x, y), for core/ui_speaker.c.
/// # Safety
/// `out` has `w` x `h` dots.
#[no_mangle]
unsafe extern "C" fn foil_speaker_paint(out: *mut u16, w: u32, h: u32, x: f32, y: f32, r: f32, body: u32, glow: f32, beat: f32, bare: bool) {
    let (w, h) = (w as usize, h as usize);
    let mut p = Paper { px: core::slice::from_raw_parts_mut(out, w * h), w, h };
    paint::radio::alone(&mut p, paint::radio::Place::near(x, y, r), body, glow, beat, bare);
}

/// The picture a game stopped at, dimmed, from rim to rim of a square sheet (paint::scene).
/// # Safety
/// `out` has `side` x `side` dots, `from` `w` x `h`.
#[no_mangle]
unsafe extern "C" fn foil_scene_paint(out: *mut u16, side: u32, from: *const u16, w: u32, h: u32, dim: f32) {
    let (side, w, h) = (side as usize, w as usize, h as usize);
    let mut p = Paper { px: core::slice::from_raw_parts_mut(out, side * side), w: side, h: side };
    paint::scene::scene(&mut p, core::slice::from_raw_parts(from, w * h), w, h, (0, 0, side as i32, side as i32), false, dim);
}
