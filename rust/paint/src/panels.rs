//! Instruments as large as the glass, for the clock to stand on: a pair of gauges, a radar for orbs, the view of a
//! pilot, a cassette, a honeycomb that glows and a sonar. What never moves is drawn once into a bed; every picture
//! after that is made strip by strip, so that two cores may share it.

use crate::paper::Paper;
use crate::vinyl::{angle, cos, mix, plain, root, sin, BAYER};

pub const GAUGES: u8 = 0;
pub const ORBS: u8 = 1;
pub const PILOT: u8 = 2;
pub const TAPE: u8 = 3;
pub const CELLS: u8 = 4;
pub const SONAR: u8 = 5;

#[derive(Clone, Copy)]
pub struct Now {
    /// Seconds it has been up.
    pub s: f32,
    pub hour: u32,
    pub minute: u32,
    /// With its fraction.
    pub second: f32,
    /// What is left in the battery, 0 to 1.
    pub cell: f32,
    pub accent: u32,
}

/// Where the clock stands on it: left, top, wide, high.
pub fn room(kind: u8, w: i32, h: i32) -> (i32, i32, i32, i32) {
    let is_tall = h > w;
    let part = |x: i32, y: i32, a: i32, b: i32| (w * x / 1000, h * y / 1000, w * a / 1000, h * b / 1000);
    match (kind, is_tall) {
        (ORBS, false) => part(80, 560, 840, 340),
        (ORBS, true) => part(120, 700, 760, 210),
        (PILOT, _) => {
            let (x, y, a, b) = board(w as f32, h as f32);
            ((x - a * 0.45) as i32, (y - b * 0.41) as i32, (a * 0.90) as i32, (b * 0.82) as i32)
        }
        (TAPE, _) => {
            let c = Case::of(w as f32, h as f32);
            ((c.x - c.a * 0.47) as i32, (c.top + c.b * 0.05) as i32, (c.a * 0.94) as i32, (c.b * 0.84) as i32)
        }
        (CELLS, false) => part(60, 300, 880, 400),
        (CELLS, true) => part(60, 370, 880, 260),
        _ => part(60, 120, 880, 760),
    }
}

/// Never moves; `p` is all of the glass.
pub fn bed(kind: u8, p: &mut Paper) {
    match kind {
        GAUGES => gauges_bed(p),
        ORBS => orbs_bed(p),
        TAPE => tape_bed(p),
        SONAR => sonar_bed(p),
        _ => p.fill(0),
    }
}
/// The glass `h` rows high as it is now, of which `p` is the strip from row `top` on.
pub fn draw(kind: u8, p: &mut Paper, top: usize, h: usize, bed: &[u16], now: &Now) {
    if matches!(kind, GAUGES | ORBS | TAPE) {
        p.px.copy_from_slice(&bed[top * p.w..(top + p.h) * p.w]);
    }
    match kind {
        GAUGES => gauges(p, top as f32, h as f32, now),
        ORBS => orbs(p, top as f32, h as f32, now),
        PILOT => pilot(p, top as f32, h as f32, now),
        TAPE => tape(p, top as f32, h as f32, now),
        CELLS => cells(p, top as f32, h as f32, now),
        _ => sonar(p, top, h, bed, now),
    }
}

/// Between two colours.
pub fn blend(a: u32, b: u32, much: f32) -> u32 {
    let m = (much.clamp(0.0, 1.0) * 256.0) as u32;
    let one = |by: u32| ((a >> by & 255) * (256 - m) + (b >> by & 255) * m) >> 8 << by;
    one(16) | one(8) | one(0)
}

