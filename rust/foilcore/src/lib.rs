//! A console's core for CookingFoil OS, in Rust (docs/PLUGINS.md).
//!
//! Write a [`Machine`], name it with [`foil_core!`], and the system plugs it in. All the unsafe there is
//! between the two is in this crate. The machine lies in memory the system gives and fills with zeros, so
//! nothing large ever goes over the stack.
#![cfg_attr(not(any(test, feature = "run")), no_std)]

pub mod abi;
#[cfg(feature = "run")]
pub mod run;

use abi::{Core, Run};
use core::ffi::CStr;

pub mod key {
    //! The bits of `keys` in [`crate::Machine::frame`].
    pub const UP: u32 = 1;
    pub const DOWN: u32 = 1 << 1;
    pub const LEFT: u32 = 1 << 2;
    pub const RIGHT: u32 = 1 << 3;
    pub const A: u32 = 1 << 4;
    pub const B: u32 = 1 << 5;
    pub const START: u32 = 1 << 6;
    pub const SELECT: u32 = 1 << 7;
    pub const L: u32 = 1 << 8;
    pub const R: u32 = 1 << 9;
    pub const X: u32 = 1 << 10;
    pub const Y: u32 = 1 << 11;
}

/// The rate of all sound, and the most pairs of one frame.
pub const RATE: u32 = 32000;
pub const SOUND_MOST: usize = 1200;

/// What the system wants to know before it opens a game. Each is explained in core/foil_core.h.
pub struct About {
    pub id: &'static CStr,
    pub label: &'static CStr,
    pub extensions: &'static CStr,
    pub width: u16,
    pub height: u16,
    /// Read beside the cross, A and B: [`key`].
    pub keys: u32,
    pub frame_us: u32,
    pub rom_most: u32,
    /// The whole game in memory, [`Cart::rom`]. Otherwise it is read by pieces.
    pub whole: bool,
    /// One more each time what `save` writes changes.
    pub spot: u32,
}

/// Memory of nothing but zeros is a good value of this type.
///
/// # Safety
/// True for numbers, for arrays and structs of them. Not for references, `bool` that must hold, enums without a 0.
pub unsafe trait Zeroed {}
macro_rules! zeroed { ($($t:ty)*) => { $(unsafe impl Zeroed for $t {})* } }
zeroed!(() bool u8 u16 u32 u64 usize i8 i16 i32 i64 isize);
unsafe impl<T: Zeroed, const N: usize> Zeroed for [T; N] {}

/// The game, and the way to say that it will not do.
pub struct Cart<'a>(&'a Run);

/// It cannot go on. Only [`Cart::fail`] makes one, so that nobody is left without words.
#[derive(Debug)]
pub struct Fail(());

impl Cart<'_> {
    /// All of it; empty unless [`About::whole`].
    pub fn rom(&self) -> &[u8] {
        if self.0.rom.is_null() {
            return &[];
        }
        unsafe { core::slice::from_raw_parts(self.0.rom, self.0.rom_size as usize) }
    }
    pub fn size(&self) -> usize {
        self.0.rom_size as usize
    }
    /// Lower case, without the dot.
    pub fn extension(&self) -> &[u8] {
        unsafe { CStr::from_ptr(self.0.extension) }.to_bytes()
    }
    /// A piece of it. How many bytes came: fewer at the end, or when the card failed.
    pub fn read(&self, at: usize, out: &mut [u8]) -> usize {
        let (Ok(at), Ok(n)) = (u32::try_from(at), u32::try_from(out.len())) else { return 0 };
        unsafe { (self.0.read)(self.0, at, out.as_mut_ptr(), n) as usize }
    }
    /// `words`: one English sentence for a person.
    pub fn fail(&self, words: &CStr) -> Fail {
        unsafe { (self.0.fail)(self.0, words.as_ptr()) };
        Fail(())
    }
}

/// Where the sound of a frame goes.
pub struct Sound<'a> {
    into: &'a mut [i16],
    pairs: usize,
}
impl Sound<'_> {
    /// One 32000th of a second. What is over [`SOUND_MOST`] is not heard.
    #[inline]
    pub fn push(&mut self, left: i16, right: i16) {
        if let Some(two) = self.into.get_mut(self.pairs * 2..self.pairs * 2 + 2) {
            two[0] = left;
            two[1] = right;
            self.pairs += 1;
        }
    }
    pub fn len(&self) -> usize {
        self.pairs
    }
    pub fn is_empty(&self) -> bool {
        self.pairs == 0
    }
}

/// Takes the machine down piece by piece; the first time round it only counts.
pub struct Spot<'a> {
    into: Option<&'a mut [u8]>,
    at: usize,
}
impl Spot<'_> {
    pub fn put(&mut self, bytes: &[u8]) {
        if let Some(room) = self.into.as_deref_mut().and_then(|all| all.get_mut(self.at..self.at + bytes.len())) {
            room.copy_from_slice(bytes);
        }
        self.at += bytes.len();
    }
    pub fn put_u32(&mut self, v: u32) {
        self.put(&v.to_le_bytes());
    }
}

/// Reads back what [`Spot`] took, in the same order. It is as long as `save` said, so nothing is ever missing;
/// were it all the same, there are zeros.
pub struct Back<'a> {
    from: &'a [u8],
}
impl Back<'_> {
    pub fn take(&mut self, out: &mut [u8]) {
        let n = out.len().min(self.from.len());
        let (now, rest) = self.from.split_at(n);
        out[..n].copy_from_slice(now);
        out[n..].fill(0);
        self.from = rest;
    }
    pub fn take_u32(&mut self) -> u32 {
        let mut b = [0; 4];
        self.take(&mut b);
        u32::from_le_bytes(b)
    }
}

