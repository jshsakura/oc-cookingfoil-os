//! The stage of the games, a jukebox: sleeves standing in an arch, the one in the middle
//! the largest with a key on it, in a light of the colour of its cover. Only arithmetic:
//! juke.rs moves it. It is drawn in bands, so that two cores can share a picture.

use core::sync::atomic::{AtomicI32, Ordering};

use crate::vinyl::{cos, mix, over, pack, plain, root, sin, split, BAYER};

/// The glass without the rail.
pub const WIDE: usize = 888;
pub const TALL: usize = 396;
pub const PIXELS: usize = WIDE * TALL;
/// From one row of the glass to the next: the stage and the rail beside it.
const GLASS_WIDE: usize = 1024;
/// The side of the sleeve in the middle.
pub const COVER: f32 = 220.0;
/// How many stand on either side.
pub const REACH: f32 = 3.7;
const MID_X: f32 = WIDE as f32 / 2.0;
const FOOT: f32 = 304.0;
const ROUND: f32 = 16.0;
const SHADOW: f32 = 22.0;
/// How far below a sleeve its shadow lies.
const DROP: f32 = 10.0;
const BAND: i32 = 12;
const LEVELS: usize = 64;

/// One sleeve: its pixels, and how far it stands from the middle.
#[derive(Clone, Copy)]
pub struct Sleeve<'a> {
    pub pixels: Option<&'a [u16]>,
    pub side: usize,
    /// What it is while the pixels are not here.
    pub color: u32,
    pub away: f32,
    /// How far its key has grown: 0 to 1, a little more at times.
    pub key: f32,
    /// How deep a finger presses it.
    pub sink: f32,
}

/// How bright the light is at a place, of LEVELS, without a table of the whole glass: `dx` holds how far
/// each column is from the middle, squared.
#[derive(Clone, Copy)]
pub struct Fall {
    dx: [u16; WIDE],
    /// How far a place is from the middle of a round corner, in 1024ths, for places a quarter apart.
    corner: [[u16; CORNER]; CORNER],
    /// How dark a shadow is there, for places one apart.
    dark: [[u8; DARK]; DARK],
}
const CORNER: usize = 76;
const DARK: usize = 48;
impl Fall {
    pub const NEW: Fall = Fall { dx: [0; WIDE], corner: [[0; CORNER]; CORNER], dark: [[0; DARK]; DARK] };
    pub fn set(&mut self) {
        for (y, row) in self.corner.iter_mut().enumerate() {
            for (x, to) in row.iter_mut().enumerate() {
                let (x, y) = ((x as f32 + 0.5) / 4.0, (y as f32 + 0.5) / 4.0);
                *to = (root(x * x + y * y) * 1024.0) as u16;
            }
        }
        for (y, row) in self.dark.iter_mut().enumerate() {
            for (x, to) in row.iter_mut().enumerate() {
                let d = 1.0 - (root((x * x + y * y) as f32) - ROUND) / (SHADOW + 6.0);
                let d = d.clamp(0.0, 1.0);
                *to = (d * d * 255.0) as u8;
            }
        }
        for (x, to) in self.dx.iter_mut().enumerate() {
            let d = (x as f32 - MID_X) / 500.0;
            *to = (d * d * 32768.0) as u16;
        }
    }
}

/// What each level looks like in the light of one colour: four pixels for each of the four rows of the
/// fine pattern.
#[derive(Clone, Copy)]
pub struct Light([[[u16; 4]; LEVELS]; 4]);
impl Light {
    pub const NEW: Light = Light([[[0; 4]; LEVELS]; 4]);
    /// What is added to the ground begins at nothing, so that the light has no edge.
    pub fn set(&mut self, ground: u32, color: u32) {
        let from = split(ground);
        let base = split565(plain(ground));
        for level in 0..LEVELS {
            let c = over(from, color, level as f32 / (LEVELS - 1) as f32 * 0.52);
            let add = |i: usize, most: f32| base[i] + ((c[i] - from[i]) * most / 255.0).max(0.0);
            let (r, g, b) = (add(0, 31.0), add(1, 63.0), add(2, 31.0));
            for place in 0..16 {
                let d = (BAYER[place] + 0.5) / 16.0 * 0.98;
                self.0[place / 4][level][place % 4] = pack(r + d, g + d, b + d);
            }
        }
    }
}
fn split565(c: u16) -> [f32; 3] {
    [(c >> 11) as f32, (c >> 5 & 63) as f32, (c & 31) as f32]
}

