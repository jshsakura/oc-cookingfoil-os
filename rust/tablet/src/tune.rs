//! MP3 to the samples the speaker takes, for core/music_play.c. The caller owns the memory and the
//! stream: this keeps no file, no thread and no heap.

use nanomp3_core::{Channels, Decoder, MAX_SAMPLES_PER_FRAME};

/// Below this a frame may be cut off at the end of what has arrived, and would be skipped as junk.
const ENOUGH: usize = 16 * 1024;

/// What one step made of the stream.
#[repr(C)]
#[derive(Debug, Default, PartialEq, Clone, Copy)]
pub struct Piece {
    pub used: usize,
    pub frames: usize,
    pub rate: u32,
}

/// The next frame of `mp3` as stereo; `out` holds MAX_SAMPLES_PER_FRAME. Bytes used without frames
/// were a tag or a damaged place. Nothing used means that more has to arrive.
fn next(decoder: &mut Decoder, mp3: &[u8], ended: bool, out: &mut [i16]) -> Piece {
    if mp3.is_empty() || (mp3.len() < ENOUGH && !ended) {
        return Piece::default();
    }
    let (used, made) = decoder.decode(mp3, out);
    let Ok(info) = made else {
        return Piece { used: used.max(1), ..Piece::default() };
    };
    let frames = info.samples_produced;
    if info.channels == Channels::Mono {
        for i in (0..frames).rev() {
            out[i * 2 + 1] = out[i];
            out[i * 2] = out[i];
        }
    }
    Piece { used, frames, rate: info.sample_rate }
}

#[cfg(not(test))]
mod door {
    use super::*;

    /// How much memory a decoder takes, for foil_big_alloc().
    #[no_mangle]
    extern "C" fn foil_tune_size() -> usize {
        core::mem::size_of::<Decoder>()
    }

    /// At the beginning of a song, and wherever the stream jumps.
    /// # Safety
    /// `at` is foil_tune_size() bytes, aligned as malloc does.
    #[no_mangle]
    unsafe extern "C" fn foil_tune_start(at: *mut Decoder) {
        // Never through Decoder::new(): it would stand on the stack first, and is four times as large as that.
        // A new one is nothing but zeros (see the test).
        at.write_bytes(0, 1);
    }

    /// # Safety
    /// `at` was started, `mp3` holds `size` bytes and `out` 2304 samples.
    #[no_mangle]
    unsafe extern "C" fn foil_tune_next(at: *mut Decoder, mp3: *const u8, size: usize, ended: bool, out: *mut i16) -> Piece {
        next(&mut *at, core::slice::from_raw_parts(mp3, size), ended, core::slice::from_raw_parts_mut(out, MAX_SAMPLES_PER_FRAME))
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    static TONE: &[u8] = include_bytes!("../../../tests/tone.mp3"); /* 440 Hz left, 1250 Hz right, 44.1 kHz */

    #[test]
    fn a_new_decoder_is_all_zeros() {
        const SIZE: usize = core::mem::size_of::<Decoder>();
        // What lies between its fields is zero in both.
        let mut new = Box::new(core::mem::MaybeUninit::<Decoder>::zeroed());
        new.write(Decoder::new());
        let bytes = unsafe { core::slice::from_raw_parts(new.as_ptr().cast::<u8>(), SIZE) };
        assert!(bytes.iter().all(|&b| b == 0));
    }

    /// Fed in pieces, as from a network.
    fn play(mp3: &[u8], step: usize) -> (Vec<i16>, u32) {
        let (mut d, mut have, mut all, mut rate) = (Decoder::new(), Vec::new(), Vec::new(), 0);
        let mut out = [0i16; MAX_SAMPLES_PER_FRAME];
        let mut feed = mp3.chunks(step);
        loop {
            let more = feed.next();
            have.extend_from_slice(more.unwrap_or(&[]));
            loop {
                let p = next(&mut d, &have, more.is_none(), &mut out);
                if p.used == 0 {
                    break;
                }
                have.drain(..p.used);
                if p.frames > 0 {
                    rate = p.rate;
                    all.extend_from_slice(&out[..p.frames * 2]);
                }
            }
            if more.is_none() {
                return (all, rate);
            }
        }
    }

    fn pitch(side: usize, sound: &[i16]) -> usize {
        let one: Vec<i16> = sound.iter().skip(side).step_by(2).skip(8820).take(44100).copied().collect();
        one.windows(2).filter(|w| w[0] < 0 && w[1] >= 0).count()
    }

    #[test]
    fn each_side_has_its_own_pitch() {
        let (sound, rate) = play(TONE, 1460);
        assert_eq!(rate, 44100);
        assert!(pitch(0, &sound).abs_diff(440) <= 2 && pitch(1, &sound).abs_diff(1250) <= 2);
    }

    #[test]
    fn how_it_arrives_does_not_change_the_sound() {
        assert_eq!(play(TONE, 333).0, play(TONE, 9999).0);
    }

    #[test]
    fn noise_and_nothing_come_to_an_end() {
        assert!(play(&[], 10).0.is_empty());
        let noise: Vec<u8> = (0..60000u32).map(|i| (i.wrapping_mul(2654435761) >> 24) as u8).collect();
        play(&noise, 1000);
    }
}
