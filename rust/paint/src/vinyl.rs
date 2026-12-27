//! The picture of a record player, pixel by pixel, after SOLO's turntable.dart: a glass platter, the
//! record with its light, the cover turning in its middle and the arm. Only arithmetic; deck.rs moves it.
//!
//! The grooves are circles, so a turning record looks the same but for its label and a few glints. One
//! frame is therefore a copy of what stands still with those laid over it.

/// SOLO draws the record 294 wide; everything is measured in its units.
pub const DISC: f32 = 294.0;
/// The most a picture takes, in pixels.
pub const WIDEST: usize = 268;
pub const HIGHEST: usize = 256;
pub const PIXELS: usize = WIDEST * HIGHEST;
/// The side of the cover it is given.
pub const COVER: usize = 116;
/// The angles of the arm: at rest, on the outermost groove, how far it goes in, and where it ends.
pub const REST: f32 = 0.0;
pub const START: f32 = 7.5;
pub const SPAN: f32 = 23.0;
pub const INMOST: f32 = 32.0;
const REACH: f32 = 207.0;
const LABEL: f32 = 0.37;
const RIM: f32 = 8.0;
const VINYL: u32 = 0x111113;
const PAPER: u32 = 0xf6f4ef;

extern "C" {
    fn sinf(v: f32) -> f32;
    fn cosf(v: f32) -> f32;
    #[cfg(not(target_arch = "riscv32"))]
    fn sqrtf(v: f32) -> f32;
    fn atan2f(y: f32, x: f32) -> f32;
}
const DEGREE: f32 = core::f32::consts::PI / 180.0;
pub fn sin(degrees: f32) -> f32 {
    unsafe { sinf(degrees * DEGREE) }
}
pub fn cos(degrees: f32) -> f32 {
    unsafe { cosf(degrees * DEGREE) }
}
#[inline(always)]
pub fn root(v: f32) -> f32 {
    let v = v.max(0.0);
    #[cfg(target_arch = "riscv32")]
    unsafe {
        let r: f32;
        core::arch::asm!("fsqrt.s {r}, {v}", r = out(freg) r, v = in(freg) v, options(pure, nomem, nostack));
        r
    }
    #[cfg(not(target_arch = "riscv32"))]
    unsafe {
        sqrtf(v)
    }
}
/// Which way (x, y) lies, in degrees, clockwise on the glass.
pub fn angle(x: f32, y: f32) -> f32 {
    unsafe { atan2f(y, x) / DEGREE }
}

pub fn pack(r: f32, g: f32, b: f32) -> u16 {
    ((r as i32).clamp(0, 31) << 11 | (g as i32).clamp(0, 63) << 5 | (b as i32).clamp(0, 31)) as u16
}
/// The order in which sixteen neighbours take the next step.
pub const BAYER: [f32; 16] = [0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0, 3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0];
/// 0xRRGGBB to what the panel takes, its steps hidden in a fine pattern.
pub fn fine(c: [f32; 3], x: usize, y: usize) -> u16 {
    let d = (BAYER[y % 4 * 4 + x % 4] + 0.5) / 16.0;
    pack(c[0] * 31.0 / 255.0 + d, c[1] * 63.0 / 255.0 + d, c[2] * 31.0 / 255.0 + d)
}
pub fn split(rgb: u32) -> [f32; 3] {
    [(rgb >> 16 & 255) as f32, (rgb >> 8 & 255) as f32, (rgb & 255) as f32]
}
pub fn plain(rgb: u32) -> u16 {
    ((rgb >> 19 & 31) << 11 | (rgb >> 10 & 63) << 5 | (rgb >> 3 & 31)) as u16
}
pub fn over(under: [f32; 3], on: u32, much: f32) -> [f32; 3] {
    let on = split(on);
    core::array::from_fn(|i| under[i] + (on[i] - under[i]) * much)
}
/// Between two pixels, `much` of 32 of the second.
#[inline(always)]
pub fn mix(a: u16, b: u16, much: u32) -> u16 {
    const ROOM: u32 = 0x07e0_f81f;
    let wide = |c: u16| (c as u32 | (c as u32) << 16) & ROOM;
    let (a, b) = (wide(a), wide(b));
    let m = (a.wrapping_mul(32 - much).wrapping_add(b.wrapping_mul(much)) >> 5) & ROOM;
    (m | m >> 16) as u16
}