/// A sleeve in its place: about the middle of its foot it is made smaller and leans.
#[derive(Clone, Copy)]
struct Pose {
    x: f32,
    y: f32,
    scale: f32,
    /// How u and v go on from one pixel to the next in a row, and from one row to the next.
    du: f32,
    dv: f32,
    /// One over: du, dv, du + dv, du - dv; 0 where a row does not cross.
    over: [f32; 4],
    /// Of 32, how much of it is lost in the dark.
    dim: u32,
}
fn pose(away: f32, sink: f32) -> Pose {
    let a = away.abs();
    let near = a.min(1.0);
    let x = (near * 0.76 + (a - 1.0).max(0.0) * 0.50) * COVER * if away < 0.0 { -1.0 } else { 1.0 };
    let tilt = (away * 4.0).clamp(-13.0, 13.0);
    let scale = (1.0 - 0.15 * a.min(3.5)) * (1.0 - 0.05 * sink);
    let (du, dv) = (cos(tilt) / scale, -sin(tilt) / scale);
    let over = [du, dv, du + dv, du - dv].map(|by| if by.abs() < 0.0005 { 0.0 } else { 1.0 / by });
    Pose { x: MID_X + x, y: FOOT + COVER * 0.018 * a * a, scale, du, dv, over, dim: (a.min(3.7) * 5.4) as u32 }
}
impl Pose {
    /// From the glass to the sleeve, its middle being 0.
    fn inside(&self, x: f32, y: f32) -> (f32, f32) {
        let (dx, dy) = (x - self.x, y - self.y);
        (dx * self.du - dy * self.dv, dy * self.du + dx * self.dv + COVER / 2.0)
    }
}

impl Pose {
    /// The part of a row, `y` being its middle, in which |u| and |v| stay under `box_`, and |u + v| and
    /// |u - v| under `cut`.
    fn within(&self, y: f32, box_: f32, cut: f32) -> (f32, f32) {
        let (u, v) = self.inside(self.x, y);
        let mut part = (-4096.0f32, 4096.0f32);
        for (at, over, most) in [(u, self.over[0], box_), (v, self.over[1], box_), (u + v, self.over[2], cut), (u - v, self.over[3], cut)] {
            if over == 0.0 {
                if at.abs() > most {
                    return (0.0, 0.0);
                }
                continue;
            }
            let (a, b) = ((-most - at) * over, (most - at) * over);
            part = (part.0.max(a.min(b)), part.1.min(a.max(b)));
        }
        (self.x + part.0, self.x + part.1.max(part.0))
    }
    /// Where it hides everything behind it: inside its thin light and its round corners.
    fn solid(&self, y: f32) -> (i32, i32) {
        let inner = COVER / 2.0 - 2.7 / self.scale;
        let (a, b) = self.within(y, inner, 2.0 * inner - ROUND);
        // Whole pixels only.
        if b - a < 2.0 { NOWHERE } else { ((a + 0.5) as i32 + 1, (b - 0.5) as i32) }
    }
    /// All it touches in a row.
    fn covered(&self, y: f32, left: i32, right: i32) -> (i32, i32) {
        let (a, b) = self.within(y, COVER / 2.0 + 1.0, COVER * 4.0);
        ((a as i32 - 1).max(left), (b as i32 + 2).min(right))
    }
    /// All its shadow touches in a row.
    fn shaded(&self, y: i32, left: i32, right: i32) -> Option<(i32, i32)> {
        let (a, b) = self.within(y as f32 + 0.5 - DROP, COVER / 2.0 + SHADOW, COVER * 4.0);
        (b > a).then_some(((a as i32 - 1).max(left), (b as i32 + 2).min(right)))
    }
    /// Which place of a picture that wide the pixel (x, y) shows, times 65536, and how that goes on.
    fn cell(&self, side: usize, x: i32, y: i32) -> ((i32, i32), (i32, i32)) {
        const ONE: f32 = 65536.0;
        let zoom = (side as f32 - 1.0) / COVER;
        let (u, v) = self.inside(x as f32 + 0.5, y as f32 + 0.5);
        let at = |u: f32| (((u + COVER / 2.0) * zoom - 0.25) * ONE) as i32;
        ((at(u), at(v)), ((self.du * zoom * ONE) as i32, (self.dv * zoom * ONE) as i32))
    }
}

