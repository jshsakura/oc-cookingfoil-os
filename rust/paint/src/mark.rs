//! What is written over a picture that moves: drawn once with how much of each dot is there and a soft shade under it,
//! and laid over every picture that comes. And the clocks that are shapes and not letters.

use crate::paper::Paper;
use crate::vinyl::{cos, mix, plain, root, sin};

/// A dot in one word: its colour below, then how much of it is there and of the shade under it, both in 32 parts.
pub struct Over<'a> {
    pub dots: &'a mut [u32],
    pub w: usize,
    pub h: usize,
}
fn there(dot: u32) -> u32 {
    dot >> 16 & 255
}
/// Hour, minute and what is quiet about them.
#[derive(Clone, Copy)]
pub struct Inks {
    pub hour: u32,
    pub minute: u32,
    pub quiet: u32,
}
/// Where a clock is drawn: left, top, wide, high.
pub type Place = (f32, f32, f32, f32);

const REACH: usize = 5;
impl Over<'_> {
    /// What LVGL drew on nothing, four bytes to a dot, becomes what this keeps.
    pub fn take(&mut self) {
        for dot in self.dots.iter_mut() {
            *dot = plain(*dot & 0xff_ffff) as u32 | (((*dot >> 24) + 4) >> 3) << 16;
        }
    }
    /// The shade: what is there, blurred, and a little lower.
    pub fn shade(&mut self) {
        const ALL: usize = 2 * REACH + 1;
        let (w, h) = (self.w, self.h);
        for row in self.dots.chunks_exact_mut(w) {
            let mut sum: u32 = row[..REACH.min(w)].iter().map(|&v| there(v)).sum();
            for x in 0..w {
                sum += row.get(x + REACH).map_or(0, |&v| there(v));
                row[x] = row[x] & 0xff_ffff | (sum / ALL as u32) << 24;
                sum -= if x >= REACH { there(row[x - REACH]) } else { 0 };
            }
        }
        for x in 0..w {
            let (mut was, mut sum) = ([0u32; ALL], 0u32);
            for y in 0..h {
                // The row that comes in is not written yet, those before it are kept aside.
                let dot = &mut self.dots[y * w + x];
                sum = sum + (*dot >> 24) - was[y % ALL];
                was[y % ALL] = *dot >> 24;
                *dot = *dot & 0xff_ffff | (sum / ALL as u32) << 24;
            }
        }
    }
    /// The part of it in which there is anything: left, top, wide, high.
    pub fn bounds(&self) -> (usize, usize, usize, usize) {
        let (mut l, mut t, mut r, mut b) = (self.w, self.h, 0, 0);
        for (y, row) in self.dots.chunks_exact(self.w).enumerate() {
            let Some(first) = row.iter().position(|&d| d >> 16 != 0) else { continue };
            let last = row.iter().rposition(|&d| d >> 16 != 0).unwrap_or(first);
            (l, t, r, b) = (l.min(first), t.min(y), r.max(last + 1), y + 1);
        }
        if r == 0 { (0, 0, 0, 0) } else { (l, t, r - l, b - t) }
    }
    /// That part of it, over a sheet of the same size from row `first` on.
    pub fn lay(&self, p: &mut Paper, first: usize, (l, t, w, h): (usize, usize, usize, usize), is_shaded: bool) {
        for y in t.max(first)..(t + h).min(first + p.h) {
            let to = (y - first) * p.w + l;
            for (cell, &dot) in p.px[to..to + w].iter_mut().zip(&self.dots[y * self.w + l..]) {
                if dot >> 16 == 0 {
                    continue;
                }
                let (is, dark) = (there(dot), dot >> 24);
                if is_shaded && is < 32 {
                    *cell = mix(*cell, 0, dark * 5 >> 3);
                }
                *cell = mix(*cell, dot as u16, is);
            }
        }
    }

    /// A shape told by how far a dot is from its edge, below zero within.
    fn shape(&mut self, (x0, y0, x1, y1): (f32, f32, f32, f32), rgb: u32, much: f32, off: impl Fn(f32, f32) -> f32) {
        let c = plain(rgb);
        for y in (y0 - 1.0).max(0.0) as usize..((y1 + 2.0).max(0.0) as usize).min(self.h) {
            for x in (x0 - 1.0).max(0.0) as usize..((x1 + 2.0).max(0.0) as usize).min(self.w) {
                let part = ((0.5 - off(x as f32 + 0.5, y as f32 + 0.5)).clamp(0.0, 1.0) * much * 32.0) as u32;
                if part == 0 {
                    continue;
                }
                let dot = &mut self.dots[y * self.w + x];
                let all = part + there(*dot) * (32 - part) / 32;
                *dot = mix(*dot as u16, c, (part * 32 / all).min(32)) as u32 | all << 16;
            }
        }
    }
    fn stroke(&mut self, (ax, ay): (f32, f32), (bx, by): (f32, f32), wide: f32, rgb: u32, much: f32) {
        let (dx, dy, r) = (bx - ax, by - ay, wide / 2.0);
        let long = (dx * dx + dy * dy).max(0.001);
        self.shape((ax.min(bx) - r, ay.min(by) - r, ax.max(bx) + r, ay.max(by) + r), rgb, much, |x, y| {
            let t = (((x - ax) * dx + (y - ay) * dy) / long).clamp(0.0, 1.0);
            let (ox, oy) = (x - ax - t * dx, y - ay - t * dy);
            root(ox * ox + oy * oy) - r
        });
    }
    fn disc(&mut self, (x, y): (f32, f32), r: f32, rgb: u32, much: f32) {
        self.shape((x - r, y - r, x + r, y + r), rgb, much, |px, py| root((px - x) * (px - x) + (py - y) * (py - y)) - r);
    }

    /// What moves over a dial whose figures are there already, and the minutes round it; `second` where that is to be seen.
    pub fn dial(&mut self, (x, y, w, h): Place, (hour, minute, second): (u32, u32, Option<u32>), inks: Inks) {
        let (cx, cy, r) = (x + w / 2.0, y + h / 2.0, w.min(h) / 2.0 - 1.0);
        let at = |turn: f32, far: f32| (cx + r * far * sin(turn), cy - r * far * cos(turn));
        for i in 0..60 {
            let turn = i as f32 * 6.0;
            if i % 5 == 0 {
                self.stroke(at(turn, 0.885), at(turn, 0.945), r * 0.018, inks.hour, 1.0);
            } else {
                self.stroke(at(turn, 0.92), at(turn, 0.945), r * 0.009, inks.quiet, 0.55);
            }
        }
        let minutes = minute as f32 * 6.0;
        let hours = (hour % 12) as f32 * 30.0 + minute as f32 * 0.5;
        // Broad blades on thin stems; under each lies its shade.
        for (turn, far, wide) in [(hours, 0.50, 0.070), (minutes, 0.80, 0.052)] {
            let low = |(x, y): (f32, f32)| (x, y + r * 0.018);
            self.stroke(low(at(turn, 0.15)), low(at(turn, far)), r * (wide + 0.012), 0, 0.35);
            self.stroke((cx, cy), at(turn, 0.16), r * 0.022, inks.hour, 1.0);
            self.stroke(at(turn, 0.15), at(turn, far), r * wide, inks.hour, 1.0);
        }
        self.disc((cx, cy), r * 0.040, inks.hour, 1.0);
        if let Some(second) = second {
            let turn = second as f32 * 6.0;
            self.stroke(at(turn + 180.0, 0.17), at(turn, 0.88), r * 0.012, inks.minute, 1.0);
        }
        self.disc((cx, cy), r * 0.028, inks.minute, 1.0);
        self.disc((cx, cy), r * 0.010, 0x16161a, 1.0);
    }

    /// Bars that light up, those that do not faintly there. `digits` may have a ':'.
    pub fn bars(&mut self, (x, y, w, h): Place, digits: &[u8], inks: Inks) {
        const LIT: [u8; 10] = [0b0111111, 0b0000110, 0b1011011, 0b1001111, 0b1100110, 0b1101101, 0b1111101, 0b0000111, 0b1111111, 0b1101111];
        let units: f32 = digits.iter().map(|&d| if d == b':' { 0.42 } else { 1.0 }).sum();
        // A digit is 0.62 as wide as high, with the room beside it.
        let tall = h.min(w / units / 0.62);
        let (wide, thick) = (tall * 0.62, tall * 0.052);
        let (mut left, top) = (x + (w - wide * units) / 2.0, y + (h - tall) / 2.0);
        let mut ink = inks.hour;
        for &d in digits {
            if d == b':' {
                for part in [0.33, 0.67] {
                    let (cx, cy) = (left + wide * 0.19, top + tall * part);
                    self.shape((cx - thick, cy - thick, cx + thick, cy + thick), inks.quiet, 1.0, |px, py| (px - cx).abs().max((py - cy).abs()) - thick);
                }
                left += wide * 0.42;
                ink = inks.minute;
                continue;
            }
            let lit = LIT.get(d.wrapping_sub(b'0') as usize).copied().unwrap_or(0);
            let (l, r) = (left + wide * 0.14 + thick, left + wide * 0.86 - thick);
            let (t, m, f) = (top + thick, top + tall / 2.0, top + tall - thick);
            let gap = thick * 0.28;
            // a to g: the middle of each, its half length, and whether it lies.
            let all = [((l + r) / 2.0, t, true), (r, (t + m) / 2.0, false), (r, (m + f) / 2.0, false), ((l + r) / 2.0, f, true), (l, (m + f) / 2.0, false), (l, (t + m) / 2.0, false), ((l + r) / 2.0, m, true)];
            for (i, (cx, cy, lies)) in all.into_iter().enumerate() {
                let half = if lies { (r - l) / 2.0 } else { (m - t) / 2.0 } - gap;
                let (a, b) = if lies { (half + thick, thick) } else { (thick, half + thick) };
                let much = if lit >> i & 1 == 1 { 1.0 } else { 0.10 };
                self.shape((cx - a, cy - b, cx + a, cy + b), ink, much, |px, py| {
                    let (u, v) = if lies { ((px - cx).abs(), (py - cy).abs()) } else { ((py - cy).abs(), (px - cx).abs()) };
                    (v - thick).max((u + v - half) * 0.707)
                });
            }
            left += wide;
        }
    }

    /// Lamps in rows, five across and seven down to a digit.
    pub fn lamps(&mut self, (x, y, w, h): Place, digits: &[u8], inks: Inks) {
        const ROWS: [[u8; 7]; 10] = [[14, 17, 19, 21, 25, 17, 14], [4, 12, 4, 4, 4, 4, 14], [14, 17, 1, 2, 4, 8, 31], [31, 2, 4, 2, 1, 17, 14], [2, 6, 10, 18, 31, 2, 2],
            [31, 16, 30, 1, 1, 17, 14], [6, 8, 16, 30, 17, 17, 14], [31, 1, 2, 4, 8, 8, 8], [14, 17, 17, 14, 17, 17, 14], [14, 17, 17, 15, 1, 2, 12]];
        let across: usize = digits.iter().map(|&d| if d == b':' { 2 } else { 6 }).sum::<usize>().max(2) - 1;
        let step = (w / across as f32).min(h / 7.0);
        let (mut left, top) = (x + (w - step * across as f32) / 2.0, y + (h - step * 7.0) / 2.0);
        let mut ink = inks.hour;
        for &d in digits {
            let at = |c: usize, r: usize| (left + (c as f32 + 0.5) * step, top + (r as f32 + 0.5) * step);
            if d == b':' {
                self.disc(at(0, 2), step * 0.42, inks.quiet, 1.0);
                self.disc(at(0, 4), step * 0.42, inks.quiet, 1.0);
                left += 2.0 * step;
                ink = inks.minute;
                continue;
            }
            let rows = ROWS.get(d.wrapping_sub(b'0') as usize).copied().unwrap_or([0; 7]);
            for (r, bits) in rows.into_iter().enumerate() {
                for c in 0..5 {
                    let is_lit = bits >> (4 - c) & 1 == 1;
                    self.disc(at(c, r), step * if is_lit { 0.42 } else { 0.30 }, ink, if is_lit { 1.0 } else { 0.10 });
                }
            }
            left += 6.0 * step;
        }
    }

    /// A ring that closes while the hour goes by. What is within it is somebody else's.
    pub fn round(&mut self, (x, y, w, h): Place, minute: u32, inks: Inks) {
        let (cx, cy, r) = (x + w / 2.0, y + h / 2.0, w.min(h) / 2.0 - 2.0);
        let dot = |turn: f32| (cx + r * 0.95 * sin(turn), cy - r * 0.95 * cos(turn));
        for i in 0..60 {
            let gone = i <= minute;
            self.stroke((cx + r * 0.90 * sin(i as f32 * 6.0), cy - r * 0.90 * cos(i as f32 * 6.0)), (cx + r * sin(i as f32 * 6.0), cy - r * cos(i as f32 * 6.0)), r * 0.028, if gone { inks.minute } else { inks.quiet }, 1.0);
        }
        self.disc(dot(minute as f32 * 6.0), r * 0.055, inks.hour, 1.0);
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const INKS: Inks = Inks { hour: 0xffffff, minute: 0xffc23d, quiet: 0x888888 };

    #[test]
    fn every_clock_stays_where_it_is_put_and_is_laid_anywhere() {
        const W: usize = 260;
        const H: usize = 140;
        for which in 0..4 {
            let mut dots = [0u32; W * H];
            let mut o = Over { dots: &mut dots, w: W, h: H };
            let place = (20.0, 10.0, 220.0, 120.0);
            match which {
                0 => o.dial(place, (10, 9, Some(41)), INKS),
                1 => o.bars(place, b"12:58", INKS),
                2 => o.lamps(place, b"03:47", INKS),
                _ => o.round(place, 33, INKS),
            }
            let there: Vec<u32> = o.dots.iter().map(|&d| there(d)).collect();
            assert!(there.iter().filter(|&&v| v > 20).count() > 200, "{which} drew nothing");
            for (i, v) in there.into_iter().enumerate() {
                let inside = (18..242).contains(&(i % W)) && (8..132).contains(&(i / W));
                assert!(v <= 32 && (inside || v == 0), "{which} at {i}");
            }
            o.shade();
            let part = o.bounds();
            assert!(part.2 > 90 && part.3 > 60 && part.0 + part.2 <= W && part.1 + part.3 <= H);
            let mut sheet = vec![0x7befu16; W * H];
            let (a, b) = sheet.split_at_mut(W * 50);
            o.lay(&mut Paper { px: a, w: W, h: 50 }, 0, part, true);
            o.lay(&mut Paper { px: b, w: W, h: H - 50 }, 50, part, true);
            assert!(sheet[..W * 50].iter().any(|&c| c != 0x7bef) && sheet[W * 50..].iter().any(|&c| c != 0x7bef));
        }
    }

    #[test]
    fn the_shade_lies_round_what_is_there() {
        let mut dots = [0u32; 900];
        (10..20).for_each(|i| dots[15 * 30 + i] = 32 << 16);
        let mut o = Over { dots: &mut dots, w: 30, h: 30 };
        o.shade();
        assert!(o.dots[17 * 30 + 15] >> 24 > 0 && o.dots[0] == 0 && o.dots[899] == 0);
        assert!((5..10).contains(&o.bounds().0));
    }
}