/// Where everything is, in pixels.
#[derive(Clone, Copy)]
pub struct Plan {
    pub disc: usize,
    pub w: usize,
    pub h: usize,
    pub unit: f32,
    /// The middle of the record.
    pub x: f32,
    pub y: f32,
    /// What the arm turns about.
    pub px: f32,
    pub py: f32,
}
impl Plan {
    pub fn new(disc: usize) -> Plan {
        let unit = disc as f32 / DISC;
        let (left, top) = (unit * (RIM + 3.0), unit * 12.0);
        let half = disc as f32 / 2.0;
        Plan {
            disc,
            w: ((left + disc as f32 + unit * 24.0) as usize).min(WIDEST),
            h: ((top + disc as f32 + unit * (RIM + 6.0)) as usize).min(HIGHEST),
            unit,
            x: left + half,
            y: top + half,
            px: left + disc as f32,
            py: top + unit * 8.0,
        }
    }
    /// Where the needle is with the arm at `angle`.
    pub fn tip(&self, angle: f32) -> (f32, f32) {
        let r = REACH * self.unit;
        (self.px - r * sin(angle), self.py + r * cos(angle))
    }
    /// The angle of an arm that points at (x, y).
    pub fn arm_to(&self, x: f32, y: f32) -> f32 {
        (90.0 - angle(self.px - x, y - self.py)).clamp(-90.0, 90.0).clamp(REST, INMOST)
    }
}

/// The platter under the record, on `ground`.
pub fn bed(p: &Plan, ground: u32, out: &mut [u16]) {
    let edge = p.disc as f32 / 2.0 + RIM * p.unit;
    for (i, to) in out.iter_mut().take(p.w * p.h).enumerate() {
        let (x, y) = (i % p.w, i / p.w);
        let (dx, dy) = (x as f32 + 0.5 - p.x, y as f32 + 0.5 - p.y);
        let r = root(dx * dx + dy * dy);
        let low = dy - 5.0 * p.unit;
        let shade = (1.0 - (root(dx * dx + low * low) - edge) / (9.0 * p.unit)).clamp(0.0, 1.0);
        let mut c = over(split(ground), 0, 0.3 * shade * shade);
        let inside = (edge + 0.5 - r).clamp(0.0, 1.0);
        if inside > 0.0 {
            let slant = ((dx + dy) / edge * 0.35 + 0.5).clamp(0.0, 1.0);
            let glass = over(split(ground), 0xffffff, 0.2 - 0.12 * slant);
            let line = (1.4 - (edge - 0.8 - r).abs()).clamp(0.0, 1.0);
            // The light on the rim comes from the upper left.
            let lit = (-(dx + dy) / (r.max(1.0) * 1.42)).clamp(0.0, 1.0);
            let mut g = over(glass, 0xffffff, line * (0.28 + 0.5 * lit * lit));
            let pin = (7.0 * p.unit + 0.5 - r).clamp(0.0, 1.0);
            g = over(g, 0xc9cace, pin);
            c = core::array::from_fn(|k| c[k] + (g[k] - c[k]) * inside);
        }
        // Where it is only the ground it is the very colour of the plate around it.
        *to = if inside == 0.0 && shade == 0.0 { plain(ground) } else { fine(c, x, y) };
    }
}

/// The record itself, `disc` pixels square; what is outside the circle is never looked at.
pub fn record(p: &Plan, out: &mut [u16]) {
    let edge = p.disc as f32 / 2.0;
    for (i, to) in out.iter_mut().take(p.disc * p.disc).enumerate() {
        let (x, y) = (i % p.disc, i / p.disc);
        let (dx, dy) = (x as f32 + 0.5 - edge, y as f32 + 0.5 - edge);
        let r = root(dx * dx + dy * dy);
        let unit = (edge - r) / p.unit;
        let mut c = split(VINYL);
        let grooved = unit > 7.0 && r > edge * LABEL + 9.0 * p.unit;
        if grooved {
            let step = r * 0.36;
            let t = step - step as i32 as f32;
            c = over(c, 0xffffff, 0.018 + 0.05 * (1.0 - (t * 2.0 - 1.0).abs()));
            // Between the songs there is no groove.
            for gap in [30.0, 52.0, 71.0] {
                c = over(c, 0x09090b, (1.6 - (unit - gap).abs()).clamp(0.0, 1.0));
            }
        }
        c = over(c, 0xffffff, 0.12 * (1.5 - (unit - 1.2).abs()).clamp(0.0, 1.0));
        // Two fans of light, where the lamp is and across from it.
        let along = ((dx + dy) / (r.max(1.0) * core::f32::consts::SQRT_2)).abs();
        let fan = ((along - 0.86) / 0.14).clamp(0.0, 1.0);
        c = over(c, 0xffffff, if grooved { 0.15 * fan * fan } else { 0.05 * fan });
        *to = fine(c, x, y);
    }
}