/// More never stand on the stage.
const MOST: usize = 12;
const NOWHERE: (i32, i32) = (0, 0);

/// What of `from..to` none of `hides` covers, piece by piece from the left.
fn gaps(hides: &[(i32, i32)], from: i32, to: i32, mut draw: impl FnMut(i32, i32)) {
    let mut x = from;
    while x < to {
        if let Some(h) = hides.iter().find(|h| h.0 <= x && x < h.1) {
            x = h.1;
            continue;
        }
        let end = hides.iter().filter(|h| h.0 > x && h.0 < h.1).fold(to, |end, h| end.min(h.0));
        draw(x, end);
        x = end;
    }
}

/// Is a finger at (x, y) on a sleeve that stands so far from the middle?
pub fn is_on(away: f32, x: f32, y: f32) -> bool {
    let (u, v) = pose(away, 0.0).inside(x, y);
    u.abs() <= COVER / 2.0 && v.abs() <= COVER / 2.0
}

pub struct Scene<'a> {
    pub light: &'a Light,
    pub fall: &'a Fall,
    /// Those farthest from the middle first.
    pub sleeves: &'a [Sleeve<'a>],
    pub ground: u32,
    /// Nobody sees the grain of what flies past: it is drawn without going between the pixels of a cover.
    pub fast: bool,
    /// The colour of the key on the one in front.
    pub key: u16,
}

/// A picture being drawn, by whoever has time: each call of `help` takes bands until none are left.
pub struct Work<'a> {
    scene: Scene<'a>,
    poses: [Pose; MOST],
    out: *mut u16,
    /// The glass itself, its pixels going backwards from this one, or null.
    glass: *mut u16,
    next: AtomicI32,
}
unsafe impl Sync for Work<'_> {}
impl<'a> Work<'a> {
    pub fn new(scene: Scene<'a>, out: &'a mut [u16], glass: *mut u16) -> Work<'a> {
        assert!(out.len() >= PIXELS);
        let mut poses = [pose(0.0, 0.0); MOST];
        scene.sleeves.iter().zip(&mut poses).for_each(|(s, to)| *to = pose(s.away, s.sink));
        Work { scene, poses, out: out.as_mut_ptr(), glass, next: AtomicI32::new(0) }
    }
    pub fn help(&self) {
        loop {
            let from = self.next.fetch_add(BAND, Ordering::Relaxed);
            if from >= TALL as i32 {
                return;
            }
            for y in from..(from + BAND).min(TALL as i32) {
                // Drawn in the near memory; the far one is only ever written, a whole row at a time.
                let mut line = [0u16; WIDE];
                self.scene.row(&self.poses, y, 0, WIDE as i32, &mut line);
                let part = &line[..];
                // Every row is handed out once, so no two hold the same one.
                unsafe {
                    let at = y as usize * WIDE;
                    // What flies past need not be kept: the picture it ends with is.
                    if !self.scene.fast || self.glass.is_null() {
                        core::ptr::copy_nonoverlapping(part.as_ptr(), self.out.add(at), part.len());
                    }
                    if !self.glass.is_null() {
                        // From its lowest address up, which is what the memory likes.
                        let mut to = self.glass.sub(y as usize * GLASS_WIDE + part.len() - 1);
                        if to as usize % 4 != 0 || part.len() % 2 != 0 {
                            for &c in part.iter().rev() {
                                to.write(c);
                                to = to.add(1);
                            }
                        } else {
                            // Two at a time.
                            for two in part.rchunks_exact(2) {
                                to.cast::<u32>().write((two[0] as u32) << 16 | two[1] as u32);
                                to = to.add(2);
                            }
                        }
                    }
                }
            }
        }
    }
}