pub trait Machine {
    /// In the chip's own memory when there is room: registers, work RAM. Keep it under some 64 KB.
    type Quick: Zeroed;
    /// In the large memory, which is slower.
    type Big: Zeroed;
    const ABOUT: About;

    /// Both are all zeros.
    fn start(quick: &mut Self::Quick, big: &mut Self::Big, cart: &Cart) -> Result<(), Fail>;
    /// Goes on by [`About::frame_us`]. `picture` is None when nobody will see it. True when it changed.
    fn frame(quick: &mut Self::Quick, big: &mut Self::Big, cart: &Cart, keys: u32, picture: Option<&mut [u16]>, sound: &mut Sound) -> Result<bool, Fail>;
    /// What the cartridge keeps with its battery. The system fills it after `start`. Its place and size stay.
    fn battery<'a>(_quick: &'a mut Self::Quick, _big: &'a mut Self::Big) -> Option<&'a mut [u8]> {
        None
    }
    /// All that is needed to go on from here. As long each time until the game is closed.
    fn save(quick: &Self::Quick, big: &Self::Big, spot: &mut Spot);
    /// The file is whole, but it may be of another game: numbers used as places are to be cut to size.
    fn load(quick: &mut Self::Quick, big: &mut Self::Big, cart: &Cart, back: &mut Back);
}

#[doc(hidden)]
pub mod glue {
    //! What [`foil_core!`] puts behind the names of core/foil_core.h.
    use super::*;
    use core::ffi::c_void;

    /// # Safety
    /// `run` is the system's, with memory as [`about`] asked for.
    unsafe fn parts<'a, M: Machine>(run: *mut Run) -> (&'a mut M::Quick, &'a mut M::Big, Cart<'a>) {
        let run = &*run;
        (&mut *run.quick.cast(), &mut *run.big.cast(), Cart(run))
    }
    pub unsafe extern "C" fn start<M: Machine>(run: *mut Run) -> bool {
        let (q, b, cart) = parts::<M>(run);
        M::start(q, b, &cart).is_ok()
    }
    pub unsafe extern "C" fn frame<M: Machine>(run: *mut Run, keys: u32, picture: *mut u16, sound: *mut i16, is_new: *mut bool) -> i32 {
        let (q, b, cart) = parts::<M>(run);
        let picture = (!picture.is_null()).then(|| core::slice::from_raw_parts_mut(picture, M::ABOUT.width as usize * M::ABOUT.height as usize));
        let mut sound = Sound { into: core::slice::from_raw_parts_mut(sound, SOUND_MOST * 2), pairs: 0 };
        match M::frame(q, b, &cart, keys, picture, &mut sound) {
            Ok(new) => {
                *is_new = new;
                sound.pairs as i32
            }
            Err(Fail(())) => -1,
        }
    }
    pub unsafe extern "C" fn battery<M: Machine>(run: *mut Run, bytes: *mut u32) -> *mut c_void {
        let (q, b, _) = parts::<M>(run);
        let kept = M::battery(q, b).unwrap_or(&mut []);
        *bytes = kept.len() as u32;
        kept.as_mut_ptr().cast()
    }
    pub unsafe extern "C" fn save<M: Machine>(run: *mut Run, out: *mut c_void) -> u32 {
        let (q, b, _) = parts::<M>(run);
        let mut spot = Spot { into: None, at: 0 };
        M::save(q, b, &mut spot);
        if !out.is_null() {
            let size = spot.at;
            spot = Spot { into: Some(core::slice::from_raw_parts_mut(out.cast(), size)), at: 0 };
            M::save(q, b, &mut spot);
        }
        spot.at as u32
    }
    pub unsafe extern "C" fn load<M: Machine>(run: *mut Run, data: *const c_void, bytes: u32) -> bool {
        if save::<M>(run, core::ptr::null_mut()) != bytes {
            return false;
        }
        let (q, b, cart) = parts::<M>(run);
        M::load(q, b, &cart, &mut Back { from: core::slice::from_raw_parts(data.cast(), bytes as usize) });
        true
    }
    pub const fn about<M: Machine>() -> Core {
        let a = M::ABOUT;
        assert!(a.id.to_bytes().len() <= 7, "an id has at most 7 letters");
        assert!(a.width > 0 && a.width <= 466 && a.height > 0 && a.height <= 466, "a picture is at most 466 x 466");
        assert!(align_of::<M::Quick>() <= 16 && align_of::<M::Big>() <= 16);
        Core {
            abi: abi::ABI,
            size: size_of::<Core>() as u32,
            id: a.id.as_ptr(),
            label: a.label.as_ptr(),
            extensions: a.extensions.as_ptr(),
            width: a.width,
            height: a.height,
            keys: a.keys as u16,
            flags: a.whole as u16,
            frame_us: a.frame_us,
            rom_most: a.rom_most,
            quick: size_of::<M::Quick>() as u32,
            big: size_of::<M::Big>() as u32,
            spot: a.spot,
            start: start::<M>,
            frame: frame::<M>,
            battery: battery::<M>,
            save: save::<M>,
            load: load::<M>,
            stop: None,
        }
    }
}

/// `foil_core!(foil_core_gb, GameBoy);` The name is `foil_core_` and the name of the crate's folder in rust/cores.
#[macro_export]
macro_rules! foil_core {
    ($name:ident, $machine:ty) => {
        #[allow(non_upper_case_globals)]
        #[no_mangle]
        #[used]
        pub static $name: $crate::abi::Core = $crate::glue::about::<$machine>();
    };
}
