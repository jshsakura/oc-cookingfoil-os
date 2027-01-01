//! Sound of any rate to the 32000 a game's speaker runs at, without what would fold back into it.

use crate::waves::{cos, sin};

const OUT: u32 = 32000;
const TAPS: usize = 24;
const STEPS: usize = 64;
type Curve = [[f32; TAPS]; STEPS + 1];

/// `wide`: how much of what comes in may pass, of half its rate.
const fn curve(wide: f64) -> Curve {
    const PI: f64 = core::f64::consts::PI;
    let (mut t, mut s) = ([[0.0; TAPS]; STEPS + 1], 0);
    while s <= STEPS {
        let (mut i, mut all, mut line) = (0, 0.0, [0.0f64; TAPS]);
        while i < TAPS {
            // From the point asked for, which lies between the two in the middle.
            let x = i as f64 - (TAPS / 2 - 1) as f64 - s as f64 / STEPS as f64;
            let far = if x < 0.0 { -x } else { x };
            let (turn, mut a) = (2.0 * PI, far * wide * PI);
            while a >= turn {
                a -= turn;
            }
            let up = if a > PI { -sin(a - PI) } else { sin(a) };
            let peak = if far < 1e-9 { wide } else { up / (PI * far) };
            let edge = far / (TAPS / 2) as f64;
            let soft = if edge >= 1.0 { 0.0 } else { 0.42 + 0.5 * cos(PI * edge) + 0.08 * if edge > 0.5 { cos(2.0 * PI * (1.0 - edge)) } else { cos(2.0 * PI * edge) } };
            line[i] = peak * soft;
            all += line[i];
            i += 1;
        }
        i = 0;
        while i < TAPS {
            t[s][i] = (line[i] / all) as f32;
            i += 1;
        }
        s += 1;
    }
    t
}
static WHOLE: Curve = curve(0.92);
static FROM_44: Curve = curve(0.92 * 32.0 / 44.1);
static FROM_48: Curve = curve(0.92 * 32.0 / 48.0);

/// All zeros is one that has heard nothing yet.
pub struct Level {
    /// The last ones, each of them twice, TAPS apart: from `at` on they lie in order, and none is ever moved along. Moving
    /// them for every one that came took half of a core of the round board.
    before: [[f32; 2]; 2 * TAPS],
    at: u32,
    part: u32, // of the way to the next one, in 2^32ths
    due: u32,  // so many have to come in first
}

impl Level {
    /// Takes stereo in and gives stereo out: (frames used, frames made).
    pub fn next(&mut self, rate: u32, from: &[i16], out: &mut [i16]) -> (usize, usize) {
        let table = match rate {
            0..=32000 => &WHOLE,
            32001..=44100 => &FROM_44,
            _ => &FROM_48,
        };
        let step = (u64::from(rate) << 32) / u64::from(OUT);
        let (mut used, mut made) = (0, 0);
        loop {
            while self.due > 0 {
                let Some(new) = from.get(used * 2..used * 2 + 2) else { return (used, made) };
                let (new, at) = ([f32::from(new[0]), f32::from(new[1])], self.at as usize % TAPS);
                self.before[at] = new;
                self.before[at + TAPS] = new;
                self.at = (at as u32 + 1) % TAPS as u32;
                used += 1;
                self.due -= 1;
            }
            let Some(to) = out.get_mut(made * 2..made * 2 + 2) else { return (used, made) };
            let at = (self.part >> 26) as usize;
            let rest = (self.part & 0x03ff_ffff) as f32 / 67_108_864.0;
            let (a, b) = (&table[at], &table[at + 1]);
            let (mut left, mut right) = (0.0, 0.0);
            let from = self.at as usize % TAPS;
            for ((heard, a), b) in self.before[from..from + TAPS].iter().zip(a).zip(b) {
                let by = a + (b - a) * rest;
                left += heard[0] * by;
                right += heard[1] * by;
            }
            to[0] = left as i16;
            to[1] = right as i16;
            made += 1;
            let next = u64::from(self.part) + step;
            self.part = next as u32;
            self.due = (next >> 32) as u32;
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn run(rate: u32, hertz: f64, bite: usize) -> Vec<i16> {
        let from: Vec<i16> = (0..rate as usize).flat_map(|i| [(10000.0 * (2.0 * std::f64::consts::PI * hertz * i as f64 / rate as f64).sin()) as i16; 2]).collect();
        let (mut l, mut all, mut out) = (unsafe { std::mem::zeroed::<Level>() }, Vec::new(), [0i16; 500]);
        for mut part in from.chunks(bite * 2) {
            loop {
                let (used, made) = l.next(rate, part, &mut out);
                all.extend(out[..made * 2].iter().step_by(2));
                part = &part[used * 2..];
                if part.is_empty() && made < 250 {
                    break;
                }
            }
        }
        all
    }
    fn loud(a: &[i16]) -> f64 {
        (a[2000..30000].iter().map(|&v| f64::from(v) * f64::from(v)).sum::<f64>() / 28000.0).sqrt()
    }

    #[test]
    fn a_tone_stays_itself() {
        for rate in [22050, 32000, 44100, 48000] {
            let a = run(rate, 1000.0, 333);
            assert!(a.len().abs_diff(32000) <= 20, "{rate} {}", a.len());
            assert!((loud(&a) - 7071.0).abs() < 60.0, "{rate} {}", loud(&a));
            let ups = a[100..].windows(2).filter(|w| w[0] < 0 && w[1] >= 0).count();
            assert!(ups.abs_diff(997) <= 2, "{rate} {ups}");
            assert_eq!(a, run(rate, 1000.0, 1024));
        }
    }
    #[test]
    fn what_is_too_high_does_not_come_back_lower() {
        assert!(loud(&run(44100, 20000.0, 512)) < 30.0);
        assert!(loud(&run(48000, 21000.0, 512)) < 30.0);
    }
}