impl Scene<'_> {
    fn row(&self, poses: &[Pose; MOST], y: i32, left: i32, right: i32, out: &mut [u16]) {
        // Nothing is drawn where one that stands nearer hides it: most of the glass is drawn once.
        let mut hides = [NOWHERE; MOST];
        let sleeves = &self.sleeves[..self.sleeves.len().min(MOST)];
        for ((s, p), to) in sleeves.iter().zip(poses).zip(&mut hides) {
            if s.away.abs() <= REACH - 0.6 {
                *to = p.solid(y as f32 + 0.5);
            }
        }
        let hides = &hides[..sleeves.len()];
        gaps(hides, left, right, |a, b| self.light_row(y, a, b, out));
        for (i, (s, p)) in sleeves.iter().zip(poses).enumerate() {
            let a = s.away.abs();
            // The outermost come out of nothing instead of being there at once.
            let there = ((REACH - a) / 0.6).clamp(0.0, 1.0);
            let much = if a < 1.0 { 0.62 } else { 0.42 } * there;
            if let Some((from, to)) = p.shaded(y, left, right) {
                gaps(&hides[i..], from, to, |a, b| shadow_row(p, &self.fall.dark, y, a, b, much, out));
            }
            let (from, to) = p.covered(y as f32 + 0.5, left, right);
            gaps(&hides[i + 1..], from, to, |a, b| sleeve_row(s, p, self, there, hides[i], y, a, b, out));
            if s.key > 0.01 {
                key_row(p, s.key, self.key, y, left, right, out);
            }
        }
    }

    fn light_row(&self, y: i32, left: i32, right: i32, out: &mut [u16]) {
        let light = &self.light.0[y as usize % 4];
        let fy = y as f32;
        let dy = (fy - 180.0) / 250.0;
        let edge = (fy / 90.0).min((TALL as f32 - 1.0 - fy) / 90.0).clamp(0.0, 1.0);
        let edge = (edge * edge * (3.0 - 2.0 * edge) * 4096.0) as u32;
        let room = 32768 - (dy * dy * 32768.0) as i32;
        // The light changes so slowly that four pixels share a level.
        let level = |x: usize| {
            let near = (room - self.fall.dx[x + 1] as i32).max(0) as u32;
            (((near * near >> 15) * edge >> 12) * (LEVELS as u32 - 1) >> 15) as usize % LEVELS
        };
        let (from, to) = (left as usize, right as usize);
        let (first, last) = (from.next_multiple_of(4).min(to), (to & !3).max(from));
        for x in (from..first).chain(last.max(first)..to) {
            out[x] = light[level(x & !3)][x % 4];
        }
        if first < last {
            for (i, four) in out[first..last].chunks_exact_mut(4).enumerate() {
                four.copy_from_slice(&light[level(first + i * 4)]);
            }
        }
    }
}

#[cfg(test)]
/// How far (x, y) is outside a box with round corners; less than 0 inside.
fn outside(x: f32, y: f32, half: f32, round: f32) -> f32 {
    let (qx, qy) = (x.abs() - half + round, y.abs() - half + round);
    if qx <= 0.0 || qy <= 0.0 { qx.max(qy) - round } else { root(qx * qx + qy * qy) - round }
}

/// Every other pixel of the edge of a shadow would look the same: it is worked out at one in STEP.
const SHIFT: i32 = 3;
const STEP: i32 = 1 << SHIFT;