impl Paper<'_> {
    /// A whole ring of which only its own dots are looked at.
    pub fn hoop(&mut self, x: f32, y: f32, r: f32, wide: f32, rgb: u32, much: f32) {
        self.sector(x, y, r, wide, rgb, much, |_, _| true);
    }
    /// The dots of a ring that `is_in`, told from its middle.
    fn sector(&mut self, x: f32, y: f32, r: f32, wide: f32, rgb: u32, much: f32, is_in: impl Fn(f32, f32) -> bool) {
        let (c, half) = (plain(rgb), wide / 2.0);
        let (far, near) = (r + half + 1.0, (r - half - 1.0).max(0.0));
        for row in (y - far).max(0.0) as usize..((y + far).max(0.0) as usize + 1).min(self.h) {
            let dy = row as f32 + 0.5 - y;
            if dy.abs() >= far {
                continue;
            }
            let (out, within) = (root(far * far - dy * dy), root(near * near - dy * dy));
            let held = |v: f32| v.clamp(0.0, self.w as f32) as usize;
            let sides = if within > 0.0 { [(held(x - out), held(x - within + 1.0)), (held(x + within), held(x + out + 1.0))] } else { [(held(x - out), held(x + out + 1.0)), (0, 0)] };
            for (from, to) in sides {
                for col in from..to {
                    let dx = col as f32 + 0.5 - x;
                    let part = (half + 0.5 - (root(dx * dx + dy * dy) - r).abs()).clamp(0.0, 1.0);
                    if part > 0.0 && is_in(dx, dy) {
                        let cell = &mut self.px[row * self.w + col];
                        *cell = mix(*cell, c, (part * much * 32.0) as u32);
                    }
                }
            }
        }
    }
    /// A light without an edge.
    pub fn glow(&mut self, x: f32, y: f32, r: f32, rgb: u32, much: f32) {
        let c = plain(rgb);
        for row in (y - r).max(0.0) as usize..((y + r).max(0.0) as usize).min(self.h) {
            let dy = row as f32 + 0.5 - y;
            let half = root(r * r - dy * dy);
            for col in (x - half).max(0.0) as usize..((x + half).max(0.0) as usize).min(self.w) {
                let dx = col as f32 + 0.5 - x;
                let off = 1.0 - (dx * dx + dy * dy) / (r * r);
                // Its steps are hidden in a fine pattern.
                let part = (off * off * much * 32.0 + BAYER[row % 4 * 4 + col % 4] / 16.0).clamp(0.0, 32.0);
                let cell = &mut self.px[row * self.w + col];
                *cell = mix(*cell, c, part as u32);
            }
        }
    }
    /// A long line that is more level than steep: at `y` in column `x`, falling by `slope`; from one column to another.
    fn level(&mut self, (x, y): (f32, f32), slope: f32, wide: f32, (from, to): (f32, f32), rgb: u32, much: f32) {
        let c = plain(rgb);
        for col in from.max(0.0) as usize..(to.max(0.0) as usize).min(self.w) {
            let mid = y + (col as f32 + 0.5 - x) * slope;
            for row in (mid - wide / 2.0 - 1.0).max(0.0) as usize..((mid + wide / 2.0 + 2.0).max(0.0) as usize).min(self.h) {
                let part = (wide / 2.0 + 0.5 - (row as f32 + 0.5 - mid).abs()).clamp(0.0, 1.0);
                let cell = &mut self.px[row * self.w + col];
                *cell = mix(*cell, c, (part * much * 32.0) as u32);
            }
        }
    }
    /// The same more steep than level: at `x` in row `y`, going right by `slope`.
    fn steep(&mut self, (x, y): (f32, f32), slope: f32, wide: f32, rgb: u32, much: f32) {
        let c = plain(rgb);
        for row in 0..self.h {
            let mid = x + (row as f32 + 0.5 - y) * slope;
            for col in (mid - wide / 2.0 - 1.0).max(0.0) as usize..((mid + wide / 2.0 + 2.0).max(0.0) as usize).min(self.w) {
                let part = (wide / 2.0 + 0.5 - (col as f32 + 0.5 - mid).abs()).clamp(0.0, 1.0);
                let cell = &mut self.px[row * self.w + col];
                *cell = mix(*cell, c, (part * much * 32.0) as u32);
            }
        }
    }
    /// Three corners.
    fn wedge(&mut self, a: (f32, f32), b: (f32, f32), c: (f32, f32), rgb: u32) {
        let ink = plain(rgb);
        let side = |p: (f32, f32), q: (f32, f32), x: f32, y: f32| ((q.0 - p.0) * (y - p.1) - (q.1 - p.1) * (x - p.0)) / root((q.0 - p.0) * (q.0 - p.0) + (q.1 - p.1) * (q.1 - p.1)).max(0.01);
        let turn = if side(a, b, c.0, c.1) < 0.0 { -1.0 } else { 1.0 };
        let (l, r) = (a.0.min(b.0).min(c.0), a.0.max(b.0).max(c.0));
        let (t, f) = (a.1.min(b.1).min(c.1), a.1.max(b.1).max(c.1));
        for row in (t - 1.0).max(0.0) as usize..((f + 2.0).max(0.0) as usize).min(self.h) {
            for col in (l - 1.0).max(0.0) as usize..((r + 2.0).max(0.0) as usize).min(self.w) {
                let (x, y) = (col as f32 + 0.5, row as f32 + 0.5);
                let within = (side(a, b, x, y) * turn).min(side(b, c, x, y) * turn).min(side(c, a, x, y) * turn);
                let part = (within + 0.5).clamp(0.0, 1.0);
                if part > 0.0 {
                    let cell = &mut self.px[row * self.w + col];
                    *cell = mix(*cell, ink, (part * 32.0) as u32);
                }
            }
        }
    }
}

/* ---------------------------------------------------------------- two gauges */

