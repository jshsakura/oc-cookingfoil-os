//! Pictures of sixteen shades (letters, icons), each packed by itself so that any one can be
//! drawn without the others.
//!
//! A shade is guessed from the four already known around it: left, above, above to the left
//! and above to the right. A range coder spends little on what the guess expected. Which guess
//! belongs to which surroundings, and how sure it is, is the model, one for a whole set.
//!
//! Model: MAP bytes (surroundings to guess), then per guess 16 little endian u16, the chances
//! in 4096ths.
#![cfg_attr(not(any(test, feature = "tool")), no_std)]

#[cfg(feature = "tablet")]
extern crate tablet as _;
#[cfg(feature = "music")]
extern crate sound as _;
#[cfg(feature = "core-demo")]
extern crate demo_core as _;

pub mod game;
pub mod guard;
pub mod lzma;
#[cfg(feature = "music")]
mod moving;
pub mod outline;

pub const MAP: usize = 16 * 16 * 4 * 4;
pub const SHADES: usize = 16;
/// The widest picture.
pub const WIDEST: usize = 128;
const BITS: u32 = 12;

/// How a neighbour that matters less is seen: nothing, light, dark, full.
fn rough(v: u8) -> usize {
    match v {
        0 => 0,
        1..=7 => 1,
        8..=14 => 2,
        _ => 3,
    }
}

pub fn surroundings(left: u8, above: u8, before: u8, after: u8) -> usize {
    (left & 15) as usize | ((above & 15) as usize) << 4 | rough(after) << 8 | rough(before) << 10
}

/// Goes over a picture in order. `each` gets the surroundings of a pixel and returns its shade.
/// None from it, or a picture too wide, ends the walk early.
pub fn walk(w: usize, h: usize, mut each: impl FnMut(usize) -> Option<u8>) -> Option<()> {
    if w > WIDEST {
        return None;
    }
    // The row above, with an empty pixel at both ends.
    let mut row = [0u8; WIDEST + 2];
    for _ in 0..h {
        let (mut left, mut before) = (0u8, 0u8);
        for x in 1..=w {
            let above = row[x];
            let v = each(surroundings(left, above, before, row[x + 1]))?;
            row[x] = v;
            before = above;
            left = v;
        }
    }
    Some(())
}

struct Reader<'a> {
    data: &'a [u8],
    at: usize,
    code: u32,
    range: u32,
}

impl<'a> Reader<'a> {
    fn new(data: &'a [u8]) -> Self {
        let mut r = Reader { data, at: 0, code: 0, range: u32::MAX };
        for _ in 0..4 {
            r.code = r.code << 8 | r.next();
        }
        r
    }

    #[inline]
    fn next(&mut self) -> u32 {
        let v = self.data.get(self.at).copied().unwrap_or(0);
        self.at += 1;
        v as u32
    }

    #[inline]
    fn shade(&mut self, chances: &[u8]) -> Option<u8> {
        let unit = self.range >> BITS;
        let mut low = 0;
        for (v, c) in chances.chunks_exact(2).enumerate() {
            let size = unit * u16::from_le_bytes([c[0], c[1]]) as u32;
            // The last bit of range that the division left over belongs to nobody.
            if self.code - low < size {
                self.code -= low;
                self.range = size;
                while self.range < 1 << 24 {
                    self.range <<= 8;
                    self.code = self.code << 8 | self.next();
                }
                return Some(v as u8);
            }
            low += size;
        }
        None
    }
}

/// Unpacks one picture into `out`, two pixels a byte, the first in the high half, rows running on.
pub fn unpack(model: &[u8], data: &[u8], w: usize, h: usize, out: &mut [u8]) -> Option<()> {
    let (map, guesses) = model.split_at_checked(MAP)?;
    let need = (w.checked_mul(h)? + 1) / 2;
    let out = out.get_mut(..need)?;
    let mut r = Reader::new(data);
    let mut i = 0;
    walk(w, h, |around| {
        let guess = map[around & (MAP - 1)] as usize * SHADES * 2;
        let v = r.shade(guesses.get(guess..guess + SHADES * 2)?)?;
        let b = out.get_mut(i >> 1)?;
        *b = if i & 1 == 0 { v << 4 } else { *b | v };
        i += 1;
        Some(v)
    })
}

/// The same for C. False when the data is not what it should be; `out` may then hold anything.
///
/// # Safety
/// `model`, `data` and `out` must be readable (writable) for the sizes given.
#[no_mangle]
pub unsafe extern "C" fn inkpress_unpack(model: *const u8, model_size: usize, data: *const u8, size: usize, w: u32, h: u32, out: *mut u8, out_size: usize) -> bool {
    if model.is_null() || data.is_null() || out.is_null() {
        return false;
    }
    let (model, data) = (core::slice::from_raw_parts(model, model_size), core::slice::from_raw_parts(data, size));
    unpack(model, data, w as usize, h as usize, core::slice::from_raw_parts_mut(out, out_size)).is_some()
}

/// The core a PC toolchain ships names this, although nothing here ever unwinds.
#[cfg(all(target_os = "linux", not(any(test, feature = "tool"))))]
#[no_mangle]
extern "C" fn rust_eh_personality() {}

#[cfg(not(any(test, feature = "tool")))]
#[panic_handler]
fn panic(_: &core::panic::PanicInfo) -> ! {
    extern "C" {
        fn abort() -> !;
    }
    unsafe { abort() }
}

#[cfg(any(test, feature = "tool"))]
pub mod pack;