/// The arm as a picture of its own, laid over the turning record: colour with how solid it is on top.
pub struct Arm<'a> {
    pub pixels: &'a mut [u32],
    /// The part of each row that has anything in it.
    pub spans: &'a mut [(u16, u16); HIGHEST],
}
impl Arm<'_> {
    fn stroke(&mut self, p: &Plan, a: (f32, f32), b: (f32, f32), half: f32, soft: f32, rgb: u32, much: f32) {
        let reach = half + soft;
        let (x0, x1) = ((a.0.min(b.0) - reach).max(0.0) as usize, ((a.0.max(b.0) + reach + 1.0).max(0.0) as usize).min(p.w));
        let (y0, y1) = ((a.1.min(b.1) - reach).max(0.0) as usize, ((a.1.max(b.1) + reach + 1.0).max(0.0) as usize).min(p.h));
        let (vx, vy) = (b.0 - a.0, b.1 - a.1);
        let long = (vx * vx + vy * vy).max(0.0001);
        for y in y0..y1 {
            for x in x0..x1 {
                let (dx, dy) = (x as f32 + 0.5 - a.0, y as f32 + 0.5 - a.1);
                let t = ((dx * vx + dy * vy) / long).clamp(0.0, 1.0);
                let (ex, ey) = (dx - vx * t, dy - vy * t);
                let d2 = ex * ex + ey * ey;
                if d2 >= reach * reach {
                    continue;
                }
                let cover = ((reach - root(d2)) / (2.0 * soft)).clamp(0.0, 1.0) * much;
                let Some(to) = self.pixels.get_mut(y * p.w + x) else { continue };
                *to = lay(*to, rgb, cover);
                if let Some(span) = self.spans.get_mut(y) {
                    *span = (span.0.min(x as u16), span.1.max(x as u16 + 1));
                }
            }
        }
    }

    /// `lift` is 1 with the needle in the air.
    pub fn draw(&mut self, p: &Plan, angle: f32, lift: f32) {
        for (row, span) in self.spans.iter_mut().enumerate() {
            if let Some(cells) = self.pixels.get_mut(row * p.w + span.0 as usize..row * p.w + (span.1 as usize).max(span.0 as usize)) {
                cells.fill(0);
            }
            *span = (u16::MAX, 0);
        }
        let (s, c) = (sin(angle), cos(angle));
        let at = |x: f32, y: f32, by: f32| {
            let (x, y) = (x * p.unit, y * p.unit);
            (p.px + x * c - y * s + by * 0.7, p.py + x * s + y * c + by)
        };
        const ROD: [(f32, f32); 6] = [(0.0, 0.0), (17.8, 130.4), (19.2, 147.0), (18.5, 162.0), (15.4, 174.0), (10.5, 184.7)];
        let down = 3.0 + 7.0 * lift;
        for pair in ROD.windows(2) {
            self.stroke(p, at(pair[0].0, pair[0].1, down), at(pair[1].0, pair[1].1, down), 2.0 * p.unit, 2.0, 0, 0.3);
        }
        self.stroke(p, at(9.0, 188.0, down), at(1.5, 203.0, down), 6.0 * p.unit, 2.5, 0, 0.35);
        for (half, rgb) in [(2.3, 0xb9bcc2), (0.8, 0xf4f5f7)] {
            for pair in ROD.windows(2) {
                self.stroke(p, at(pair[0].0, pair[0].1, 0.0), at(pair[1].0, pair[1].1, 0.0), half * p.unit, 0.6, rgb, 1.0);
            }
        }
        self.stroke(p, at(1.6, 204.0, 0.0), at(0.0, 207.0, 0.0), 3.6 * p.unit, 0.6, 0xffc23d, 1.0);
        self.stroke(p, at(9.6, 187.0, 0.0), at(3.0, 200.6, 0.0), 6.6 * p.unit, 0.6, 0xf4f3ef, 1.0);
        self.stroke(p, at(7.6, 191.0, 0.0), at(5.0, 196.5, 0.0), 1.2 * p.unit, 0.6, 0xcfcdc6, 1.0);
        let pivot = (p.px, p.py);
        self.stroke(p, (pivot.0, pivot.1 + 2.0), (pivot.0, pivot.1 + 2.0), 17.0 * p.unit, 2.5, 0, 0.4);
        self.stroke(p, pivot, pivot, 17.0 * p.unit, 0.6, 0x55565d, 1.0);
        self.stroke(p, pivot, pivot, 7.0 * p.unit, 0.6, 0xc9cace, 1.0);
        let shine = (pivot.0 - 1.5 * p.unit, pivot.1 - 1.5 * p.unit);
        self.stroke(p, shine, shine, 2.6 * p.unit, 1.2, 0xffffff, 1.0);
    }
}
/// One colour over another that may itself let something through.
fn lay(under: u32, rgb: u32, much: f32) -> u32 {
    let below = (under >> 24) as f32 / 255.0 * (1.0 - much);
    let all = much + below;
    if all <= 0.0 {
        return 0;
    }
    let (a, b) = (split(under), split(rgb));
    let c = |i: usize| ((a[i] * below + b[i] * much) / all) as u32;
    ((all * 255.0) as u32) << 24 | c(0) << 16 | c(1) << 8 | c(2)
}