/// Of the hours and of the minutes: their middles, and how large they are.
pub fn gauges_at(w: f32, h: f32) -> [(f32, f32, f32); 2] {
    if w > h {
        let r = (h * 0.44).min(w * 0.236);
        [(w * 0.252, h / 2.0, r), (w * 0.748, h / 2.0, r)]
    } else {
        let r = (w * 0.44).min(h * 0.236);
        [(w / 2.0, h * 0.252, r), (w / 2.0, h * 0.748, r)]
    }
}
/// The way a part of the scale lies, clockwise from the top.
pub fn gauge_turn(part: f32) -> f32 {
    part * 270.0 - 135.0
}
const RED: u32 = 0xff4438;
fn gauges_bed(p: &mut Paper) {
    p.fill(0x050507);
    for (n, (x, y, r)) in gauges_at(p.w as f32, p.h as f32).into_iter().enumerate() {
        p.disc(x, y, r, 0x3a3d47);
        p.disc(x, y, r * 0.988, 0x0a0a0e);
        p.glow(x, y - r * 0.2, r * 0.95, 0x262a38, 0.9);
        p.hoop(x, y, r * 0.55, 2.0, 0x2c2f3b, 1.0);
        let at = |turn: f32, far: f32| (x + r * far * sin(turn), y - r * far * cos(turn));
        let (all, long) = if n == 0 { (48, 4) } else { (60, 10) };
        for i in 0..=all {
            let turn = gauge_turn(i as f32 / all as f32);
            let is_long = i % long == 0;
            // The last sixth is red, as on any engine.
            let ink = if i * 6 >= all * 5 { RED } else if is_long { 0xf2f1ee } else { 0x7a7d88 };
            p.line(at(turn, if is_long { 0.86 } else { 0.90 }), at(turn, 0.94), r * if is_long { 0.018 } else { 0.009 }, ink);
        }
    }
}
fn gauges(p: &mut Paper, top: f32, h: f32, now: &Now) {
    let minutes = now.minute as f32 + now.second / 60.0;
    let parts = [((now.hour % 12) as f32 + minutes / 60.0) / 12.0, minutes / 60.0];
    for ((x, y, r), part) in gauges_at(p.w as f32, h).into_iter().zip(parts) {
        let y = y - top;
        if y + r < 0.0 || y - r > p.h as f32 {
            continue;
        }
        let turn = gauge_turn(part);
        // What has gone by, lit along the rim.
        let (sx, sy) = (sin(turn), -cos(turn));
        let gone = |dx: f32, dy: f32| {
            // Told by which side of the needle and of the start a dot is on, without an angle.
            let past_start = (-0.7071) * dy - 0.7071 * dx; // clockwise of the start, by the cross product
            let before_hand = sx * dy - sy * dx;
            if part <= 2.0 / 3.0 { past_start >= 0.0 && before_hand <= 0.0 } else { past_start >= 0.0 || before_hand <= 0.0 }
        };
        p.sector(x, y, r * 0.972, r * 0.026, now.accent, 1.0, gone);
        let at = |far: f32, off: f32| (x + r * (far * sx - off * sy), y + r * (far * sy + off * sx));
        p.glow(at(0.66, 0.0).0, at(0.66, 0.0).1, r * 0.17, now.accent, 0.5);
        p.wedge(at(0.80, 0.0), at(0.565, 0.034), at(0.565, -0.034), now.accent);
    }
    // The second runs round the minutes.
    let (x, y, r) = gauges_at(p.w as f32, h)[1];
    let turn = now.second * 6.0;
    p.disc(x + r * 0.55 * sin(turn), y - top - r * 0.55 * cos(turn), r * 0.024, 0xf2f1ee);
}

/* ---------------------------------------------------------------- a radar for orbs */

