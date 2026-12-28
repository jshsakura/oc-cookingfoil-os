//! A record under a hand, for core/music_play.c. The sound lies unpacked in a ring, and a needle reads
//! it as fast and in the direction the hand moves; let go, the motor takes the record up again.

/// How often the ring holds two samples, left and right. A power of two; GROOVE in music_play.c. The round board has a
/// quarter of the tablet's memory.
pub const RING: usize = if cfg!(target_arch = "xtensa") { 1 << 18 } else { 1 << 20 };
/// Without news from the hand for this long, it is holding still.
const STILL: f32 = 0.05;
const FASTEST: f32 = 10.0;
/// How strongly the needle is drawn to where the hand is.
const PULL: f32 = 14.0;
/// Slower than this backwards the motor has the record at once.
const GRIP: f32 = 0.75;
const DONE: f32 = 0.03;

/// Places count samples since the stream began. The C side has the same struct.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct Hand {
    pub at: i64,
    /// What the ring holds lies between these two.
    pub tail: i64,
    pub head: i64,
    /// The beginning and the end of the song.
    pub first: i64,
    pub last: i64,
    pub part: f32,
    /// How fast the needle goes, 1 being the song's own speed.
    pub v: f32,
    /// How fast the hand goes, and how many seconds of the song it is ahead of the needle.
    pub speed: f32,
    pub gap: f32,
    pub age: f32,
    pub low: f32,
    pub pop: f32,
    pub seed: u32,
    /// Let go, and on its way to this speed.
    pub loose: bool,
    pub target: f32,
}

impl Hand {
    /// Something between -1 and 1.
    fn noise(&mut self) -> f32 {
        self.seed ^= self.seed << 13;
        self.seed ^= self.seed >> 17;
        self.seed ^= self.seed << 5;
        self.seed as i32 as f32 / 2_147_483_648.0
    }

    /// A record nobody holds, `dt` seconds later.
    fn coast(&mut self, dt: f32) {
        let (s, to) = (self.speed, self.target);
        self.speed = if s < -GRIP {
            s + (0.6 - s * 0.3) * dt
        } else if s > to.max(1.0) + 0.0025 {
            s + (to - s) * (dt * 1.2).min(1.0)
        } else {
            let most = if to > 0.0 { 4.0 } else { 1.0 } * dt;
            s + (to - s).clamp(-most, most)
        };
    }

    fn sample(&self, ring: &[i16], at: i64, side: usize) -> f32 {
        if at < self.tail || at >= self.head {
            return 0.0;
        }
        ring.get((at as usize & (RING - 1)) * 2 + side).map_or(0.0, |&s| s as f32)
    }

    /// Fills `out`, left and right in turn. True when a record let go runs as it should again.
    pub fn play(&mut self, ring: &[i16], rate: u32, out: &mut [i16]) -> bool {
        let second = rate.max(1) as f32;
        let frames = out.len() / 2;
        if self.loose {
            self.coast(frames as f32 / second);
            self.gap = 0.0;
        } else if self.age > STILL {
            self.speed = 0.0;
        }
        let ease = 1.0 / (second * 0.005);
        for pair in out.chunks_exact_mut(2) {
            // Between two words from it, the hand is taken to go on as it did.
            let ahead = if self.loose { 0.0 } else { self.gap + self.speed * self.age };
            self.age += 1.0 / second;
            let want = (self.speed + ahead * PULL).clamp(-FASTEST, FASTEST);
            self.v += (want - self.v) * ease;
            self.gap -= self.v / second;
            self.part += self.v;
            let mut whole = self.part as i32;
            if (whole as f32) > self.part {
                whole -= 1;
            }
            self.part -= whole as f32;
            self.at += whole as i64;
            if self.at < self.first || self.at > self.last {
                self.at = self.at.clamp(self.first, self.last);
                (self.part, self.v, self.gap) = (0.0, 0.0, 0.0);
            }
            let fast = self.v.abs();
            // The further from its own speed, the more the needle scrapes.
            let rub = fast.min(1.6) * ((self.v - 1.0).abs() * 2.0).min(1.0);
            let hiss = self.noise();
            self.low += (hiss - self.low) * 0.35;
            if (self.noise() + 1.0) * 0.5 < rub * 26.0 / second {
                self.pop += self.noise() * 0.35;
            }
            self.pop *= 0.93;
            let scrape = ((hiss - self.low) * 0.045 * rub + self.pop * 0.5) * 32767.0;
            let loud = (fast * 3.0).min(1.0);
            for (side, to) in pair.iter_mut().enumerate() {
                let (a, b) = (self.sample(ring, self.at, side), self.sample(ring, self.at + 1, side));
                *to = ((a + (b - a) * self.part) * loud + scrape) as i16; // `as` keeps it inside
            }
        }
        self.loose && (self.speed - self.target).abs() < DONE && (self.v - self.target).abs() < DONE
    }
}

