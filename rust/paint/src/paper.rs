//! Smooth round shapes on a small sheet of pixels, for the widgets that are pictures: rings, hands and
//! curves. Every shape is told by how far a pixel is from it.

use crate::vinyl::{angle, cos, fine, mix, over, pack, plain, root, sin, split, BAYER};

pub struct Paper<'a> {
    pub px: &'a mut [u16],
    pub w: usize,
    pub h: usize,
}

/// A row the other way round, two dots at a time: that is a word of the memory.
pub fn turned(to: &mut [u16], from: &[u16]) {
    for (to, from) in to.chunks_exact_mut(2).zip(from.rchunks_exact(2)) {
        to[0] = from[1];
        to[1] = from[0];
    }
}

impl Paper<'_> {
    pub fn fill(&mut self, rgb: u32) {
        self.px.fill(plain(rgb));
    }

    /// Lays a colour where `off` is below zero, softly at the edge, within a box.
    fn lay(&mut self, (x0, y0, x1, y1): (f32, f32, f32, f32), rgb: u32, much: f32, off: impl Fn(f32, f32) -> f32) {
        self.lay_rows((x0, x1), ((y0 - 1.0).max(0.0) as usize, (y1 + 2.0).max(0.0) as usize), rgb, much, off);
    }
    #[inline(always)]
    fn lay_rows(&mut self, (x0, x1): (f32, f32), (top, foot): (usize, usize), rgb: u32, much: f32, off: impl Fn(f32, f32) -> f32) {
        let (from, to) = ((x0 - 1.0).max(0.0) as usize, ((x1 + 2.0).max(0.0) as usize).min(self.w));
        for y in top..foot.min(self.h) {
            self.lay_dots((from, to), y, plain(rgb), much, &off);
        }
    }
    #[inline(always)]
    fn lay_dots(&mut self, (from, to): (usize, usize), y: usize, c: u16, much: f32, off: &impl Fn(f32, f32) -> f32) {
        let from = from.min(self.w);
        let Some(row) = self.px.get_mut(y * self.w + from..y * self.w + to.max(from)) else { return };
        for (i, cell) in row.iter_mut().enumerate() {
            let part = (0.5 - off((from + i) as f32 + 0.5, y as f32 + 0.5)).clamp(0.0, 1.0);
            if part > 0.0 {
                *cell = mix(*cell, c, (part * much * 32.0) as u32);
            }
        }
    }

    pub fn disc(&mut self, x: f32, y: f32, r: f32, rgb: u32) {
        self.lay((x - r, y - r, x + r, y + r), rgb, 1.0, |px, py| root((px - x) * (px - x) + (py - y) * (py - y)) - r);
    }

    /// A disc one sees through: `much` of it, 0 to 1.
    pub fn veil(&mut self, x: f32, y: f32, r: f32, rgb: u32, much: f32) {
        self.lay((x - r, y - r, x + r, y + r), rgb, much, |px, py| root((px - x) * (px - x) + (py - y) * (py - y)) - r);
    }

    /// A disc drawn wider or flatter, `a` to each side and `b` up and down.
    pub fn oval(&mut self, x: f32, y: f32, a: f32, b: f32, rgb: u32, much: f32) {
        let (a, b) = (a.max(1.0), b.max(1.0));
        self.lay((x - a, y - b, x + a, y + b), rgb, much, |px, py| {
            let (u, v) = ((px - x) / a, (py - y) / b);
            let far = root(u * u + v * v);
            if far < 0.5 {
                return -1.0;
            }
            // How far off it is, by how steep that is here.
            let steep = root(u * u / (a * a) + v * v / (b * b)).max(1e-6);
            far * (far - 1.0) / steep
        });
    }

    /// A box with round corners around (x, y), turned by some degrees.
    pub fn tile(&mut self, x: f32, y: f32, w: f32, h: f32, r: f32, turned: f32, rgb: u32) {
        let (c, s) = (cos(turned), sin(turned));
        let (hw, hh) = (w / 2.0, h / 2.0);
        if turned == 0.0 && w > 24.0 {
            // Most of it is neither edge nor corner.
            let off = |px: f32, py: f32| {
                let (u, v) = ((px - x).abs() - hw + r, (py - y).abs() - hh + r);
                root(u.max(0.0) * u.max(0.0) + v.max(0.0) * v.max(0.0)) + u.max(v).min(0.0) - r
            };
            for row in (y - hh - 1.0).max(0.0) as usize..((y + hh + 2.0).max(0.0) as usize).min(self.h) {
                let down = (row as f32 + 0.5 - y).abs();
                let clear = if down <= hh - r.max(1.0) { hw - 1.0 } else if down <= hh - 1.0 { hw - r - 1.0 } else { 0.0 };
                let (a, b) = ((x - clear).max(0.0) as usize + 1, ((x + clear).max(0.0) as usize).min(self.w));
                if a >= b {
                    self.lay_rows((x - hw, x + hw), (row, row + 1), rgb, 1.0, off);
                    continue;
                }
                self.px[row * self.w + a..row * self.w + b].fill(plain(rgb));
                self.lay_dots(((x - hw - 1.0).max(0.0) as usize, a), row, plain(rgb), 1.0, &off);
                self.lay_dots((b, ((x + hw + 2.0).max(0.0) as usize).min(self.w)), row, plain(rgb), 1.0, &off);
            }
            return;
        }
        let (ox, oy) = (hw * c.abs() + hh * s.abs(), hw * s.abs() + hh * c.abs());
        self.lay((x - ox, y - oy, x + ox, y + oy), rgb, 1.0, |px, py| {
            let (dx, dy) = (px - x, py - y);
            let (u, v) = ((dx * c + dy * s).abs() - hw + r, (dy * c - dx * s).abs() - hh + r);
            root(u.max(0.0) * u.max(0.0) + v.max(0.0) * v.max(0.0)) + u.max(v).min(0.0) - r
        });
    }

    /// A plain box, what of it is on the sheet.
    pub fn block(&mut self, x: i32, y: i32, w: i32, h: i32, rgb: u32) {
        let held = |v: i32, most: usize| v.clamp(0, most as i32) as usize;
        let (from, to) = (held(x, self.w), held(x + w, self.w));
        for row in held(y, self.h)..held(y + h, self.h) {
            self.px[row * self.w + from..row * self.w + to].fill(plain(rgb));
        }
    }

    /// From one colour at the head to another at the foot.
    pub fn fade(&mut self, head: u32, foot: u32) {
        let (a, h) = (split(head), self.h as f32);
        for (y, row) in self.px.chunks_exact_mut(self.w).enumerate() {
            let c = over(a, foot, y as f32 / h);
            let four: [u16; 4] = core::array::from_fn(|x| fine(c, x, y));
            row.iter_mut().enumerate().for_each(|(x, to)| *to = four[x % 4]);
        }
    }

    /// A square picture over all of the sheet; what sticks out is cut off.
    pub fn cover(&mut self, from: &[u16], side: usize) {
        if side < 2 || from.len() < side * side {
            return;
        }
        let step = ((side - 1) << 16) / self.w.max(self.h);
        let (left, top) = ((self.h.saturating_sub(self.w)) / 2 * step, (self.w.saturating_sub(self.h)) / 2 * step);
        for (y, row) in self.px.chunks_exact_mut(self.w).enumerate() {
            let v = top + y * step;
            let (at, fy) = (((v >> 16).min(side - 2)) * side, (v >> 11 & 31) as u32);
            for (x, to) in row.iter_mut().enumerate() {
                let u = left + x * step;
                let (i, fx) = (at + (u >> 16).min(side - 2), (u >> 11 & 31) as u32);
                *to = mix(mix(from[i], from[i + 1], fx), mix(from[i + side], from[i + side + 1], fx), fy);
            }
        }
    }

    /// Darker and darker from row `top` on, so that words can be read there.
    pub fn dusk(&mut self, top: usize) {
        let tall = (self.h - top.min(self.h)).max(1) as u32;
        for (y, row) in self.px.chunks_exact_mut(self.w).enumerate().skip(top) {
            // In eighths of a step, the rest spread over neighbours, so that no band is seen.
            let much = (y - top) as u32 * 8 * 28 / tall;
            row.iter_mut().enumerate().for_each(|(x, c)| {
                let spread = [0, 4, 1, 5, 6, 2, 7, 3][(x & 3) + (y & 1) * 4];
                *c = mix(*c, 0, ((much + spread) / 8).min(26));
            });
        }
    }

    /// Cuts the corners off, down to the ground it lies on.
    pub fn round(&mut self, r: f32, ground: u32) {
        self.cut(r, ground, true);
    }
    /// The two at the foot alone.
    pub fn round_foot(&mut self, r: f32, ground: u32) {
        self.cut(r, ground, false);
    }
    fn cut(&mut self, r: f32, ground: u32, has_head: bool) {
        let (c, n) = (plain(ground), (r as usize).min(self.w / 2).min(self.h / 2));
        for y in 0..n {
            for x in 0..n {
                let (dx, dy) = (r - x as f32 - 0.5, r - y as f32 - 0.5);
                let much = (root(dx * dx + dy * dy) - r + 0.5).clamp(0.0, 1.0);
                if much > 0.0 {
                    let all = [(x, self.h - 1 - y), (self.w - 1 - x, self.h - 1 - y), (x, y), (self.w - 1 - x, y)];
                    for &(x, y) in &all[..if has_head { 4 } else { 2 }] {
                        let cell = &mut self.px[y * self.w + x];
                        *cell = mix(*cell, c, (much * 32.0) as u32);
                    }
                }
            }
        }
    }

    /// A stroke with round ends.
    pub fn line(&mut self, (ax, ay): (f32, f32), (bx, by): (f32, f32), wide: f32, rgb: u32) {
        let (dx, dy) = (bx - ax, by - ay);
        let long = (dx * dx + dy * dy).max(0.001);
        let r = wide / 2.0;
        let (top, foot) = (ay.min(by), ay.max(by));
        if dx == 0.0 && wide < 12.0 && foot - top > 2.0 {
            // Upright, as the lines of a scale are: between its ends one row is like the next.
            let from = (ax - r - 1.0).max(0.0) as usize;
            let to = ((ax + r + 2.0).max(0.0) as usize).min(self.w).min(from + 16);
            let much: [u32; 16] = core::array::from_fn(|i| ((0.5 + r - ((from + i) as f32 + 0.5 - ax).abs()).clamp(0.0, 1.0) * 32.0) as u32);
            let c = plain(rgb);
            for y in (top - r - 1.0).max(0.0) as usize..((foot + r + 2.0).max(0.0) as usize).min(self.h) {
                let at = y as f32 + 0.5;
                if at < top || at > foot {
                    let past = if at < top { top - at } else { at - foot };
                    self.lay_dots((from, to), y, c, 1.0, &|px, _| root((px - ax) * (px - ax) + past * past) - r);
                } else if from < to {
                    for (cell, &much) in self.px[y * self.w + from..y * self.w + to].iter_mut().zip(&much) {
                        if much > 0 {
                            *cell = mix(*cell, c, much);
                        }
                    }
                }
            }
            return;
        }
        // Row by row, and in each only where it is: the box around a slanting one is nearly all empty.
        for y in (ay.min(by) - r - 1.0).max(0.0) as usize..((ay.max(by) + r + 2.0).max(0.0) as usize).min(self.h) {
            let (up, down) = (y as f32 - r - 0.5 - ay, y as f32 + r + 1.5 - ay);
            let (mut from, mut to) = (0.0f32, 1.0f32);
            if dy.abs() > 0.01 {
                let (a, b) = (up / dy, down / dy);
                (from, to) = (a.min(b).clamp(0.0, 1.0), a.max(b).clamp(0.0, 1.0));
            }
            let (a, b) = (ax + dx * from, ax + dx * to);
            let y = y as f32;
            self.lay_rows((a.min(b) - r, a.max(b) + r), (y as usize, y as usize + 1), rgb, 1.0, |px, py| {
                let t = (((px - ax) * dx + (py - ay) * dy) / long).clamp(0.0, 1.0);
                let (ox, oy) = (px - ax - t * dx, py - ay - t * dy);
                root(ox * ox + oy * oy) - r
            });
        }
    }

    /// Part of a ring, clockwise from the top, with round ends. `turn` of 1 is all of it.
    pub fn ring(&mut self, (x, y): (f32, f32), r: f32, wide: f32, turn: f32, rgb: u32) {
        let turn = turn.clamp(0.0, 1.0);
        if turn <= 0.0 {
            return;
        }
        let (half, out) = (wide / 2.0, r + wide / 2.0);
        let sweep = turn * 360.0;
        let end = (x + r * sin(sweep), y - r * cos(sweep));
        self.lay((x - out, y - out, x + out, y + out), rgb, 1.0, |px, py| {
            let (dx, dy) = (px - x, py - y);
            let far = root(dx * dx + dy * dy);
            if (far - r).abs() > half + 1.0 {
                return 1.0;
            }
            let at = angle(dx, dy) + 90.0;
            let at = if at < 0.0 { at + 360.0 } else { at };
            if turn >= 1.0 || at <= sweep {
                return (far - r).abs() - half;
            }
            let to = |(cx, cy): (f32, f32)| root((px - cx) * (px - cx) + (py - cy) * (py - cy)) - half;
            to((x, y - r)).min(to(end))
        });
    }

    /// Everything below a line, fading out towards `foot`.
    pub fn under(&mut self, line: &[(f32, f32)], foot: f32, rgb: u32) {
        let parts = |c: u16| [(c >> 11) as f32, (c >> 5 & 63) as f32, (c & 31) as f32];
        let on = parts(plain(rgb));
        for pair in line.windows(2) {
            let ((ax, ay), (bx, by)) = (pair[0], pair[1]);
            for x in ax.max(0.0) as usize..(bx.max(0.0) as usize).min(self.w) {
                let top = ay + (by - ay) * (x as f32 - ax) / (bx - ax).max(1.0);
                for y in top.max(0.0) as usize..(foot as usize).min(self.h) {
                    let much = (foot - y as f32) / (foot - top).max(1.0);
                    let cell = &mut self.px[y * self.w + x];
                    // Its steps are hidden in a fine pattern, as the light of the stage does.
                    let (was, d) = (parts(*cell), (BAYER[y % 4 * 4 + x % 4] + 0.5) / 16.0);
                    let part = |i: usize| was[i] + (on[i] - was[i]) * much * 0.42 + d;
                    *cell = pack(part(0), part(1), part(2));
                }
            }
        }
    }

    /// The moon, `age` of a turn after new: 0.25 is the first quarter, 0.5 full.
    pub fn moon(&mut self, x: f32, y: f32, r: f32, age: f32, light: u32, dark: u32) {
        self.disc(x, y, r, dark);
        let bend = cos(age * 360.0);
        let grows = age < 0.5;
        self.lay((x - r, y - r, x + r, y + r), light, 1.0, |px, py| {
            let (dx, dy) = (px - x, py - y);
            let half = root(r * r - dy * dy);
            // The edge of the shadow is half an ellipse.
            let inside = if grows { half * bend - dx } else { dx + half * bend };
            inside.max(root(dx * dx + dy * dy) - r)
        });
    }
}