const GLASS: u32 = 0x4f6f45;
const NET: u32 = 0x9ebe96;
fn orbs_frame(w: f32, h: f32) -> (f32, f32) {
    (w.min(h) * 0.045, w.min(h) * 0.13) // how wide the case is, how round
}
fn orbs_bed(p: &mut Paper) {
    let (w, h) = (p.w as f32, p.h as f32);
    let (rim, round) = orbs_frame(w, h);
    p.fill(GLASS);
    p.glow(w / 2.0, h / 2.0, w.max(h) * 0.62, 0x74975f, 0.8);
    let step = w.min(h) / 7.5;
    for i in -9..=9 {
        let off = i as f32 * step * 1.064;
        p.steep((w / 2.0 + off, h / 2.0), -0.364, 2.4, NET, 0.85);
        p.level((w / 2.0, h / 2.0 + off), 0.364, 2.4, (0.0, w), NET, 0.85);
    }
    // The case around it, inked as if by hand.
    let edge = |p: &mut Paper, inset: f32, rgb: u32| {
        let (c, half_w, half_h, r) = (plain(rgb), w / 2.0 - inset, h / 2.0 - inset, (round - inset + rim).max(1.0));
        for y in 0..p.h {
            for x in 0..p.w {
                let (qx, qy) = ((x as f32 + 0.5 - w / 2.0).abs() - half_w + r, (y as f32 + 0.5 - h / 2.0).abs() - half_h + r);
                if qx < 0.0 && qy < r - 2.0 || qy < 0.0 && qx < r - 2.0 {
                    continue;
                }
                let off = root(qx.max(0.0) * qx.max(0.0) + qy.max(0.0) * qy.max(0.0)) + qx.max(qy).min(0.0) - r;
                let part = (off + 0.5).clamp(0.0, 1.0);
                p.px[y * p.w + x] = mix(p.px[y * p.w + x], c, (part * 32.0) as u32);
            }
        }
    };
    edge(p, rim + 3.0, 0x30302a);
    edge(p, rim, 0xd0d2c4);
    edge(p, rim * 0.45, 0xa8a698);
    edge(p, 3.0, 0x30302a);
    edge(p, 0.0, 0x000000);
    // The knob.
    let (kw, kh) = (w.min(h) * 0.24, rim * 1.5);
    p.tile(w / 2.0, kh / 2.0 - 6.0, kw + 6.0, kh + 12.0, 10.0, 0.0, 0x30302a);
    p.tile(w / 2.0, kh / 2.0 - 8.0, kw, kh + 8.0, 8.0, 0.0, 0x80807a);
    for i in -4..=4 {
        p.block((w / 2.0 + i as f32 * kw / 10.0) as i32 - 1, 4, 3, (kh - 14.0) as i32, 0x46463f);
    }
}
fn orbs(p: &mut Paper, top: f32, h: f32, now: &Now) {
    /// From the middle, in parts of the short side; how far the light goes; and which are near.
    const ORB: [(f32, f32, f32, bool); 7] = [(-0.05, -0.12, 0.075, true), (0.05, -0.16, 0.075, true), (-0.62, -0.20, 0.055, false), (-0.50, 0.10, 0.075, true), (0.34, -0.30, 0.06, false), (0.20, 0.26, 0.055, false), (0.60, 0.05, 0.06, false)];
    let w = p.w as f32;
    let (side, is_tall) = (w.min(h), h > w);
    let (cx, cy) = (w / 2.0, h / 2.0 - top);
    let (_, round) = orbs_frame(w, h);
    let most = w.max(h) * 0.60;
    let wave = now.s % 3.0 / 3.0 * most;
    let fades = 1.0 - wave / most;
    // Not over the case: there the ring is cut by the ink that lies inside it.
    let rim = orbs_frame(w, h).0 + 4.0;
    let (l, r, t, b) = (rim, w - rim, rim - top, h - rim - top);
    let corner = |dx: f32, dy: f32| {
        let (x, y) = (cx + dx, cy + dy);
        if x < l || x > r || y < t || y > b {
            return false;
        }
        let (qx, qy) = ((dx.abs() - (w / 2.0 - rim - round)).max(0.0), (dy.abs() - (h / 2.0 - rim - round)).max(0.0));
        qx * qx + qy * qy < round * round
    };
    p.sector(cx, cy, wave, 5.0, 0xceffbe, 0.8 * fades, corner);
    p.sector(cx, cy, (wave - 9.0).max(1.0), 9.0, NET, 0.35 * fades, corner);
    for (x, y, size, is_near) in ORB {
        let (x, y) = if is_tall { (y * side * 1.05, x * side * 1.05) } else { (x * side * 1.1, y * side * 1.1) };
        let far = root(x * x + y * y);
        // It flares up as the wave goes over it.
        let since = ((wave - far) / most).rem(1.0) * 3.0;
        let flare = (1.0 - since / 0.9).max(0.0);
        let r = size * side * (1.0 + 0.35 * flare);
        p.glow(cx + x, cy + y, r * 1.5, 0xf68e30, 0.75 + 0.5 * flare);
        p.glow(cx + x, cy + y, r * 0.75, if is_near || flare > 0.4 { 0xffe870 } else { 0xffb850 }, 1.6);
    }
    let u = side * 0.03;
    p.wedge((cx, cy - u), (cx - u * 1.05, cy + u * 0.9), (cx + u * 1.05, cy + u * 0.9), 0x5a1410);
    p.wedge((cx, cy - u * 0.75), (cx - u * 0.8, cy + u * 0.74), (cx + u * 0.8, cy + u * 0.74), 0xe03028);
}
trait Around {
    fn rem(self, by: f32) -> f32;
}
impl Around for f32 {
    /// What is left of it, never below zero.
    fn rem(self, by: f32) -> f32 {
        let left = self % by;
        if left < 0.0 { left + by } else { left }
    }
}

/* ---------------------------------------------------------------- the view of a pilot */