fn shadow_row(p: &Pose, table: &[[u8; DARK]; DARK], y: i32, from: i32, to: i32, much: f32, out: &mut [u16]) {
    // From places that are the same whatever part of a row is drawn.
    let mut x = from & !(STEP - 1);
    let (u, v) = p.inside(x as f32 + 0.5, y as f32 + 0.5 - DROP);
    let (mut u, mut v) = ((u * 65536.0) as i32, (v * 65536.0) as i32);
    let (du, dv) = ((p.du * 65536.0) as i32 * STEP, (p.dv * 65536.0) as i32 * STEP);
    let much = (much * 32.0) as i32;
    const INNER: i32 = ((COVER / 2.0 - ROUND - 6.0) * 65536.0) as i32;
    // How dark it is, of 32 * 256.
    let dark = |u: i32, v: i32| {
        let q = |v: i32| ((v.abs() - INNER).max(0) >> 16).min(DARK as i32 - 1) as usize;
        table[q(v)][q(u)] as i32 * much
    };
    let mut now = dark(u, v);
    while x < to {
        (u, v) = (u + du, v + dv);
        let next = dark(u, v);
        if now | next != 0 {
            let by = (next - now) >> SHIFT;
            let mut much = now;
            for x in x..x + STEP {
                if x >= from && x < to {
                    let cell = &mut out[x as usize];
                    *cell = mix(*cell, 0, (much >> 8).max(0) as u32);
                }
                much += by;
            }
        }
        (x, now) = (x + STEP, next);
    }
}

/// The part of one sleeve from `from` to `to` in a row. Between the two ends of `solid` it hides all.
#[allow(clippy::too_many_arguments)]
fn sleeve_row(s: &Sleeve, p: &Pose, scene: &Scene, there: f32, solid: (i32, i32), y: i32, from: i32, to: i32, out: &mut [u16]) {
    let (a, b) = (solid.0.clamp(from, to), solid.1.clamp(from, to));
    if a >= b {
        return edge_row(s, p, scene, there, y, from, to, out);
    }
    edge_row(s, p, scene, there, y, from, a, out);
    let (mut at, by) = p.cell(s.side, a, y);
    let row = &mut out[a as usize..b as usize];
    let dark = plain(scene.ground);
    match s.pixels {
        Some(pixels) if fits(pixels.len(), s.side, at, by, row.len()) => {
            // Safety: a row is straight and both its ends are in the picture, which `fits` has seen.
            if scene.fast {
                const ROOM: u32 = 0x07e0_f81f;
                let lost = (plain(scene.ground) as u32 | (plain(scene.ground) as u32) << 16) & ROOM;
                let (lost, keep) = (lost * p.dim, 32 - p.dim);
                (at.0, at.1) = (at.0 + 0x8000, at.1 + 0x8000);
                for to in row {
                    let c = unsafe { *pixels.get_unchecked((at.1 >> 16) as usize * s.side + (at.0 >> 16) as usize) } as u32;
                    let one = (((c | c << 16) & ROOM) * keep + lost) >> 5 & ROOM;
                    *to = (one | one >> 16) as u16;
                    at = (at.0 + by.0, at.1 + by.1);
                }
                return edge_row(s, p, scene, there, y, b, to, out);
            }
            for to in row {
                *to = unsafe { sample(pixels, s.side, at.0, at.1, dark, p.dim) };
                at = (at.0 + by.0, at.1 + by.1);
            }
        }
        _ => row.fill(mix(plain(s.color), dark, p.dim)),
    }
    edge_row(s, p, scene, there, y, b, to, out);
}

/// Whether all of a row that starts at `at` lies in a picture, with the neighbours each pixel looks at.
fn fits(len: usize, side: usize, at: (i32, i32), by: (i32, i32), n: usize) -> bool {
    let good = |v: i32| v >= 0 && ((v >> 16) as usize) + 2 <= side;
    let last = n as i32 - 1;
    len >= side * side && good(at.0) && good(at.1) && good(at.0 + by.0 * last) && good(at.1 + by.1 * last)
}