/// What stands still, and what lies in the middle.
pub struct Scene<'a> {
    pub bed: &'a [u16],
    pub record: &'a [u16],
    pub arm: &'a [u32],
    pub spans: &'a [(u16, u16); HIGHEST],
    /// The cover, COVER square, or the colour of the sleeve.
    pub cover: Option<&'a [u16]>,
    pub sleeve: u32,
}

/// One frame: the record turned by `turned` degrees and `aside` pixels out of its place; None for an empty platter.
pub fn frame(p: &Plan, s: &Scene, turned: f32, aside: Option<i32>, out: &mut [u16]) {
    let all = p.w * p.h;
    let (Some(out), Some(bed)) = (out.get_mut(..all), s.bed.get(..all)) else { return };
    out.copy_from_slice(bed);
    if let Some(aside) = aside {
        lay_record(p, s.record, aside, out);
        glints(p, turned, aside, out);
        label(p, s, turned, aside, out);
    }
    for (row, &(from, to)) in s.spans.iter().enumerate().take(p.h) {
        let at = row * p.w;
        if from >= to {
            continue;
        }
        let (Some(cells), Some(under)) = (s.arm.get(at + from as usize..at + to as usize), out.get_mut(at + from as usize..at + to as usize)) else { continue };
        for (&c, to) in cells.iter().zip(under) {
            match c >> 27 {
                0 => {}
                31 => *to = plain(c),
                much => *to = mix(*to, plain(c), much),
            }
        }
    }
}

fn lay_record(p: &Plan, record: &[u16], aside: i32, out: &mut [u16]) {
    let half = p.disc as f32 / 2.0;
    let left = (p.x - half) as i32 + aside;
    let top = (p.y - half) as usize;
    for (row, from) in record.chunks_exact(p.disc).enumerate().take(p.disc) {
        let dy = row as f32 + 0.5 - half;
        let reach = root(half * half - dy * dy);
        let (first, last) = ((half - reach) as i32 + 1, (half + reach) as i32);
        let to = (top + row) * p.w;
        let (a, b) = ((left + first).max(0), (left + last).min(p.w as i32));
        if a >= b {
            continue;
        }
        let from_at = (a - left) as usize;
        let n = (b - a) as usize;
        if let (Some(to), Some(from)) = (out.get_mut(to + a as usize..to + b as usize), from.get(from_at..from_at + n)) {
            to.copy_from_slice(from);
        }
        // What the edge covers only in part.
        let part = ((half + reach - last as f32) * 32.0) as u32;
        for x in [left + first - 1, left + last] {
            if x >= 0 && x < p.w as i32 {
                if let Some(to) = out.get_mut(to + x as usize) {
                    *to = mix(*to, 0x18c3, part.min(31));
                }
            }
        }
    }
}