/// The plate the clock is on: its middle, wide, high.
fn board(w: f32, h: f32) -> (f32, f32, f32, f32) {
    if w > h { (w / 2.0, h * 0.815, w * 0.46, h * 0.29) } else { (w / 2.0, h * 0.84, w * 0.78, h * 0.20) }
}
fn pilot(p: &mut Paper, top: f32, h: f32, now: &Now) {
    let (w, side) = (p.w as f32, (p.w as f32).min(h));
    let roll = sin(now.s * 24.0) * 7.0 + sin(now.s * 9.0) * 4.0;
    let (cx, cy) = (w / 2.0, h * 0.40 - top);
    let slope = sin(roll) / cos(roll);
    let sink = sin(now.s * 17.0) * side * 0.05;
    let horizon = cy + sink;
    for (y, row) in p.px.chunks_exact_mut(p.w).enumerate() {
        let from = y as f32 + 0.5 - horizon;
        // Where the horizon goes through this row; the sky is above it.
        let cut = if slope.abs() < 0.0005 { if from < 0.0 { f32::MAX } else { f32::MIN } } else { cx + from / slope };
        let cut = cut.clamp(0.0, w) as usize;
        let (sky, land) = (blend(0x9ad3f5, 0x1f63b8, (-from + side * 0.05) / (h * 0.55)), blend(0x9a6a3a, 0x4a2f1a, from / (h * 0.6)));
        let (left, right) = if slope > 0.0 { (land, sky) } else { (sky, land) };
        let (left, right) = if slope.abs() < 0.0005 { (sky, land) } else { (left, right) };
        let (a, b) = row.split_at_mut(cut);
        let two = |rgb: u32| (plain(rgb), plain(blend(rgb, 0xffffff, 0.018)));
        for (cells, (c, d)) in [(a, two(left)), (b, two(right))] {
            cells.iter_mut().enumerate().for_each(|(x, to)| *to = if (x + y) & 1 == 0 { c } else { d });
        }
    }
    p.level((cx, horizon), slope, 5.0, (0.0, w), 0xffffff, 1.0);
    let unit = side * 0.075;
    let at = |u: f32, v: f32| (cx + u * cos(roll) - v * sin(roll), horizon + u * sin(roll) + v * cos(roll));
    for i in -4i32..=4 {
        if i != 0 {
            let half = if i % 2 == 0 { side * 0.13 } else { side * 0.065 };
            p.line(at(-half, i as f32 * unit), at(half, i as f32 * unit), 3.0, 0xffffff);
        }
    }
    // How far it leans, on a bow at the head.
    let bow = side * 0.35;
    p.sector(cx, cy, bow, 3.0, 0xffffff, 0.9, |dx, dy| dy < -dx.abs() * 0.58);
    for i in -6i32..=6 {
        let turn = i as f32 * 10.0;
        p.line((cx + bow * sin(turn), cy - bow * cos(turn)), (cx + (bow + if i % 3 == 0 { 20.0 } else { 11.0 }) * sin(turn), cy - (bow + if i % 3 == 0 { 20.0 } else { 11.0 }) * cos(turn)), 3.0, 0xffffff);
    }
    let tip = |far: f32, off: f32| (cx + far * sin(roll) + off * cos(roll), cy - far * cos(roll) + off * sin(roll));
    p.wedge(tip(bow - 4.0, 0.0), tip(bow - 26.0, 13.0), tip(bow - 26.0, -13.0), 0xffcc28);
    // The tapes at both sides run with it.
    let (tw, th) = (side * 0.14, if w > h { h * 0.60 } else { h * 0.40 });
    for (x, speed) in [(tw * 0.5 + side * 0.05, sin(now.s * 13.0) * 90.0 + now.s * 6.0), (w - tw * 0.5 - side * 0.05, sin(now.s * 17.0) * 120.0 - now.s * 4.0)] {
        let is_left = x < cx;
        p.tile(x, cy, tw, th, 12.0, 0.0, 0x16181d);
        let gap = side * 0.036;
        let first = (speed / gap) as i32;
        for i in -12..=12 {
            let y = (i as f32 + (speed / gap) % 1.0) * gap;
            if y.abs() > th / 2.0 - 8.0 {
                continue;
            }
            let long = if (i - first).rem_euclid(5) == 0 { tw * 0.46 } else { tw * 0.24 };
            let edge = if is_left { x + tw / 2.0 - 6.0 } else { x - tw / 2.0 + 6.0 };
            p.block(if is_left { (edge - long) as i32 } else { edge as i32 }, (cy + y) as i32 - 1, long as i32, 3, 0xd8dbe2);
        }
        let e = if is_left { x + tw / 2.0 - 4.0 } else { x - tw / 2.0 + 4.0 };
        let d = if is_left { 1.0 } else { -1.0 };
        p.wedge((e - 18.0 * d, cy), (e + 8.0 * d, cy - 14.0), (e + 8.0 * d, cy + 14.0), 0xffcc28);
    }
    // The plane itself never moves.
    let (a, b) = (side * 0.28, side * 0.12);
    for d in [-1.0, 1.0] {
        for (wide, ink) in [(14.0, 0x16181d), (8.0, 0xffcc28)] {
            p.line((cx + a * d, cy), (cx + b * d, cy), wide, ink);
            p.line((cx + b * d, cy), (cx + b * d, cy + 18.0), wide, ink);
        }
    }
    p.disc(cx, cy, 9.0, 0x16181d);
    p.disc(cx, cy, 6.0, 0xffcc28);
    let (x, y, a, b) = board(w, h);
    p.tile(x, y - top, a + 8.0, b + 8.0, 28.0, 0.0, 0x5a606e);
    p.tile(x, y - top, a, b, 24.0, 0.0, 0x111318);
}

/* ---------------------------------------------------------------- a cassette */