#[cfg(not(test))]
mod door {
    use super::*;

    /// # Safety
    /// `hand` is the player's own, `ring` holds 2 * RING samples and `out` 2 * `frames`.
    #[no_mangle]
    unsafe extern "C" fn foil_hand_play(hand: *mut Hand, ring: *const i16, rate: u32, out: *mut i16, frames: usize) -> bool {
        (*hand).play(core::slice::from_raw_parts(ring, RING * 2), rate, core::slice::from_raw_parts_mut(out, frames * 2))
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const RATE: u32 = 44100;
    const BLOCK: usize = 240;

    fn hand(at: i64, head: i64) -> Hand {
        Hand { at, tail: 0, head, first: 0, last: head, part: 0.0, v: 1.0, speed: 1.0, gap: 0.0, age: 0.0, low: 0.0, pop: 0.0, seed: 1, loose: false, target: 1.0 }
    }
    /// A slope, so that what is heard says where the needle is.
    fn slope() -> Vec<i16> {
        (0..RING * 2).map(|i| (i / 2 / 8 % 16000) as i16).collect()
    }
    fn run(h: &mut Hand, ring: &[i16], seconds: f32) -> (Vec<i16>, bool) {
        let (mut all, mut done) = (vec![], false);
        for _ in 0..(seconds * RATE as f32) as usize / BLOCK {
            let mut out = [0; BLOCK * 2];
            done = h.play(ring, RATE, &mut out);
            all.extend_from_slice(&out);
            if done {
                break;
            }
        }
        (all, done)
    }

    #[test]
    fn a_hand_that_stops_stops_the_sound() {
        let (ring, mut h) = (slope(), hand(44100, 400_000));
        let (heard, _) = run(&mut h, &ring, 0.5);
        assert!(h.v.abs() < 0.01, "{h:?}");
        assert!(heard[heard.len() - 200..].iter().all(|s| s.abs() < 40));
    }

    #[test]
    fn the_needle_goes_as_far_as_the_hand_and_backwards_too() {
        let (ring, mut h) = (slope(), hand(200_000, 400_000));
        run(&mut h, &ring, 0.3);
        let from = h.at;
        // Half a second of the song backwards in a quarter of a second, as a finger tells it.
        for _ in 0..25 {
            h.gap -= 0.02;
            h.speed = -2.0;
            h.age = 0.0;
            run(&mut h, &ring, 0.01);
        }
        run(&mut h, &ring, 0.6);
        let went = (h.at - from) as f32 / RATE as f32;
        assert!((went + 0.5).abs() < 0.12, "{went}");
    }

    #[test]
    fn it_stays_inside_the_song() {
        let (ring, mut h) = (slope(), hand(1000, 400_000));
        h.speed = -8.0;
        run(&mut h, &ring, 0.04);
        assert_eq!(h.at, 0);
    }

    #[test]
    fn let_go_the_motor_takes_it_up() {
        let (ring, mut h) = (slope(), hand(200_000, 400_000));
        (h.loose, h.speed, h.v) = (true, 0.0, 0.0);
        let (heard, done) = run(&mut h, &ring, 2.0);
        assert!(done && heard.len() / 2 < RATE as usize / 2, "{}", heard.len());
    }

    #[test]
    fn thrown_back_it_rewinds_and_returns() {
        let (ring, mut h) = (slope(), hand(390_000, 400_000));
        (h.loose, h.speed, h.v) = (true, -4.0, -4.0);
        run(&mut h, &ring, 0.5);
        assert!(h.at < 330_000 && h.v < -2.0, "{h:?}");
        assert!(run(&mut h, &ring, 6.0).1);
    }

    #[test]
    fn a_paused_record_runs_out() {
        let (ring, mut h) = (slope(), hand(100_000, 400_000));
        (h.loose, h.target, h.speed) = (true, 0.0, 1.0);
        assert!(run(&mut h, &ring, 2.0).1);
        assert!(h.v.abs() < 0.05);
    }

    #[test]
    fn what_is_not_in_the_ring_is_silent() {
        let (ring, mut h) = (vec![9000; RING * 2], hand(500, 400));
        h.last = 100_000;
        let (heard, _) = run(&mut h, &ring, 0.04);
        assert!(heard.iter().all(|&s| s == 0), "at its own speed nothing scrapes either");
    }
}