/// Where a sleeve has its edge, or is only partly there. In 1024ths of a pixel.
fn edge_row(s: &Sleeve, p: &Pose, scene: &Scene, there: f32, y: i32, from: i32, to: i32, out: &mut [u16]) {
    if from >= to {
        return;
    }
    const INNER: i32 = ((COVER / 2.0 - ROUND) * 1024.0) as i32;
    let (mut at, by) = p.cell(s.side, from, y);
    let dark = plain(scene.ground);
    let color = mix(plain(s.color), dark, p.dim);
    let most = ((s.side as i32 - 1) << 16) - 1;
    let pixels = s.pixels.filter(|px| s.side > 1 && px.len() >= s.side * s.side);
    let (u, v) = p.inside(from as f32 + 0.5, y as f32 + 0.5);
    let (mut u, mut v) = ((u * 65536.0) as i32, (v * 65536.0) as i32);
    let (du, dv) = ((p.du * 65536.0) as i32, (p.dv * 65536.0) as i32);
    let (scale, there) = ((p.scale * 1024.0) as i32, (there * 32.0) as i32);
    for cell in &mut out[from as usize..to as usize] {
        let (qx, qy) = ((u.abs() >> 6) - INNER, (v.abs() >> 6) - INNER);
        let far = if qx <= 0 || qy <= 0 {
            qx.max(qy)
        } else {
            let q = |v: i32| (v as usize >> 8).min(CORNER - 1);
            scene.fall.corner[q(qy)][q(qx)] as i32
        };
        // How far outside it is; less than 0 inside.
        let d = (far - ROUND as i32 * 1024) * scale >> 10;
        let cover = (512 - d).clamp(0, 1024) * there >> 10;
        if cover > 0 {
            // Safety: both are held inside the picture.
            let c = pixels.map_or(color, |px| unsafe { sample(px, s.side, at.0.clamp(0, most), at.1.clamp(0, most), dark, p.dim) });
            // A thin light along the edge lifts it off what is behind.
            let c = mix(c, 0xffff, ((1638 - (d + 1024).abs()).clamp(0, 1024) >> 8) as u32);
            *cell = mix(*cell, c, cover as u32);
        }
        (u, v) = (u.wrapping_add(du), v.wrapping_add(dv));
        at = (at.0.wrapping_add(by.0), at.1.wrapping_add(by.1));
    }
}

/// Between four pixels, and `dim` of 32 lost in the dark, all in one word.
///
/// # Safety
/// (u, v) >> 16 and its neighbours to the right and below are in the picture.
#[inline(always)]
unsafe fn sample(from: &[u16], side: usize, u: i32, v: i32, dark: u16, dim: u32) -> u16 {
    const ROOM: u32 = 0x07e0_f81f;
    let wide = |c: u16| (c as u32 | (c as u32) << 16) & ROOM;
    let (fx, fy) = ((u >> 11 & 31) as u32, (v >> 11 & 31) as u32);
    let at = (v >> 16) as usize * side + (u >> 16) as usize;
    debug_assert!(at + side + 1 < from.len());
    let px = |i: usize| wide(*from.get_unchecked(i));
    let both = fx * fy >> 5;
    let four = px(at) * (32 + both - fx - fy) + px(at + 1) * (fx - both) + px(at + side) * (fy - both) + px(at + side + 1) * both;
    let one = four >> 5 & ROOM;
    let one = (one * (32 - dim) + wide(dark) * dim) >> 5 & ROOM;
    (one | one >> 16) as u16
}