struct Case {
    /// The label: its middle, its head, wide, high.
    x: f32,
    top: f32,
    a: f32,
    b: f32,
    /// The window in the label's foot, and the two reels.
    window: (f32, f32, f32, f32),
    reels: [(f32, f32); 2],
    /// Of a hub.
    r: f32,
}
impl Case {
    fn of(w: f32, h: f32) -> Case {
        let is_tall = h > w;
        let (a, side) = (w * 0.86, w.min(h));
        let (top, b) = (h * if is_tall { 0.07 } else { 0.10 }, h * if is_tall { 0.42 } else { 0.46 });
        let r = side * if is_tall { 0.115 } else { 0.092 };
        let y = h * if is_tall { 0.615 } else { 0.665 };
        let off = w * if is_tall { 0.235 } else { 0.17 };
        Case { x: w / 2.0, top, a, b, window: (w / 2.0, y, off * 2.0 + r * 3.0, r * 2.7), reels: [(w / 2.0 - off, y), (w / 2.0 + off, y)], r }
    }
}
fn tape_bed(p: &mut Paper) {
    let (w, h, side) = (p.w as f32, p.h as f32, (p.w as f32).min(p.h as f32));
    let c = Case::of(w, h);
    p.fill(0x000000);
    p.tile(w / 2.0, h / 2.0, w - 6.0, h - 6.0, side * 0.07, 0.0, 0x4a4b57);
    p.tile(w / 2.0, h / 2.0 + 2.0, w - 12.0, h - 12.0, side * 0.065, 0.0, 0x2a2b34);
    for (x, y) in [(0.035, 0.055), (0.965, 0.055), (0.035, 0.945), (0.965, 0.945)] {
        let (x, y, r) = (w * x + (0.5 - x) * 14.0, h * y + (0.5 - y) * 14.0, side * 0.02);
        p.disc(x, y, r, 0x14151a);
        p.disc(x, y, r * 0.78, 0x6d6f7c);
        p.line((x - r * 0.4, y - r * 0.4), (x + r * 0.4, y + r * 0.4), 3.0, 0x2a2b34);
        p.line((x - r * 0.4, y + r * 0.4), (x + r * 0.4, y - r * 0.4), 3.0, 0x2a2b34);
    }
    // One label from the head to under the window: cream, and three stripes that run round it.
    let (wx, wy, wa, wb) = c.window;
    let foot = wy + wb / 2.0 + side * 0.055;
    let tall = foot - c.top;
    p.tile(c.x, c.top + tall / 2.0, c.a, tall, side * 0.035, 0.0, 0xf5eeda);
    for (i, rgb) in (0..).zip([0xe4573d, 0xf0a03a, 0x2f8f8a]) {
        let band = side * 0.034;
        p.block((c.x - c.a / 2.0) as i32, (wy - band * 1.5 + i as f32 * band) as i32, c.a as i32, band as i32 + 1, rgb);
    }
    p.tile(wx, wy, wa + 10.0, wb + 10.0, wb * 0.5 + 5.0, 0.0, 0xf5eeda);
    p.tile(wx, wy, wa, wb, wb * 0.5, 0.0, 0x17181d);
    // The foot, where the head of the player comes in.
    let (y0, y1) = (foot + side * 0.025, h - 8.0);
    let (l, r) = (w * 0.20, w * 0.80);
    let lean = side * 0.05;
    for y in y0 as usize..(y1 as usize).min(p.h) {
        let t = (y as f32 - y0) / (y1 - y0);
        p.block((l - lean * t) as i32, y as i32, (r - l + 2.0 * lean * t) as i32, 1, if t < 0.05 { 0x4a4b57 } else { 0x1f2028 });
    }
    let mid = (y0 + y1) / 2.0;
    for (x, r) in [(0.28, 0.017), (0.38, 0.012), (0.62, 0.012), (0.72, 0.017)] {
        p.disc(w * x, mid, side * r, 0x000000);
        p.hoop(w * x, mid, side * r, 2.0, 0x5a5c69, 1.0);
    }
}
fn tape(p: &mut Paper, top: f32, h: f32, now: &Now) {
    let c = Case::of(p.w as f32, h);
    let (wx, wy, wa, wb) = c.window;
    if wy + wb < top || wy - wb > top + p.h as f32 {
        return;
    }
    // An hour to a side: what leaves the one reel is on the other.
    let part = (now.minute as f32 + now.second / 60.0) / 60.0;
    for ((x, y), full) in c.reels.into_iter().zip([1.0 - part, part]) {
        let (y, r) = (y - top, c.r);
        let most = wb / 2.0 - 5.0;
        let wound = r + (most * 1.75 - r) * full;
        // The wound tape shows as far as the window goes.
        let (iw, ih) = (wa / 2.0 - 5.0, wb / 2.0 - 5.0);
        p.sector(x, y, (wound + r * 0.6) / 2.0, wound - r * 0.6, 0x4b2f22, 1.0, |dx, dy| {
            let (qx, qy) = ((x + dx - wx).abs() - iw + ih, dy.abs());
            qx.max(0.0) * qx.max(0.0) + qy * qy < ih * ih
        });
        p.disc(x, y, r, 0xe9e5d8);
        p.disc(x, y, r * 0.62, 0x17181d);
        for i in 0..6 {
            let turn = i as f32 * 60.0 - now.s * 70.0;
            p.line((x + r * 0.66 * sin(turn), y - r * 0.66 * cos(turn)), (x + r * 0.42 * sin(turn), y - r * 0.42 * cos(turn)), r * 0.15, 0xe9e5d8);
        }
        p.hoop(x, y, r * 0.86, 2.0, 0xb9b4a4, 1.0);
    }
}