/// Broken arcs of light that go round with the record, so that one sees it turn.
fn glints(p: &Plan, turned: f32, aside: i32, out: &mut [u16]) {
    const ARCS: [(f32, f32, f32); 5] = [(18.0, 23.0, 40.0), (40.0, 149.0, 29.0), (61.0, 252.0, 46.0), (80.0, 86.0, 29.0), (26.0, 200.0, 24.0)];
    let half = p.disc as f32 / 2.0;
    for (inset, from, long) in ARCS {
        let r = half - inset * p.unit;
        let step = 1.0 / (r * DEGREE); // a pixel along the arc
        let (sn, cs) = (sin(step), cos(step));
        let (mut x, mut y) = (r * cos(from + turned), r * sin(from + turned));
        let count = (long / step) as i32;
        for i in 0..count {
            // Soft at both its ends.
            let end = (i.min(count - i) as f32 / (count as f32 * 0.35)).min(1.0);
            dot(p, p.x + aside as f32 + x, p.y + y, 0.30 * end, out);
            (x, y) = (x * cs - y * sn, x * sn + y * cs);
        }
    }
}
fn dot(p: &Plan, x: f32, y: f32, much: f32, out: &mut [u16]) {
    let (x, y) = (x - 0.5, y - 0.5);
    if x < 0.0 || y < 0.0 {
        return;
    }
    let (ix, iy) = (x as usize, y as usize);
    let (fx, fy) = (x - ix as f32, y - iy as f32);
    for (cx, cy, part) in [(0, 0, (1.0 - fx) * (1.0 - fy)), (1, 0, fx * (1.0 - fy)), (0, 1, (1.0 - fx) * fy), (1, 1, fx * fy)] {
        if ix + cx < p.w {
            if let Some(to) = out.get_mut((iy + cy) * p.w + ix + cx) {
                *to = mix(*to, 0xffff, (part * much * 32.0) as u32);
            }
        }
    }
}