/// The key on the corner of the one in front, with the arrow in it.
fn key_row(p: &Pose, grown: f32, color: u16, y: i32, left: i32, right: i32, out: &mut [u16]) {
    const R: f32 = 31.0;
    let r = R * grown;
    let (cx, cy) = (p.x + (COVER / 2.0 - 40.0) * p.scale, p.y - 40.0 * p.scale);
    let dy = y as f32 + 0.5 - cy;
    // First what it throws on the sleeve.
    for (r, dy, color, much) in [(r + 5.0, dy - 4.0, 0, 9.0), (r, dy, color, 32.0)] {
        if dy.abs() > r + 1.0 {
            continue;
        }
        let reach = root((r + 1.0) * (r + 1.0) - dy * dy);
        for x in ((cx - reach) as i32).max(left)..((cx + reach) as i32 + 1).min(right) {
            let dx = x as f32 + 0.5 - cx;
            let part = (r + 0.5 - root(dx * dx + dy * dy)).clamp(0.0, 1.0);
            let cell = &mut out[x as usize];
            *cell = mix(*cell, color, (part * much) as u32);
        }
    }
    let half = 12.0 * grown;
    let from = cx - 8.0 * grown;
    if dy.abs() < half {
        let long = 21.0 * grown * (1.0 - dy.abs() / half);
        for x in (from as i32).max(left)..((from + long) as i32 + 1).min(right) {
            let part = (from + long - x as f32).clamp(0.0, 1.0).min((x as f32 + 1.0 - from).clamp(0.0, 1.0));
            let cell = &mut out[x as usize];
            *cell = mix(*cell, plain(0x16161a), (part * 32.0) as u32);
        }
    }
}

/// The colour a cover is of as a whole, a little stronger than it is.
pub fn tone(pixels: &[u16]) -> u32 {
    let (mut r, mut g, mut b, mut n) = (0u32, 0u32, 0u32, 0u32);
    for &c in pixels.iter().step_by(37) {
        let (cr, cg, cb) = ((c >> 11) as u32 * 8, (c >> 5 & 63) as u32 * 4, (c & 31) as u32 * 8);
        // What has colour counts for more than what is grey.
        let weight = 1 + (cr.max(cg).max(cb) - cr.min(cg).min(cb)) / 16;
        (r, g, b, n) = (r + cr * weight, g + cg * weight, b + cb * weight, n + weight);
    }
    let n = n.max(1);
    let (r, g, b) = (r / n, g / n, b / n);
    let most = r.max(g).max(b).max(1);
    let up = |c: u32| (c * 235 / most).min(255);
    up(r) << 16 | up(g) << 8 | up(b)
}

#[cfg(test)]
mod tests {
    use super::*;

    const COLORS: [u32; 7] = [0xb9c8f0, 0xffc23d, 0x9fd3c7, 0xf4b6c2, 0xcdbdf2, 0xd6e9a8, 0xf6c9a0];

    fn draw(pos: f32, hands: usize, out: &mut [u16]) {
        let mut fall = Fall::NEW;
        fall.set();
        let mut light = Light::NEW;
        light.set(0x131316, COLORS[pos.round() as usize % 7]);
        let art: Vec<Vec<u16>> = COLORS.iter().map(|&c| (0..144 * 144).map(|i| if (i / 144 / 12 + i % 144 / 12) % 2 == 0 { plain(c) } else { mix(plain(c), 0, 6) }).collect()).collect();
        let mut sleeves: Vec<Sleeve> = (0..7).map(|i| Sleeve { pixels: Some(&art[i]), side: 144, color: COLORS[i], away: i as f32 - pos, key: (1.0 - (i as f32 - pos).abs() * 2.0).max(0.0), sink: 0.0 }).filter(|s| s.away.abs() < REACH).collect();
        sleeves.sort_by(|a, b| b.away.abs().total_cmp(&a.away.abs()));
        let scene = Scene { light: &light, fall: &fall, sleeves: &sleeves, ground: 0x131316, fast: false, key: plain(0xffc23d) };
        let work = Work::new(scene, out, core::ptr::null_mut());
        std::thread::scope(|s| (0..hands).for_each(|_| drop(s.spawn(|| work.help()))));
    }
    #[test]
    fn two_hands_draw_what_one_does() {
        let (mut one, mut two) = (vec![0; PIXELS], vec![0; PIXELS]);
        draw(3.0, 1, &mut one);
        draw(3.0, 2, &mut two);
        assert!(one == two);
    }