/* ---------------------------------------------------------------- a honeycomb that glows */

fn cells(p: &mut Paper, top: f32, h: f32, now: &Now) {
    let w = p.w as f32;
    let side = w.min(h);
    let r = side / 13.0;
    let (across, down) = (r * 1.5, r * 1.732);
    p.fill(0x070504);
    let (_, ry, _, rh) = room(CELLS, p.w as i32, h as i32);
    let (from, to) = (ry as f32 - r * 0.2, (ry + rh) as f32 + r * 0.2);
    for col in -1..=(w / across) as i32 + 1 {
        for row in -1..=(h / down) as i32 + 1 {
            let (x, y) = (col as f32 * across + r * 0.4, (row as f32 + (col & 1) as f32 * 0.5) * down);
            let sy = y - top;
            if sy + r < 0.0 || sy - r > p.h as f32 {
                continue;
            }
            // Two slow waves that cross, and where the clock stands it is nearly dark.
            let v = 0.5 + 0.27 * sin(x * 0.33 + y * 0.21 + now.s * 46.0) + 0.23 * sin(x * -0.19 + y * 0.42 + now.s * 31.0);
            let dim = if y > from && y < to { 0.10 } else { 1.0 };
            let lit = v * v * dim;
            let warm = if lit < 0.5 { blend(0x1c0d05, 0xe8600a, lit * 2.0) } else { blend(0xe8600a, 0xffd76a, lit * 2.0 - 1.0) };
            hexagon(p, x, sy, r - 2.0, blend(0x26140a, warm, 0.45 + 0.2 * dim));
            hexagon(p, x, sy, r - 5.5, warm);
        }
    }
    // What is left in the battery, along the foot of the dark part.
    let (x, wide) = (w * 0.06, w * 0.88);
    for (y, much) in [(from, 1.0), (to, now.cell)] {
        p.block(x as i32, (y - top) as i32 - 2, wide as i32, 4, 0x4a240a);
        p.block(x as i32, (y - top) as i32 - 2, (wide * much) as i32, 4, 0xff8a1e);
    }
}
/// Standing on a side.
fn hexagon(p: &mut Paper, x: f32, y: f32, r: f32, rgb: u32) {
    let (c, half) = (plain(rgb), r * 0.866);
    for row in (y - half).max(0.0) as usize..((y + half).max(0.0) as usize).min(p.h) {
        let far = r - (row as f32 + 0.5 - y).abs() * 0.577;
        let (from, to) = ((x - far).max(0.0), (x + far).min(p.w as f32));
        if from >= to {
            continue;
        }
        let (a, b) = (from as usize, to as usize);
        let line = &mut p.px[row * p.w..(row + 1) * p.w];
        line[(a + 1).min(b)..b].fill(c);
        line[a] = mix(line[a], c, ((1.0 - (from - a as f32)) * 32.0) as u32);
        if b < line.len() {
            line[b] = mix(line[b], c, ((to - b as f32) * 32.0) as u32);
        }
    }
}

/* ---------------------------------------------------------------- a sonar */

