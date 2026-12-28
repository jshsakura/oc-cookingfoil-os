//! core/foil_core.h, field by field.
use core::ffi::{c_char, c_void};

pub const ABI: u32 = 1;

#[repr(C)]
pub struct Run {
    pub size: u32,
    pub rom_size: u32,
    pub rom: *const u8,
    pub extension: *const c_char,
    pub quick: *mut c_void,
    pub big: *mut c_void,
    pub system: *mut c_void,
    pub read: unsafe extern "C" fn(run: *const Run, at: u32, out: *mut u8, bytes: u32) -> u32,
    pub fail: unsafe extern "C" fn(run: *const Run, words: *const c_char),
}

#[repr(C)]
pub struct Core {
    pub abi: u32,
    pub size: u32,
    pub id: *const c_char,
    pub label: *const c_char,
    pub extensions: *const c_char,
    pub width: u16,
    pub height: u16,
    pub keys: u16,
    pub flags: u16,
    pub frame_us: u32,
    pub rom_most: u32,
    pub quick: u32,
    pub big: u32,
    pub spot: u32,
    pub start: unsafe extern "C" fn(run: *mut Run) -> bool,
    pub frame: unsafe extern "C" fn(run: *mut Run, keys: u32, picture: *mut u16, sound: *mut i16, is_new: *mut bool) -> i32,
    pub battery: unsafe extern "C" fn(run: *mut Run, bytes: *mut u32) -> *mut c_void,
    pub save: unsafe extern "C" fn(run: *mut Run, out: *mut c_void) -> u32,
    pub load: unsafe extern "C" fn(run: *mut Run, data: *const c_void, bytes: u32) -> bool,
    pub stop: Option<unsafe extern "C" fn(run: *mut Run)>,
}
unsafe impl Sync for Core {}

// The same numbers stand in core/foil_core.h: the two cannot drift apart unseen.
#[cfg(target_pointer_width = "64")]
const _: () = assert!(size_of::<Core>() == 112 && size_of::<Run>() == 64 && core::mem::offset_of!(Core, start) == 64);
#[cfg(target_pointer_width = "32")]
const _: () = assert!(size_of::<Core>() == 72 && size_of::<Run>() == 36 && core::mem::offset_of!(Core, start) == 48);
