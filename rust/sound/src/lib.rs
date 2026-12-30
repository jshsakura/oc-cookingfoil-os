//! What core/music_play.c has worked out: songs to the samples the speaker takes, and a record that a hand turns.
//! Only arithmetic: no file, no thread, no heap.
#![cfg_attr(not(test), no_std)]

mod aac;
mod aac_tables;
mod flac;
mod hand;
mod hls;
mod level;
mod mp3;
mod unwrap;
mod wav;
mod waves;

/// The most one step makes, in samples of both sides. SAMPLES in music_play.c.
pub const MOST: usize = 5760 * 2;
/// With this much there and still no whole frame, it is none. A little less than WORK in music_play.c.
const FULL: usize = 31 * 1024;

/// What one step made of the stream. Bytes used without frames were a tag or a damaged place; nothing of either
/// means that more has to arrive.
#[repr(C)]
#[derive(Debug, Default, PartialEq, Clone, Copy)]
pub struct Piece {
    pub used: usize,
    pub frames: usize,
    pub rate: u32,
}

impl Piece {
    fn skip(used: usize) -> Piece {
        Piece { used, ..Piece::default() }
    }
}

/// All zeros is one that has heard nothing yet.
struct Tune {
    kind: u8, // foil_song_t.kind
    mp3: mp3::Decoder,
    flac: flac::Flac,
    wav: wav::Wav,
    aac: aac::Aac,
}

#[cfg(not(test))]
mod door {
    use super::*;

    /// How much memory it takes, for foil_big_alloc().
    #[no_mangle]
    extern "C" fn foil_tune_size() -> usize {
        core::mem::size_of::<Tune>()
    }

    /// At the beginning of a song.
    /// # Safety
    /// `at` is foil_tune_size() bytes, aligned as malloc does.
    #[no_mangle]
    unsafe extern "C" fn foil_tune_start(at: *mut Tune, kind: u8) {
        // Never as a value: it would stand on the stack first, and is four times as large as that.
        at.write_bytes(0, 1);
        (*at).kind = kind;
    }

    /// The stream goes on at another place of the same song.
    /// # Safety
    /// `at` was started.
    #[no_mangle]
    unsafe extern "C" fn foil_tune_jump(at: *mut Tune) {
        core::ptr::addr_of_mut!((*at).mp3).write_bytes(0, 1);
        (*at).flac.jump();
        (*at).wav.jump();
        (*at).aac.jump();
    }

    /// # Safety
    /// `at` was started, `data` holds `size` bytes and `out` MOST samples.
    #[no_mangle]
    unsafe extern "C" fn foil_tune_next(at: *mut Tune, data: *const u8, size: usize, ended: bool, out: *mut i16) -> Piece {
        let (t, data, out) = (&mut *at, core::slice::from_raw_parts(data, size), core::slice::from_raw_parts_mut(out, MOST));
        match t.kind {
            1 => t.wav.next(data, ended, out),
            2 => t.flac.next(data, ended, out),
            4 => t.aac.next(data, ended, out),
            _ => mp3::next(&mut t.mp3, data, ended, out),
        }
    }

    // ---- for core/stream.c

    /// For a level of its own: zeros to begin with.
    #[no_mangle]
    extern "C" fn foil_level_size() -> usize {
        core::mem::size_of::<level::Level>()
    }
    #[repr(C)]
    struct Moved {
        used: usize,
        made: usize,
    }
    /// # Safety
    /// `at` is foil_level_size() bytes that began as zeros, `from` and `out` hold that many stereo frames.
    #[no_mangle]
    unsafe extern "C" fn foil_level_next(at: *mut level::Level, rate: u32, from: *const i16, frames: usize, out: *mut i16, room: usize) -> Moved {
        let (used, made) = (*at).next(rate, core::slice::from_raw_parts(from, frames * 2), core::slice::from_raw_parts_mut(out, room * 2));
        Moved { used, made }
    }

    #[no_mangle]
    extern "C" fn foil_unwrap_size() -> usize {
        core::mem::size_of::<unwrap::Unwrap>()
    }
    type Put = unsafe extern "C" fn(*mut core::ffi::c_void, *const u8, usize, u8) -> bool;
    /// # Safety
    /// `at` is foil_unwrap_size() bytes that began as zeros. The same for the others.
    #[no_mangle]
    unsafe extern "C" fn foil_unwrap_file(at: *mut unwrap::Unwrap) {
        (*at).file();
    }
    /// # Safety
    /// `data` holds `size` bytes. `put` is called with `ctx` for what comes out.
    #[no_mangle]
    unsafe extern "C" fn foil_unwrap_next(at: *mut unwrap::Unwrap, data: *const u8, size: usize, put: Put, ctx: *mut core::ffi::c_void) -> bool {
        (*at).next(core::slice::from_raw_parts(data, size), &mut |b, kind| put(ctx, b.as_ptr(), b.len(), kind))
    }
    /// # Safety
    /// See foil_unwrap_next.
    #[no_mangle]
    unsafe extern "C" fn foil_unwrap_end(at: *mut unwrap::Unwrap, put: Put, ctx: *mut core::ffi::c_void) -> bool {
        (*at).end(&mut |b, kind| put(ctx, b.as_ptr(), b.len(), kind))
    }
    /// # Safety
    /// See foil_unwrap_next.
    #[no_mangle]
    unsafe extern "C" fn foil_unwrap_strange(at: *const unwrap::Unwrap) -> bool {
        (*at).is_strange()
    }

    /// # Safety
    /// `text` holds `size` bytes.
    #[no_mangle]
    unsafe extern "C" fn foil_list_is(text: *const u8, size: usize) -> bool {
        hls::is_list(core::slice::from_raw_parts(text, size))
    }
    /// # Safety
    /// `text` holds `size` bytes. `before` is NULL for none.
    #[no_mangle]
    unsafe extern "C" fn foil_list_read(text: *const u8, size: usize, before: *const u64, out: *mut hls::List) {
        *out = hls::read(core::slice::from_raw_parts(text, size), before.as_ref().copied());
    }
    /// # Safety
    /// Each holds as many bytes as is said behind it.
    #[no_mangle]
    unsafe extern "C" fn foil_list_join(from: *const u8, from_size: usize, to: *const u8, to_size: usize, out: *mut u8, room: usize) -> usize {
        hls::join(core::slice::from_raw_parts(from, from_size), core::slice::from_raw_parts(to, to_size), core::slice::from_raw_parts_mut(out, room))
    }
}