/// The bed of it is no picture: below, which way a dot lies from the middle, 256 to the turn; above that how far out it
/// is in four steps, and whether a line goes through it.
fn sonar_bed(p: &mut Paper) {
    let (w, h) = (p.w as f32, p.h as f32);
    let (cx, cy, far) = (w / 2.0, h / 2.0, root(w * w + h * h) / 2.0);
    let step = w.min(h) / 5.2;
    for y in 0..p.h {
        for x in 0..p.w {
            let (dx, dy) = (x as f32 + 0.5 - cx, y as f32 + 0.5 - cy);
            let r = root(dx * dx + dy * dy);
            let fine = (BAYER[y % 4 * 4 + x % 4] + 0.5) / 16.0;
            let turn = (angle(dx, dy) + 90.0).rem(360.0);
            let way = (turn * 256.0 / 360.0 + fine) as u16 & 255;
            let out = ((r / far) * 7.0 + fine).min(7.0) as u16;
            let near = (r / step).rem(1.0) * step;
            let spoke = (turn / 30.0 + 0.5).rem(1.0) - 0.5;
            let tick = (turn / 5.0 + 0.5).rem(1.0) - 0.5;
            let ring = (r / step) as i32;
            let is_line = near < 2.0 && r > step || (spoke.abs() * 30.0 * r * 0.01745 < 1.0 && r > step) || (ring >= 1 && near < 11.0 && tick.abs() * 5.0 * r * 0.01745 < 1.0 && r > step);
            p.px[y * p.w + x] = way | out << 8 | (is_line as u16) << 11;
        }
    }
}
fn sonar(p: &mut Paper, top: usize, h: usize, bed: &[u16], now: &Now) {
    let hand = now.s * 48.0;
    let first = (hand.rem(360.0) * 256.0 / 360.0) as u16;
    // How lit each way is, and what each sort of ground looks like so lit. Both are small: the stack of the second core
    // holds 10 KB in all.
    let mut lit = [0u8; 256];
    for (way, to) in lit.iter_mut().enumerate() {
        let behind = (first.wrapping_sub(way as u16) & 255) as f32 / 256.0;
        *to = ((1.0 - behind * 1.7).max(0.0) * 63.0 + 0.5) as u8;
    }
    let mut tones = [[0u16; 64]; 16];
    for (sort, row) in tones.iter_mut().enumerate() {
        let ground = blend(0x07304a, 0x010a14, (sort & 7) as f32 / 7.0);
        for (i, to) in row.iter_mut().enumerate() {
            let lit = i as f32 / 63.0;
            let c = blend(ground, 0x2ee6c0, lit * lit * 0.62);
            *to = plain(if sort > 7 { blend(c, 0x5fe0d0, 0.26 + 0.3 * lit) } else { c });
        }
    }
    for (to, &of) in p.px.iter_mut().zip(&bed[top * p.w..]) {
        *to = tones[of as usize >> 8 & 15][lit[of as usize & 255] as usize & 63];
    }
    let (w, h) = (p.w as f32, h as f32);
    let (cx, cy) = (w / 2.0, h / 2.0 - top as f32);
    // The hand itself, and what it meets lights up and fades.
    let (long, side) = (root(w * w + h * h) / 2.0, w.min(h));
    let (sx, sy) = (sin(hand), -cos(hand));
    if sy.abs() > sx.abs() {
        let (a, b) = (cy.min(cy + sy * long), cy.max(cy + sy * long));
        let c = plain(0xb8fff0);
        for row in a.max(0.0) as usize..(b.max(0.0) as usize).min(p.h) {
            let mid = cx + (row as f32 + 0.5 - cy) * sx / sy;
            for col in (mid - 3.0).max(0.0) as usize..((mid + 3.0).max(0.0) as usize).min(p.w) {
                let part = (2.0 - (col as f32 + 0.5 - mid).abs()).clamp(0.0, 1.0);
                p.px[row * p.w + col] = mix(p.px[row * p.w + col], c, (part * 32.0) as u32);
            }
        }
    } else {
        p.level((cx, cy), sy / sx, 3.0, (cx.min(cx + sx * long), cx.max(cx + sx * long)), 0xb8fff0, 1.0);
    }
    for i in 0..9 {
        let way = (i * 137 % 360) as f32;
        let far = side * (0.36 + 0.09 * (i * 5 % 7) as f32);
        let behind = (hand - way).rem(360.0) / 360.0;
        let much = (1.0 - behind * 1.25).max(0.0);
        let (x, y, r) = (cx + far * sin(way), cy - far * cos(way), side * (0.010 + 0.004 * (i % 3) as f32));
        p.glow(x, y, r * 4.0, 0x3dffd0, much * 0.8);
        p.veil(x, y, r, 0xd8fff4, much);
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    const NOW: Now = Now { s: 7.3, hour: 10, minute: 9, second: 36.0, cell: 0.8, accent: 0xffc23d };

    /// Two cores may share a picture: in strips it is the same as in one piece.
    #[test]
    fn strips_make_the_same_picture() {
        for (w, h) in [(1024, 600), (600, 1024), (160, 94)] {
            for kind in GAUGES..=SONAR {
                let (mut under, mut whole, mut parts) = (vec![0u16; w * h], vec![0u16; w * h], vec![0u16; w * h]);
                bed(kind, &mut Paper { px: &mut under, w, h });
                draw(kind, &mut Paper { px: &mut whole, w, h }, 0, h, &under, &NOW);
                for (i, px) in parts.chunks_mut(40 * w).enumerate() {
                    let n = px.len() / w;
                    draw(kind, &mut Paper { px, w, h: n }, i * 40, h, &under, &NOW);
                }
                let far = |a: u16, b: u16| ((a >> 11) as i32 - (b >> 11) as i32).abs().max(((a >> 5 & 63) as i32 - (b >> 5 & 63) as i32).abs() / 2);
                let off = whole.iter().zip(&parts).filter(|(&a, &b)| far(a, b) > 2).count();
                assert!(off * 500 < w * h, "{kind} at {w}: {off}");
                if let Ok(to) = std::env::var("PANELS") {
                    let mut ppm = format!("P6 {w} {h} 255\n").into_bytes();
                    whole.iter().for_each(|&c| ppm.extend([(c >> 11 << 3) as u8, (c >> 5 << 2) as u8, (c << 3) as u8]));
                    std::fs::write(format!("{to}/panel{kind}-{w}.ppm"), ppm).unwrap();
                }
            }
        }
    }
    #[test]
    fn the_clock_stands_on_the_glass() {
        for (w, h) in [(1024, 600), (600, 1024), (1024, 380), (160, 94)] {
            for kind in GAUGES..=SONAR {
                let (x, y, a, b) = room(kind, w, h);
                assert!(x >= 0 && y >= 0 && a > 0 && b > 0 && x + a <= w && y + b <= h, "{kind} {w}");
            }
        }
    }
}
