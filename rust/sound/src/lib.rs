//! What core/music_play.c has worked out: songs to the samples the speaker takes, and a record that a hand turns.
//! Only arithmetic: no file, no thread, no heap.
#![cfg_attr(not(test), no_std)]

mod flac;
mod hand;
mod mp3;
mod wav;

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
    }

    /// # Safety
    /// `at` was started, `data` holds `size` bytes and `out` MOST samples.
    #[no_mangle]
    unsafe extern "C" fn foil_tune_next(at: *mut Tune, data: *const u8, size: usize, ended: bool, out: *mut i16) -> Piece {
        let (t, data, out) = (&mut *at, core::slice::from_raw_parts(data, size), core::slice::from_raw_parts_mut(out, MOST));
        match t.kind {
            1 => t.wav.next(data, ended, out),
            2 => t.flac.next(data, ended, out),
            _ => mp3::next(&mut t.mp3, data, ended, out),
        }
    }
}