fn label(p: &Plan, s: &Scene, turned: f32, aside: i32, out: &mut [u16]) {
    const ONE: f32 = 65536.0;
    let r = p.disc as f32 / 2.0 * LABEL;
    let zoom = (COVER as f32 / 2.0 - 1.0) / r;
    let (c, sn) = (cos(turned) * zoom, sin(turned) * zoom);
    let middle = COVER as f32 / 2.0 - 0.5;
    let (cx, cy) = (p.x + aside as f32, p.y);
    let pin = 4.0 * p.unit;
    let sleeve = [plain(s.sleeve), mix(plain(s.sleeve), 0, 5)];
    for y in (cy - r) as i32..=(cy + r) as i32 {
        let dy = y as f32 + 0.5 - cy;
        let reach = root(r * r - dy * dy);
        let (first, last) = (((cx - reach) as i32).max(0), ((cx + reach) as i32).min(p.w as i32 - 1));
        if first > last || y < 0 || reach < 1.0 {
            continue;
        }
        let dx = first as f32 + 0.5 - cx;
        let mut u = ((dx * c + dy * sn + middle) * ONE) as i32;
        let mut v = ((dy * c - dx * sn + middle) * ONE) as i32;
        let (du, dv) = ((c * ONE) as i32, (-sn * ONE) as i32);
        let row = y as usize * p.w;
        let Some(cells) = out.get_mut(row + first as usize..=row + last as usize) else { continue };
        for (i, to) in cells.iter_mut().enumerate() {
            let x = first as f32 + i as f32 + 0.5 - cx;
            let d2 = x * x + dy * dy;
            let pixel = if d2 < pin * pin {
                plain(PAPER)
            } else if let Some(cover) = s.cover {
                sample(cover, u, v)
            } else {
                // Two tones, so that a record without a cover is seen turning too.
                sleeve[(v > (middle * ONE) as i32) as usize]
            };
            // The last pixel around is laid on softly.
            let soft = r - root(d2);
            *to = if d2 > (r - 1.0) * (r - 1.0) { mix(*to, pixel, (soft.clamp(0.0, 1.0) * 31.0) as u32) } else { pixel };
            u = u.wrapping_add(du);
            v = v.wrapping_add(dv);
        }
    }
}
fn sample(cover: &[u16], u: i32, v: i32) -> u16 {
    const MOST: i32 = COVER as i32 - 2;
    let (x, y) = ((u >> 16).clamp(0, MOST) as usize, (v >> 16).clamp(0, MOST) as usize);
    let (fx, fy) = ((u >> 11 & 31) as u32, (v >> 11 & 31) as u32);
    let at = y * COVER + x;
    match (cover.get(at..at + 2), cover.get(at + COVER..at + COVER + 2)) {
        (Some(&[a, b]), Some(&[c, d])) => mix(mix(a, b, fx), mix(c, d, fx), fy),
        _ => 0,
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    struct Drawn {
        plan: Plan,
        bed: Vec<u16>,
        record: Vec<u16>,
        arm: Vec<u32>,
        spans: [(u16, u16); HIGHEST],
    }
    fn drawn(disc: usize, angle: f32) -> Drawn {
        let plan = Plan::new(disc);
        let mut d = Drawn { plan, bed: vec![0; PIXELS], record: vec![0; disc * disc], arm: vec![0; PIXELS], spans: [(0, 0); HIGHEST] };
        bed(&plan, 0x26262b, &mut d.bed);
        record(&plan, &mut d.record);
        Arm { pixels: &mut d.arm, spans: &mut d.spans }.draw(&plan, angle, 0.0);
        d
    }
    fn cover() -> Vec<u16> {
        (0..COVER * COVER).map(|i| { let (x, y) = (i % COVER, i / COVER); if (x / 20 + y / 20) % 2 == 0 { 0xfd20 } else { (x / 4) as u16 | 0x2000 } }).collect()
    }
    fn shot(d: &Drawn, cover: Option<&[u16]>, turned: f32, aside: Option<i32>) -> Vec<u16> {
        let mut out = vec![0; PIXELS];
        let s = Scene { bed: &d.bed, record: &d.record, arm: &d.arm, spans: &d.spans, cover, sleeve: 0x9fd3c7 };
        frame(&d.plan, &s, turned, aside, &mut out);
        out
    }

    #[test]
    fn it_fits_the_room_there_is_and_the_needle_is_where_the_finger_points() {
        for disc in [150, 198, 224] {
            let p = Plan::new(disc);
            assert!(p.w < WIDEST && p.h < HIGHEST, "{disc}");
            for angle in [2.0, 7.5, 20.0, 31.0] {
                let (x, y) = p.tip(angle);
                assert!((p.arm_to(x, y) - angle).abs() < 0.1, "{angle} {}", p.arm_to(x, y));
            }
        }
    }

    #[test]
    fn a_whole_turn_is_the_same_picture_and_half_a_turn_is_not() {
        let (d, c) = (drawn(198, 12.0), cover());
        let at = |t| shot(&d, Some(&c), t, Some(0));
        let differs = |a: &[u16], b: &[u16]| a.iter().zip(b).filter(|(a, b)| a != b).count();
        let near = at(0.0);
        assert!(differs(&near, &at(180.0)) > 3000);
        // Rounding may move a pixel by a shade.
        let bright = |v: &[u16]| v.iter().map(|&c| (c >> 5 & 63) as i64).sum::<i64>();
        assert!((bright(&near) - bright(&at(360.0))).abs() < bright(&near) / 500);
    }

    #[test]
    fn a_record_on_its_way_out_leaves_the_platter() {
        let d = drawn(198, 0.0);
        let empty = shot(&d, None, 0.0, None);
        assert_eq!(shot(&d, None, 40.0, Some(-400)), empty);
        assert_eq!(shot(&d, None, 40.0, Some(400)), empty);
        assert_ne!(shot(&d, None, 40.0, Some(-100)), empty);
    }

    /// To look at: DECK=<folder> cargo test look_at_it
    #[test]
    fn look_at_it() {
        let Ok(to) = std::env::var("DECK") else { return };
        let c = cover();
        for (name, angle, cover, aside) in [("play", 14.0, Some(&c[..]), 0), ("rest", 0.0, None, 0), ("swap", 3.0, Some(&c[..]), -90)] {
            let d = drawn(224, angle);
            let out = shot(&d, cover, 25.0, Some(aside));
            let mut file = format!("P6 {} {} 255\n", d.plan.w, d.plan.h).into_bytes();
            for c in &out[..d.plan.w * d.plan.h] {
                file.extend([(c >> 11 << 3) as u8, (c >> 5 << 2) as u8, (c << 3) as u8]);
            }
            std::fs::write(format!("{to}/deck-{name}.ppm"), file).unwrap();
        }
    }
}