    #[test]
    fn its_edge_is_the_ground_of_the_page() {
        let mut out = vec![0; PIXELS];
        draw(3.0, 1, &mut out);
        assert!(out[..WIDE].iter().all(|&c| c == plain(0x131316)));
    }

    #[test]
    fn any_place_between_two_sleeves_can_be_drawn() {
        let mut out = vec![0; PIXELS];
        for i in -8..80 {
            draw((i as f32 * 0.1).max(0.0), 1, &mut out);
        }
    }

    #[test]
    fn a_finger_finds_a_sleeve_where_it_is_drawn() {
        assert!(is_on(0.0, MID_X, 200.0) && !is_on(0.0, MID_X, 60.0));
        assert!(is_on(1.0, MID_X + 190.0, 232.0) && !is_on(0.0, MID_X + 190.0, 232.0));
        assert!(!is_on(0.0, 20.0, 20.0));
    }

    #[test]
    fn the_glass_gets_the_same_picture_backwards_and_the_rail_stays() {
        const UNTOUCHED: u16 = 0xabcd;
        const RAIL: usize = GLASS_WIDE - WIDE;
        let (mut out, mut glass) = (vec![0; PIXELS], vec![UNTOUCHED; GLASS_WIDE * TALL]);
        let (fall, mut light) = (Fall::NEW, Light::NEW);
        light.set(0x131316, COLORS[0]);
        let sleeves = [Sleeve { pixels: None, side: 0, color: COLORS[1], away: 0.3, key: 0.4, sink: 0.0 }];
        let scene = Scene { light: &light, fall: &fall, sleeves: &sleeves, ground: 0x131316, fast: false, key: plain(0xffc23d) };
        let first = unsafe { glass.as_mut_ptr().add(GLASS_WIDE * TALL - 1 - RAIL) };
        Work::new(scene, &mut out, first).help();
        glass.reverse();
        for (row, drawn) in glass.chunks_exact(GLASS_WIDE).zip(out.chunks_exact(WIDE)) {
            assert!(row[..RAIL].iter().all(|&c| c == UNTOUCHED));
            assert!(&row[RAIL..] == drawn);
        }
    }

    #[test]
    fn what_hides_another_is_seen_whole() {
        // On a row through the middle nothing behind the one in front shows in it.
        let (a, b) = pose(0.0, 0.0).solid(FOOT - COVER / 2.0);
        assert!(a > MID_X as i32 - 110 && b < MID_X as i32 + 110 && b - a > 205, "{a} {b}");
        assert_eq!(pose(0.0, 0.0).solid(20.0), NOWHERE);
        for i in 0..40 {
            let p = pose(i as f32 * 0.1 - 2.0, 0.0);
            for y in 0..TALL as i32 {
                let (a, b) = p.solid(y as f32 + 0.5);
                for x in a..b {
                    let (u, v) = p.inside(x as f32 + 0.5, y as f32 + 0.5);
                    assert!(outside(u, v, COVER / 2.0, ROUND) * p.scale <= -2.59);
                }
            }
        }
    }

    #[test]
    fn gaps_are_what_is_left() {
        let mut seen = vec![];
        gaps(&[(5, 9), NOWHERE, (8, 12), (20, 40)], 0, 30, |a, b| seen.push((a, b)));
        assert_eq!(seen, [(0, 5), (12, 20)]);
    }

    /// STAGE=<folder> cargo test pictures
    #[test]
    fn pictures() {
        let Ok(to) = std::env::var("STAGE") else { return };
        for (name, pos) in [("still", 3.0), ("moving", 2.6), ("first", 0.0)] {
            let mut out = vec![0; PIXELS];
            draw(pos, 2, &mut out);
            let mut file = format!("P6 {WIDE} {TALL} 255\n").into_bytes();
            out.iter().for_each(|c| file.extend([(c >> 11 << 3) as u8, (c >> 5 << 2) as u8, (c << 3) as u8]));
            std::fs::write(format!("{to}/stage-{name}.ppm"), file).unwrap();
        }
    }
}