/// How far the moon is on its way from new to new, for a day counted from the first of 1970.
pub fn moon_age(day: i32) -> f32 {
    // It was new on 6 January 2000 at 18:14, day 10962.76.
    const MONTH: f32 = 29.530_588;
    let since = day - 10962;
    // In whole and thousandth days first: a float cannot hold both the years and the hours.
    let turns = (since as f32 - 0.26) / MONTH;
    let part = turns - turns as i32 as f32;
    if part < 0.0 { part + 1.0 } else { part }
}
/// Days since the first of 1970.
pub fn day_number(year: i32, month: i32, day: i32) -> i32 {
    let y = if month <= 2 { year - 1 } else { year };
    let m = (month + 9) % 12;
    365 * y + y / 4 - y / 100 + y / 400 + (153 * m + 2) / 5 + day - 1 - 719468
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn days_are_counted_across_leap_years() {
        assert_eq!(day_number(1970, 1, 1), 0);
        assert_eq!(day_number(2000, 3, 1) - day_number(2000, 2, 28), 2);
        assert_eq!(day_number(2026, 12, 31) - day_number(2026, 1, 1), 364);
    }

    #[test]
    fn the_moon_is_full_and_new_when_the_almanac_says_so() {
        // New on 12 August 2026 (a total eclipse of the sun); full on 28 August 2026.
        let new = moon_age(day_number(2026, 8, 12));
        assert!(new < 0.04 || new > 0.96, "{new}");
        let full = moon_age(day_number(2026, 8, 28));
        assert!((full - 0.5).abs() < 0.04, "{full}");
    }

    #[test]
    fn a_picture_covers_a_sheet_of_any_shape_and_its_corners_go() {
        let from: Vec<u16> = (0..20 * 20).map(|i| if i % 20 < 10 { 0xf800 } else { 0x001f }).collect();
        for (w, h) in [(154, 111), (111, 480), (984, 111), (30, 30)] {
            let mut px = vec![0x1234; w * h];
            let mut p = Paper { px: &mut px, w, h };
            p.cover(&from, 20);
            p.dusk(h - 20);
            p.dusk(h + 5);
            p.round(28.0, 0xffffff);
            p.block(-5, -5, 3, 9999, 0);
            assert!(!px.contains(&0x1234));
            assert_eq!((px[0], px[w - 1], px[w * h - 1]), (0xffff, 0xffff, 0xffff));
            // The middle of the picture is in the middle of the sheet.
            assert!(px[h / 3 * w + 2] >> 11 > 20 && px[h / 3 * w + w - 3] & 31 > 20, "{w} {h}");
        }
    }

    #[test]
    fn a_stroke_misses_none_of_its_dots() {
        let ends = [((8.0, 9.0), (70.0, 40.0)), ((70.0, 9.5), (8.2, 9.5)), ((30.0, 5.0), (30.0, 50.0)), ((60.0, 48.0), (20.0, 4.0)), ((40.0, 20.0), (40.0, 20.0)), ((33.3, 41.7), (33.3, 12.2)), ((0.4, -5.0), (0.4, 20.0)), ((79.6, 20.0), (79.6, 80.0)), ((-9.0, 70.0), (95.0, -8.0)), ((5.0, 30.0), (75.0, 30.02))];
        for (a, b) in ends {
            for wide in [1.2, 3.0, 8.4] {
                let (mut one, mut two) = (vec![0; 80 * 60], vec![0; 80 * 60]);
                Paper { px: &mut one, w: 80, h: 60 }.line(a, b, wide, 0xffffff);
                let (dx, dy) = (b.0 - a.0, b.1 - a.1);
                let long = (dx * dx + dy * dy).max(0.001);
                Paper { px: &mut two, w: 80, h: 60 }.lay((-9.0, -9.0, 99.0, 99.0), 0xffffff, 1.0, |x, y| {
                    let t = (((x - a.0) * dx + (y - a.1) * dy) / long).clamp(0.0, 1.0);
                    let (ox, oy) = (x - a.0 - t * dx, y - a.1 - t * dy);
                    root(ox * ox + oy * oy) - wide / 2.0
                });
                assert!(one == two, "{a:?} {b:?} {wide}");
            }
        }
    }

    #[test]
    fn a_box_is_the_same_as_dot_by_dot() {
        for (x, y, w, h, r) in [(40.0, 30.0, 60.0, 40.0, 12.0), (39.7, 30.3, 61.5, 20.2, 10.1), (10.0, 10.0, 70.0, 50.0, 0.0), (70.0, 55.0, 40.4, 30.0, 15.0), (40.0, 30.0, 200.0, 200.0, 9.0), (40.2, 30.0, 30.0, 6.0, 3.0), (40.0, 30.0, 26.0, 50.0, 13.0)] {
            let (mut one, mut two) = (vec![0x1234; 80 * 60], vec![0x1234; 80 * 60]);
            Paper { px: &mut one, w: 80, h: 60 }.tile(x, y, w, h, r, 0.0, 0xffc23d);
            Paper { px: &mut two, w: 80, h: 60 }.lay((-9.0, -9.0, 99.0, 99.0), 0xffc23d, 1.0, |px, py| {
                let (u, v) = ((px - x).abs() - w / 2.0 + r, (py - y).abs() - h / 2.0 + r);
                root(u.max(0.0) * u.max(0.0) + v.max(0.0) * v.max(0.0)) + u.max(v).min(0.0) - r
            });
            assert!(one == two, "{x} {y} {w} {h} {r}");
        }
    }

    #[test]
    fn nothing_is_drawn_off_the_sheet() {
        let mut px = vec![0; 40 * 30];
        let mut p = Paper { px: &mut px, w: 40, h: 30 };
        p.disc(-5.0, 40.0, 30.0, 0xffffff);
        p.disc(200.0, -90.0, 10.0, 0xffffff);
        p.line((-20.0, -20.0), (90.0, 70.0), 6.0, 0xff0000);
        p.ring((20.0, 15.0), 30.0, 8.0, 0.7, 0x00ff00);
        p.under(&[(0.0, -4.0), (20.0, 9.0), (90.0, 12.0)], 60.0, 0xff);
        p.moon(38.0, 2.0, 20.0, 0.3, 0xffffff, 0x222222);
    }

    /// PAPER=<folder> cargo test paper
    #[test]
    fn a_sheet_to_look_at() {
        let Ok(to) = std::env::var("PAPER") else { return };
        let mut px = vec![0; 600 * 120];
        let mut p = Paper { px: &mut px, w: 600, h: 120 };
        p.fill(0x232328);
        p.ring((60.0, 60.0), 44.0, 12.0, 1.0, 0x34343a);
        p.ring((60.0, 60.0), 44.0, 12.0, 0.68, 0xffc23d);
        for (i, age) in [0.1, 0.25, 0.4, 0.5, 0.65, 0.75, 0.9].iter().enumerate() {
            p.moon(160.0 + i as f32 * 64.0, 60.0, 28.0, *age, 0xf6f4ef, 0x3a3a44);
        }
        let mut file = b"P6 600 120 255\n".to_vec();
        px.iter().for_each(|c| file.extend([(c >> 11 << 3) as u8, (c >> 5 << 2) as u8, (c << 3) as u8]));
        std::fs::write(format!("{to}/paper.ppm"), file).unwrap();
    }
}
