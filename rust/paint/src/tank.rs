//! A tank of fish that answers a finger: it drops a crumb they race for, bursts a bubble, or has them all around it.
//! The fish are of real kinds, and each is drawn from two short tables: how high its body is from tail to nose, and
//! how far its fins stand off that.

use crate::paper::Paper;
use crate::play::{chance, Hand};
use crate::vinyl::{BAYER, cos, fine, mix, over, plain, root, sin, split};

const WHITE: u32 = 0xffffff;
const INK: u32 = 0x10131c;
const DEEP: u32 = 0x0a3a5e;
/// How far down the sand begins.
const FLOOR: f32 = 0.86;

const FISH: usize = 7;
const BUBBLES: usize = 10;
const CRUMBS: usize = 6;
const POP: f32 = 0.3;
#[derive(Clone, Copy)]
struct Swimmer {
    x: f32,
    y: f32,
    vx: f32,
    vy: f32,
    /// -1 looks left, 1 right; in between it is turning.
    way: f32,
    size: f32,
    /// It has just eaten: 1 and then less.
    fed: f32,
}
#[derive(Clone, Copy)]
struct Bubble {
    x: f32,
    y: f32,
    r: f32,
    /// Seconds since it burst; below zero it has not.
    burst: f32,
}
/// What swims in the tank. A tap drops a crumb they race for or bursts a bubble; a finger that stays has them
/// all around it.
pub struct Tank {
    w: f32,
    h: f32,
    fish: [Swimmer; FISH],
    bubbles: [Bubble; BUBBLES],
    crumbs: [Option<(f32, f32)>; CRUMBS],
    next: usize,
    born: u32,
}
fn size_of(i: usize, w: f32, h: f32) -> f32 {
    h.min(w * 0.8) * (0.038 + 0.034 * chance(i as u32 + 11))
}
/// The picture of one: how wide and high it is, and where in it the fish has its middle.
#[derive(Clone, Copy)]
struct Cell {
    w: usize,
    h: usize,
    x: f32,
    y: f32,
    long: f32,
}
fn cell_of(i: usize, w: f32, h: f32) -> Cell {
    let (k, long) = (&KINDS[i % KINDS.len()], size_of(i, w, h) * 2.1);
    let (x, y) = ((1.0 + k.tail.1) * long + 2.0, (k.high + k.fin.0) * long + 2.0);
    Cell { w: (x + long) as usize + 3, h: (y + (k.high + k.fin.1) * long) as usize + 3, x, y, long }
}
/// The fish, each drawn once as it looks to the right: the colours and how much of each dot is there.
///
/// Column by column: `px` is the colour times how much is there, in a form that `lay` adds up in one go, and `is` how
/// much, of 32. The first row of a column has no picture but tells where there is any: from which row, and before which.
pub struct Shoal<'a> {
    pub px: &'a mut [u32],
    pub is: &'a mut [u8],
}
/// Which parts of a picture there is something in: a word for each strip of `STRIP` rows, a bit for each `ACROSS` dots.
#[derive(Clone, Copy)]
pub struct Marks([u32; 26]);
/// So many rows are drawn at a time.
pub const STRIP: usize = 40;
const ACROSS: usize = 32;
impl Marks {
    pub const NONE: Marks = Marks([0; 26]);
    pub const ALL: Marks = Marks([u32::MAX; 26]);
    fn put(&mut self, (x0, y0, x1, y1): (f32, f32, f32, f32), (w, h): (f32, f32)) {
        if x1 < 0.0 || y1 < 0.0 || x0 >= w || y0 >= h {
            return;
        }
        let bit = |x: f32| (x.max(0.0) as usize / ACROSS).min(31);
        let (a, b) = (bit(x0), bit(x1));
        let bits = (u32::MAX >> (31 - (b - a))) << a;
        let last = (y1.min(h) as usize / STRIP).min(self.0.len() - 1);
        for strip in &mut self.0[y0.max(0.0) as usize / STRIP..=last] {
            *strip |= bits;
        }
    }
    pub fn with(self, other: Marks) -> Marks {
        Marks(core::array::from_fn(|i| self.0[i] | other.0[i]))
    }
    /// The marked parts of the strip that begins at row `y`: from where to where, of `w` dots.
    pub fn runs(&self, y: usize, w: usize) -> impl Iterator<Item = (usize, usize)> {
        let mut left = self.0.get(y / STRIP).copied().unwrap_or(u32::MAX);
        core::iter::from_fn(move || {
            let a = left.trailing_zeros() as usize;
            if left == 0 || a * ACROSS >= w {
                return None;
            }
            let n = (left >> a).trailing_ones() as usize;
            left = if a + n >= 32 { 0 } else { left >> (a + n) << (a + n) };
            // The last bit stands for whatever is right of it.
            Some((a * ACROSS, if a + n >= 32 { w } else { ((a + n) * ACROSS).min(w) }))
        })
    }
}
/// The same, only to be looked at.
pub struct Shown<'a> {
    pub px: &'a [u32],
    pub is: &'a [u8],
}
impl Shoal<'_> {
    /// How many dots they take in a tank of that size.
    pub fn room(w: usize, h: usize) -> usize {
        (0..FISH).map(|i| cell_of(i, w as f32, h as f32)).map(|c| c.w * c.h).sum()
    }
    /// How much `draw` asks for to draw them in.
    pub fn rough(w: usize, h: usize) -> usize {
        (0..FISH).map(|i| cell_of(i, w as f32, h as f32)).map(|c| 2 * c.w * c.h).max().unwrap_or(0)
    }
    pub fn draw(&mut self, w: usize, h: usize, rough: &mut [u16]) {
        let (w, h) = (w as f32, h as f32);
        let mut at = 0;
        for i in 0..FISH {
            let c = cell_of(i, w, h);
            let n = c.w * c.h;
            let (px, is) = rough[..2 * n].split_at_mut(n);
            px.fill(0);
            is.fill(0);
            let rank = (0..FISH).filter(|&o| size_of(o, w, h) < size_of(i, w, h)).count();
            fish(px, is, &c, &KINDS[i % KINDS.len()], 0.18 * (1.0 - rank as f32 / (FISH - 1) as f32));
            let columns = self.px[at..at + n].chunks_exact_mut(c.h).zip(self.is[at..at + n].chunks_exact_mut(c.h));
            for (x, (to, much)) in columns.enumerate() {
                let (mut first, mut end) = (0, 0);
                for y in 1..c.h {
                    let is = is[y * c.w + x] as u32;
                    much[y] = is as u8;
                    to[y] = ready(px[y * c.w + x], is);
                    if is > 0 {
                        first = if end == 0 { y } else { first };
                        end = y + 1;
                    }
                }
                to[0] = (first | end << 16) as u32;
                much[0] = 0;
            }
            at += n;
        }
    }
}
/// Red, green and blue apart in one word, each with room above it.
const ROOM: u32 = 0x07e0_f81f;
/// The same with two bits more to each: a colour times 32 and by 8.
const FINE: u32 = 0x1fe3_f87f;
fn ready(c: u16, is: u32) -> u32 {
    ((c as u32 | (c as u32) << 16) & ROOM).wrapping_mul(is) >> 3 & FINE
}
/// Between two rows of a fish, `f` of 8 of the second, over what lies there.
#[inline(always)]
fn lay(to: &mut u16, (a, b): (u32, u32), (is, too): (u32, u32), f: u32) {
    let much = is * (8 - f) + too * f;
    if much == 0 {
        return;
    }
    let color = (a * (8 - f)).wrapping_add(b * f);
    let under = (*to as u32 | (*to as u32) << 16) & ROOM;
    // A half of the last step, so that it does not get darker.
    let m = color.wrapping_add(under.wrapping_mul(32 - (much >> 3))).wrapping_add(HALF) >> 5 & ROOM;
    *to = (m | m >> 16) as u16;
}
const HALF: u32 = 12 | 12 << 11 | 12 << 21;
impl Tank {
    pub const NEW: Tank = Tank {
        w: 0.0,
        h: 0.0,
        fish: [Swimmer { x: 0.0, y: 0.0, vx: 0.0, vy: 0.0, way: 1.0, size: 0.0, fed: 0.0 }; FISH],
        bubbles: [Bubble { x: 0.0, y: 0.0, r: 0.0, burst: -1.0 }; BUBBLES],
        crumbs: [None; CRUMBS],
        next: 0,
        born: 0,
    };

    fn fill(&mut self, w: f32, h: f32) {
        *self = Tank { w, h, ..Tank::NEW };
        for (i, f) in (0..).zip(&mut self.fish) {
            *f = Swimmer { x: w * chance(i + 21), y: h * (0.15 + 0.65 * chance(i + 31)), size: size_of(i as usize, w, h), ..*f };
        }
        for i in 0..BUBBLES {
            self.bubbles[i] = self.fresh_bubble();
            self.bubbles[i].y = h * chance(i as u32 + 40);
        }
    }
    fn fresh_bubble(&mut self) -> Bubble {
        self.born = self.born.wrapping_add(3);
        let r = 3.0 + 7.0 * chance(self.born);
        Bubble { x: self.w * chance(self.born + 1), y: self.h + r * 2.0 + 60.0 * chance(self.born + 2), r, burst: -1.0 }
    }

    fn tap(&mut self, x: f32, y: f32) {
        let hit = self.bubbles.iter_mut().find(|b| {
            let (dx, dy) = (b.x - x, b.y - y);
            b.burst < 0.0 && root(dx * dx + dy * dy) < b.r + 14.0
        });
        if let Some(b) = hit {
            b.burst = 0.0;
            return;
        }
        self.crumbs[self.next] = Some((x, y));
        self.next = (self.next + 1) % CRUMBS;
    }

    pub fn step(&mut self, w: f32, h: f32, hand: &Hand, s: f32, dt: f32) {
        if (self.w, self.h) != (w, h) {
            self.fill(w, h);
        }
        if hand.is_new {
            self.tap(hand.x, hand.y);
        }
        for i in 0..BUBBLES {
            let mut b = self.bubbles[i];
            b.y -= (16.0 + b.r * 4.0) * dt;
            if b.burst >= 0.0 {
                b.burst += dt;
            }
            self.bubbles[i] = if b.y < -b.r || b.burst > POP { self.fresh_bubble() } else { b };
        }
        for c in &mut self.crumbs {
            *c = c.map(|(x, y)| (x, y + 26.0 * dt)).filter(|c| c.1 < h);
        }
        for (i, f) in (0u32..).zip(&mut self.fish) {
            let off = |(x, y): (f32, f32)| root((x - f.x) * (x - f.x) + (y - f.y) * (y - f.y));
            let crumb = (0..CRUMBS).filter_map(|n| self.crumbs[n].map(|c| (n, c))).min_by(|a, b| off(a.1).total_cmp(&off(b.1)));
            let (to, fast) = if let Some((n, c)) = crumb {
                if off(c) < f.size * 1.4 {
                    self.crumbs[n] = None;
                    f.fed = 1.0;
                }
                (c, 200.0)
            } else if hand.is_down {
                let (a, r) = (s * 70.0 + i as f32 * 360.0 / FISH as f32, 30.0 + 7.0 * i as f32);
                ((hand.x + r * cos(a), hand.y + r * sin(a)), 260.0)
            } else {
                let leg = (s * 0.11 + i as f32 / FISH as f32) as u32 * 31 + i * 7;
                ((w * (0.06 + 0.88 * chance(leg)), h * (0.10 + 0.62 * ((i as f32 * 3.0 % 7.0) / 7.0 + 0.16 * chance(leg + 77)))), 34.0 + 30.0 * chance(i + 5))
            };
            let to = (to.0.clamp(f.size, (w - f.size).max(f.size)), to.1.clamp(f.size, (h - f.size).max(f.size)));
            let far = off(to).max(1.0);
            let speed = fast.min(far * 3.0);
            let near = (dt * 4.0).min(1.0);
            f.vx += ((to.0 - f.x) / far * speed - f.vx) * near;
            f.vy += ((to.1 - f.y) / far * speed - f.vy) * near;
            f.x += f.vx * dt;
            f.y += f.vy * dt;
            if f.vx.abs() > 8.0 {
                f.way += (f.vx.signum() - f.way) * (dt * 9.0).min(1.0);
            }
            f.fed = (f.fed - dt * 1.4).max(0.0);
        }
    }

    /// What never moves: it is drawn once and kept, for it takes far longer than the fish.
    pub fn bed(p: &mut Paper) {
        let (w, h) = (p.w as f32, p.h as f32);
        water(p, h * FLOOR);
        reef(p, w, h * FLOOR);
    }
    /// Over a bed that lies there. The paper is as wide as the tank and may be a strip of it, from row `top` on.
    pub fn draw(&self, p: &mut Paper, top: usize, shoal: &Shown, s: f32) {
        let (w, h, top) = (self.w, self.h, top as f32);
        plants(p, w, h * FLOOR, top, s);
        for b in &self.bubbles {
            if b.burst >= 0.0 {
                p.ring((b.x, b.y - top), b.r + 60.0 * b.burst, 3.0 * (1.0 - b.burst / POP).max(0.2), 1.0, 0xdff2fa);
                continue;
            }
            bubble(p, b.x + 3.0 * sin(s * 150.0 + b.y), b.y - top, b.r);
        }
        school(p, w, h, top, s);
        for (x, y) in self.crumbs.iter().flatten() {
            p.disc(*x, *y - top, 4.0, 0xffc23d);
        }
        // The far ones are small, bluish, and behind the near ones.
        let mut order: [usize; FISH] = core::array::from_fn(|i| i);
        order.sort_unstable_by(|&a, &b| self.fish[a].size.total_cmp(&self.fish[b].size));
        for i in order {
            let at = (0..i).map(|o| cell_of(o, w, h)).map(|c| c.w * c.h).sum::<usize>();
            let c = cell_of(i, w, h);
            swim(p, &shoal.px[at..at + c.w * c.h], &shoal.is[at..at + c.w * c.h], &c, &self.how(i, top, s));
        }
        front(p, w, h, top, s);
    }
    fn how(&self, i: usize, top: f32, s: f32) -> Swim {
        let f = &self.fish[i];
        let hurry = ((f.vx.abs() + f.vy.abs()) / 240.0).min(1.0);
        Swim {
            x: f.x,
            y: f.y - top + 4.0 * sin(s * 80.0 + i as f32 * 90.0),
            grown: 1.0 + 0.2 * f.fed,
            way: if f.way.abs() < 0.25 { 0.25f32.copysign(f.way) } else { f.way },
            lean: (f.vy / (f.vx.abs() + 60.0)).clamp(-1.0, 1.0) * 0.4,
            beat: sin(s * (330.0 + 420.0 * hurry) + i as f32 * 130.0),
        }
    }
    /// The parts that `draw` touches at that moment: all else is the bed.
    pub fn marks(&self, s: f32) -> Marks {
        let (w, h) = (self.w, self.h);
        let mut m = Marks::NONE;
        let mut put = |x0: f32, y0: f32, x1: f32, y1: f32| m.put((x0, y0, x1, y1), (w, h));
        let mut leaf = |(x, y): (f32, f32), tall: f32, wide: f32| put(x - 0.14 * tall - wide, y - tall - 1.0, x + 0.19 * tall + wide, y + 1.0);
        let floor = h * FLOOR;
        let u = w.min(floor * 1.16) / 540.0;
        for (x, tall, wide, _) in PLANTS {
            leaf((x * u, floor - 12.0 * u), tall * u, wide * u);
        }
        let u = w.min(h) / 540.0;
        for (x, tall) in FRONT {
            leaf((w - x * u, h + 6.0), tall * u, 17.0 * u);
        }
        for b in &self.bubbles {
            let r = b.r + 6.0 + if b.burst >= 0.0 { 60.0 * b.burst } else { 0.0 };
            put(b.x - r, b.y - r, b.x + r, b.y + r);
        }
        for (x, y) in self.crumbs.iter().flatten() {
            put(x - 6.0, y - 6.0, x + 6.0, y + 6.0);
        }
        let l = h.min(w) * 0.016;
        for i in 0..SCHOOL {
            let (x, y, _) = little(i, w, h, s);
            put(x - 1.8 * l - 2.0, y - l - 2.0, x + 1.8 * l + 2.0, y + l + 2.0);
        }
        for i in 0..FISH {
            let (x0, y0, x1, y1) = self.how(i, 0.0, s).bounds(&cell_of(i, w, h));
            put(x0, y0, x1, y1);
        }
        m
    }
}

/* ---------------------------------------------------------------- what they live in */

/// Light from above that comes down in slanting beams, darker water below, and sand.
fn water(p: &mut Paper, floor: f32) {
    let (w, tall) = (p.w, p.h as f32);
    let (high, low) = (split(0x3fb6cf), split(0x1c7ba6));
    let beams: [(f32, f32, f32); 5] = core::array::from_fn(|i| {
        let i = i as f32;
        ((0.08 + 0.21 * i) * w as f32, (0.05 + 0.025 * sin(i * 130.0)) * w as f32, 6.0 + 2.5 * sin(i * 95.0))
    });
    let light = plain(0xc8f4f4);
    for (y, row) in p.px.chunks_exact_mut(w).enumerate() {
        let far = y as f32 / tall;
        let c = if far < 0.5 { over(high, 0x1c7ba6, far * 2.0) } else { over(low, DEEP, far * 2.0 - 1.0) };
        let four: [u16; 4] = core::array::from_fn(|x| fine(c, x, y));
        row.iter_mut().enumerate().for_each(|(x, to)| *to = four[x % 4]);
        let fades = 1.0 - far * 1.15;
        if fades <= 0.0 {
            continue;
        }
        for (x, wide, much) in beams {
            let (middle, half) = (x + y as f32 * 0.34, wide * (0.5 + far));
            for x in (middle - half).max(0.0) as usize..((middle + half).max(0.0) as usize).min(w) {
                let off = (x as f32 + 0.5 - middle) / half;
                let much = much * fades * (1.0 - off * off).max(0.0) + (BAYER[y % 4 * 4 + x % 4] + 0.5) / 16.0;
                row[x] = mix(row[x], light, much as u32);
            }
        }
    }
    // Hills far off, then the sand with the light that plays on it.
    let hill = |x: f32, k: f32, r: f32| floor - tall * (r + 0.05 * sin(x * 0.42 + k) + 0.03 * sin(x * 1.1 + k * 2.0));
    for x in 0..w {
        let fx = x as f32 * 540.0 / w as f32;
        let (far, near) = (hill(fx, 40.0, 0.13) as usize, hill(fx * 1.3, 200.0, 0.05) as usize);
        let sand = (floor + tall * 0.018 * sin(fx * 0.8 + 30.0)) as usize;
        for y in far.min(p.h)..p.h {
            let to = &mut p.px[y * w + x];
            if y < near {
                *to = mix(*to, plain(0x14577f), 14);
            } else if y < sand {
                *to = mix(*to, plain(0x0f4468), 20);
            } else {
                let down = (y - sand) as f32 / (tall - sand as f32).max(1.0);
                let play = sin(fx * 3.1 + y as f32 * 5.0) * sin(fx * 1.7 - y as f32 * 7.0);
                let c = over(split(0xe6cf9b), 0x7f8f86, down * 0.75);
                *to = fine(over(c, WHITE, (play - 0.35).max(0.0) * 0.35), x, y);
            }
        }
    }
}

/// A leaf of weed that narrows to its tip and gives way to the water more the higher it is. Row by row.
fn weed(p: &mut Paper, (x, y): (f32, f32), tall: f32, wide: f32, s: f32, rgb: u32) {
    let c = plain(rgb);
    for row in (y - tall).max(0.0) as usize..(y.max(0.0) as usize).min(p.h) {
        let up = (y - row as f32) / tall;
        let middle = x + tall * 0.13 * up * sin(s * 45.0 + x * 1.7 - up * 150.0) + tall * 0.05 * up;
        let half = wide * 0.5 * root(1.0 - up * up).max(0.0) * (1.0 - 0.35 * up);
        span(p, row, middle - half, middle + half, c);
    }
}
/// Part of a row, its ends as soft as they fall between two dots.
fn span(p: &mut Paper, y: usize, from: f32, to: f32, c: u16) {
    let (from, to) = (from.clamp(0.0, p.w as f32), to.clamp(0.0, p.w as f32));
    let (a, b) = (from as usize, to as usize);
    let row = &mut p.px[y * p.w..(y + 1) * p.w];
    if b <= a {
        return;
    }
    row[a] = mix(row[a], c, ((1.0 - (from - a as f32)) * 32.0) as u32);
    row[a + 1..b].fill(c);
    if let Some(end) = row.get_mut(b) {
        *end = mix(*end, c, ((to - b as f32) * 32.0) as u32);
    }
}
/// A skin of light round clear water, and a gleam.
fn bubble(p: &mut Paper, x: f32, y: f32, r: f32) {
    let skin = plain(0xbfeaf6);
    for py in (y - r - 1.0).max(0.0) as usize..((y + r + 2.0).max(0.0) as usize).min(p.h) {
        for px in (x - r - 1.0).max(0.0) as usize..((x + r + 2.0).max(0.0) as usize).min(p.w) {
            let (dx, dy) = (px as f32 + 0.5 - x, py as f32 + 0.5 - y);
            let far = root(dx * dx + dy * dy);
            let edge = (1.0 - (far - r + 0.5).abs()).clamp(0.0, 1.0);
            let much = if far < r - 0.5 { 5.0 + 15.0 * edge } else { 20.0 * edge };
            let gleam = dx * dx + dy * dy + r * 0.7 * (dx + dy) + 0.2 * r * r < 0.0;
            let cell = &mut p.px[py * p.w + px];
            *cell = mix(*cell, skin, if gleam { 26 } else { much as u32 });
        }
    }
}
const PLANTS: [(f32, f32, f32, u32); 4] = [(30.0, 210.0, 15.0, 0x14705d), (62.0, 280.0, 17.0, 0x1c8a6a), (92.0, 190.0, 14.0, 0x2aa277), (124.0, 240.0, 15.0, 0x188064)];
const FRONT: [(f32, f32); 3] = [(16.0, 120.0), (40.0, 84.0), (60.0, 58.0)];
fn plants(p: &mut Paper, w: f32, floor: f32, top: f32, s: f32) {
    let u = w.min(floor * 1.16) / 540.0;
    for (x, tall, wide, rgb) in PLANTS {
        weed(p, (x * u, floor - 12.0 * u - top), tall * u, wide * u, s, rgb);
    }
}
fn reef(p: &mut Paper, w: f32, floor: f32) {
    let u = w.min(floor * 1.16) / 540.0;
    for (x, y, a, b, rgb) in [(40.0, 14.0, 74.0, 50.0, 0x35506b), (120.0, 20.0, 56.0, 34.0, 0x2b4560), (32.0, 2.0, 46.0, 26.0, 0x4b6a86), (112.0, 12.0, 32.0, 14.0, 0x3f5d79)] {
        p.oval(x * u, floor + y * u, a * u, b * u, rgb, 1.0);
    }
    let right = |x: f32| w - x * u;
    // Fans of coral: branches that part and part again.
    for (x, tall, rgb, tip) in [(150.0, 118.0, 0xd9486e, 0xff8fa6), (70.0, 158.0, 0xe8743b, 0xffb27a)] {
        let foot = (right(x), floor + 12.0 * u);
        for i in 0..5 {
            let lean = (i as f32 - 2.0) * 21.0;
            let mid = (foot.0 + tall * u * 0.55 * sin(lean), foot.1 - tall * u * 0.55 * cos(lean));
            p.line(foot, mid, 11.0 * u, rgb);
            for side in [-17.0, 15.0] {
                let end = (mid.0 + tall * u * 0.45 * sin(lean + side), mid.1 - tall * u * 0.45 * cos(lean + side));
                p.line(mid, end, 8.0 * u, rgb);
                p.disc(end.0, end.1, 5.0 * u, tip);
            }
        }
    }
    // An anemone, its arms swaying.
    let foot = (right(226.0), floor + 14.0 * u);
    for i in 0..9 {
        let lean = (i as f32 - 4.0) * 15.0 + 5.0 * sin(i as f32 * 137.0);
        let end = (foot.0 + 46.0 * u * sin(lean), foot.1 - 46.0 * u * cos(lean));
        p.line(foot, end, 9.0 * u, 0xa78bdc);
        p.disc(end.0, end.1, 6.0 * u, 0xe3d4ff);
    }
    p.oval(right(226.0), floor + 16.0 * u, 26.0 * u, 13.0 * u, 0x7f62b8, 1.0);
    p.oval(right(104.0), floor + 22.0 * u, 74.0 * u, 20.0 * u, 0x3c5872, 1.0);
    let (x, y) = (w * 0.36, floor * 1.099);
    for i in 0..5 {
        let a = i as f32 * 72.0 + 8.0;
        p.line((x, y), (x + 17.0 * u * sin(a), y - 13.0 * u * cos(a)), 10.0 * u, 0xe0603f);
    }
    p.disc(x, y - 1.0, 4.0 * u, 0xffa27e);
}
/// Nearer than the fish: a little weed at the edge.
fn front(p: &mut Paper, w: f32, h: f32, top: f32, s: f32) {
    let u = w.min(h) / 540.0;
    for (x, tall) in FRONT {
        weed(p, (w - x * u, h + 6.0 - top), tall * u, 17.0 * u, s, 0x0e5a4a);
    }
}
const SCHOOL: u32 = 11;
/// Where one of them is, and which way it looks.
fn little(i: u32, w: f32, h: f32, s: f32) -> (f32, f32, f32) {
    let turn = s * 7.0;
    let (dx, dy) = (chance(i + 60) - 0.5, chance(i + 90) - 0.5);
    let x = w * (0.5 + 0.42 * sin(turn)) + dx * w * 0.26;
    let y = h * (0.30 + 0.07 * sin(s * 13.0)) + dy * h * 0.17 + 3.0 * sin(s * 100.0 + i as f32 * 70.0);
    (x, y, if cos(turn) > 0.0 { 1.0 } else { -1.0 })
}
/// Little ones that go round together, as one.
fn school(p: &mut Paper, w: f32, h: f32, top: f32, s: f32) {
    for i in 0..SCHOOL {
        let (x, y, way) = little(i, w, h, s);
        let y = y - top;
        let l = h.min(w) * 0.016;
        if y < -2.0 * l - 2.0 || y > p.h as f32 + 2.0 * l + 2.0 {
            continue;
        }
        p.oval(x, y, l, l * 0.42, 0x2a6f9c, 0.9);
        p.line((x - way * l * 0.7, y - l * 0.1), (x + way * l * 0.6, y - l * 0.1), l * 0.24, 0x7df0ff);
        p.line((x - way * l * 0.9, y), (x - way * l * 1.5, y - l * 0.35), l * 0.3, 0xe85d5d);
        p.line((x - way * l * 0.9, y), (x - way * l * 1.5, y + l * 0.35), l * 0.3, 0xe85d5d);
    }
}

/* ---------------------------------------------------------------- the fish */

/// A kind of fish. Along its length -1 is where the tail begins and 1 the nose; heights are in halves of that length.
struct Kind {
    /// How high the body is where it is highest, and how high its fins stand above and below.
    high: f32,
    fin: (f32, f32),
    /// The tail: how high, how long, and how deep it is cut in.
    tail: (f32, f32, f32),
    paint: fn(f32, f32) -> u32,
    fins: u32,
    tail_color: u32,
}
const KINDS: [Kind; 6] = [
    Kind { high: 0.50, fin: (0.24, 0.20), tail: (0.42, 0.46, 0.05), paint: clown, fins: 0xf08030, tail_color: 0xf08030 },
    Kind { high: 0.58, fin: (0.20, 0.17), tail: (0.50, 0.46, 0.55), paint: tang, fins: 0x2450c8, tail_color: 0xffd23f },
    Kind { high: 0.80, fin: (0.26, 0.22), tail: (0.46, 0.38, 0.35), paint: sun, fins: 0xf2b81e, tail_color: 0xffd84a },
    Kind { high: 0.86, fin: (0.72, 0.46), tail: (0.44, 0.42, 0.30), paint: angel, fins: 0xf3e7c4, tail_color: 0xf6ecd0 },
    Kind { high: 0.46, fin: (0.22, 0.20), tail: (0.42, 0.50, 0.50), paint: royal, fins: 0xb14fd0, tail_color: 0xffcf3d },
    Kind { high: 0.74, fin: (0.22, 0.20), tail: (0.40, 0.36, 0.20), paint: coral, fins: 0xffb35c, tail_color: 0xfff0dc },
];
/// `u` from tail to nose, `v` from the belly, -1, to the back, 1.
fn clown(u: f32, v: f32) -> u32 {
    for (at, half) in [(0.44, 0.115), (-0.14, 0.135), (-0.80, 0.08)] {
        let off = (u - at - 0.07 * (1.0 - v * v)).abs() - half;
        if off < 0.0 {
            return 0xfaf6ee;
        }
        if off < 0.05 {
            return 0x1b1a20;
        }
    }
    0xf4722b
}
fn tang(u: f32, v: f32) -> u32 {
    // A dark band along the back that bows down to a hook behind the head, and leaves an oval free.
    let (a, b) = ((u + 0.22) / 0.52, (v - 0.22) / 0.62);
    let (c, d) = ((u + 0.10) / 0.27, (v - 0.12) / 0.30);
    if u < -0.70 && v.abs() < 0.8 + (u + 0.70) { 0xffd23f } else if a * a + b * b < 1.0 && c * c + d * d > 1.0 { 0x18204a } else { 0x3d7cff }
}
fn sun(u: f32, _: f32) -> u32 {
    if u < -0.88 { 0xfff6d8 } else { 0xffd22e }
}
fn angel(u: f32, v: f32) -> u32 {
    let near = |at: f32, half: f32| (u - at + 0.10 * v).abs() < half;
    if near(0.52, 0.09) || near(-0.02, 0.15) || near(-0.70, 0.10) { 0x20222e } else if u > 0.62 || (u < -0.2 && v > 0.1) { 0xffcf4a } else { 0xf8f1dc }
}
fn royal(u: f32, v: f32) -> u32 {
    // The two colours run into each other in a row of spots.
    let edge = u + 0.10 * sin(v * 900.0);
    if edge > 0.02 { 0x9a35c9 } else if edge > -0.12 { 0xd37a8c } else { 0xffcb35 }
}
fn coral(u: f32, v: f32) -> u32 {
    let along = u * 6.0 + v * 0.8 + 20.0;
    let stripe = along - along as i32 as f32;
    if (0.54..0.70).contains(&u) { 0x26222c } else if u > -0.75 && stripe < 0.42 { 0xff9a3c } else { 0xfff3e2 }
}

struct Swim {
    x: f32,
    y: f32,
    grown: f32,
    /// -1 to 1: which way it looks, and how much of its side is seen.
    way: f32,
    /// How steeply it goes down.
    lean: f32,
    /// Where its tail is on its way from side to side, -1 to 1.
    beat: f32,
}
impl Swim {
    /// No dot of it is outside: left, top, right, foot.
    fn bounds(&self, c: &Cell) -> (f32, f32, f32, f32) {
        let flat = self.way.abs() * self.grown;
        let (left, right) = if self.way > 0.0 { (c.x, c.w as f32 - c.x) } else { (c.w as f32 - c.x, c.x) };
        // How far leaning and beating takes the tail up or down.
        let off = c.long * (1.6 * self.lean.abs() + 0.16);
        let (up, down) = ((c.y + off) * self.grown, (c.h as f32 - c.y + off) * self.grown);
        (self.x - left * flat - 1.0, self.y - up - 2.0, self.x + right * flat + 1.0, self.y + down + 2.0)
    }
}
/// Lays the picture of one where it is, column by column shifted as it leans and beats its tail.
fn swim(p: &mut Paper, px: &[u32], is: &[u8], c: &Cell, f: &Swim) {
    let (l, flat) = (c.long, f.way.abs() * f.grown);
    let (_, up, _, down) = f.bounds(c);
    if down < 0.0 || up > p.h as f32 {
        return;
    }
    let (left, right) = if f.way > 0.0 { (c.x, c.w as f32 - c.x) } else { (c.w as f32 - c.x, c.x) };
    let (x0, x1) = ((f.x - left * flat).max(0.0) as usize, ((f.x + right * flat).max(0.0) as usize).min(p.w));
    // How far one goes in the picture for a row of the sheet, in 1/65536.
    let step = (65536.0 / f.grown) as i32;
    let (across, back) = (f.way.signum() / flat, 1.0 / f.grown);
    let sweep = 1.0 / (0.80 + 0.20 * f.beat);
    let tall = p.h as i32;
    // A few columns at a time, and of those a few rows: as many as stay near the processor. The rows of the glass are as
    // far apart as it takes for more of them to push each other out.
    const COLUMNS: usize = 64;
    const ROWS: i32 = 16;
    let mut ways = [Way { x: 0, column: 0, zero: 0, y0: 0, y1: 0 }; COLUMNS];
    let mut n = 0;
    for x in x0..x1 {
        if n == COLUMNS {
            bands(p, px, is, c, &ways, step, ROWS);
            n = 0;
        }
        let along = (x as f32 + 0.5 - f.x) * across;
        let u = along / l;
        // A tail that beats away from the eye looks shorter.
        let from = if u < -0.86 { (-0.86 + (u + 0.86) * sweep) * l } else { along };
        let swing = if u < 0.2 { 0.05 * f.beat * (0.2 - u) * (0.2 - u) * l } else { 0.0 };
        let at = c.x + from;
        if at < 0.0 || at >= c.w as f32 {
            continue;
        }
        let column = at as usize * c.h;
        let (first, end) = ((px[column] & 0xffff) as i32, (px[column] >> 16) as i32);
        if end == 0 {
            continue;
        }
        // The row of the picture that is seen in row 0 of the sheet, and the rows it takes there.
        let zero = ((c.y - (f.y - 0.5) * back - along * f.lean - swing) * 65536.0) as i32;
        let row = |v: i32| ((v << 16) - zero + step - 1).div_euclid(step).clamp(0, tall);
        let (y0, y1) = (row((first - 1).max(1)), row(end.min(c.h as i32 - 1)));
        if y0 >= y1 {
            continue;
        }
        ways[n] = Way { x: x as u16, column: column as u32, zero, y0: y0 as i16, y1: y1 as i16 };
        n += 1;
    }
    bands(p, px, is, c, &ways[..n], step, ROWS);
}
/// How one column of the sheet goes through the picture: from row `y0` to `y1`, and where `y` = 0 would be in it.
#[derive(Clone, Copy)]
struct Way {
    x: u16,
    column: u32,
    zero: i32,
    y0: i16,
    y1: i16,
}
fn bands(p: &mut Paper, px: &[u32], is: &[u8], c: &Cell, ways: &[Way], step: i32, rows: i32) {
    let wide = p.w;
    let top = ways.iter().map(|w| w.y0 as i32).min().unwrap_or(0);
    let foot = ways.iter().map(|w| w.y1 as i32).max().unwrap_or(0);
    for band in (top..foot).step_by(rows as usize) {
        for way in ways {
            let (y0, y1) = (band.max(way.y0 as i32), (band + rows).min(way.y1 as i32));
            if y0 >= y1 {
                continue;
            }
            let n = (y1 - y0) as usize;
            let (px, is) = (&px[way.column as usize..][..c.h], &is[way.column as usize..][..c.h]);
            let mut at = way.zero + y0 * step;
            let to = p.px[y0 as usize * wide + way.x as usize..].iter_mut().step_by(wide).take(n);
            if step == 65536 {
                let (v, part) = ((at >> 16) as usize, (at >> 13 & 7) as u32);
                for ((to, c), i) in to.zip(px[v..v + n + 1].windows(2)).zip(is[v..v + n + 1].windows(2)) {
                    lay(to, (c[0], c[1]), (i[0] as u32, i[1] as u32), part);
                }
                continue;
            }
            for to in to {
                let v = (at >> 16) as usize;
                lay(to, (px[v], px[v + 1]), (is[v] as u32, is[v + 1] as u32), (at >> 13 & 7) as u32);
                at += step;
            }
        }
    }
}
/// How high the body is, from the tail to the nose, of 1.
fn body(u: f32) -> f32 {
    if u > 0.15 {
        let t = (u - 0.15) / 0.85;
        root((1.0 - t * t).max(0.0)) * (1.0 - 0.10 * t)
    } else {
        let t = ((0.15 - u) / 1.15).min(1.0);
        1.0 - 0.80 * t * t * (3.0 - 2.0 * t)
    }
}
/// Draws one as it looks to the right. `is` is in 32 parts.
fn fish(px: &mut [u16], is: &mut [u16], c: &Cell, k: &Kind, haze: f32) {
    let l = c.long;
    let hazed = |rgb: u32| over(split(rgb), 0x2a86ac, haze);
    let (fins, tail) = (hazed(k.fins), hazed(k.tail_color));
    let mut put = |x: usize, y: usize, color: [f32; 3], much: f32| {
        let (i, much) = (y * c.w + x, (much * 32.0) as u32);
        let was = is[i] as u32;
        let all = much + was * (32 - much) / 32;
        if all > 0 && much > 0 {
            px[i] = mix(px[i], fine(color.map(|c| c.min(255.0)), x, y), (much * 32 / all).min(32));
            is[i] = all as u16;
        }
    };
    for x in 0..c.w {
        let u = (x as f32 + 0.5 - c.x) / l;
        if u >= 1.0 {
            continue;
        }
        let high = if u < -1.0 { 0.0 } else { body(u) * k.high };
        let stands = |from: f32, long: f32, tall: f32| {
            let back = (from - u) / long;
            if back <= 0.0 || back >= 1.0 || u < -0.86 { 0.0 } else { tall * sin(180.0 * root(back)).max(0.0) }
        };
        let (up, down) = (stands(0.50, 1.32, k.fin.0), stands(0.10, 0.92, k.fin.1));
        for y in 0..c.h {
            let v = (c.y - y as f32 - 0.5) / l;
            let inside = ((high - v.abs()) * l + 0.5).clamp(0.0, 1.0);
            if inside < 1.0 && u < -0.86 {
                let back = (-0.86 - u) / (0.14 + k.tail.1);
                let wide = 0.16 * k.high + (k.tail.0 - 0.16 * k.high) * back.min(1.0) * (1.4 - 0.4 * back.min(1.0));
                let end = 1.0 - k.tail.2 * (1.0 - (v.abs() / k.tail.0).min(1.0)) - 0.10 * (v / k.tail.0) * (v / k.tail.0);
                let edge = ((wide - v.abs()) * l).min((end - back) * k.tail.1 * l) + 0.5;
                let ray = 0.86 + 0.14 * sin(v / wide.max(0.05) * 900.0);
                put(x, y, tail.map(|c| c * ray), edge.clamp(0.0, 1.0) * 0.95);
            } else if inside < 1.0 {
                let stands = if v > 0.0 { up } else { down };
                let edge = (high + stands - v.abs()) * l + 0.5;
                let ray = 0.84 + 0.16 * sin((u + v * 0.5) * 2600.0);
                put(x, y, fins.map(|c| c * ray), if stands > 0.0 { edge.clamp(0.0, 1.0) * 0.88 } else { 0.0 });
            }
            if inside > 0.0 && high > 0.0 {
                let of = (v / high).clamp(-1.0, 1.0);
                // Light from above on a round body, and a gleam along the back.
                let shade = if of > 0.0 { 1.0 } else { 1.0 - 0.30 * of * of };
                let gleam = (1.0 - ((of - 0.52) * 5.0).abs()).max(0.0) * (1.0 - u.abs()).max(0.0) * 0.42;
                put(x, y, hazed((k.paint)(u, of)).map(|c| c * shade + (255.0 - c) * gleam), inside);
            }
        }
    }
    // The fin at its side and the eye lie within the body.
    let on = |u: f32, v: f32| (c.x + u * l, c.y - v * l);
    let join = |rgb: u32| { let c = hazed(rgb).map(|c| c as u32); c[0] << 16 | c[1] << 8 | c[2] };
    let p = &mut Paper { px, w: c.w, h: c.h };
    p.line(on(0.18, -0.10 * k.high), on(-0.12, -0.10 * k.high - 0.17), l * 0.15, join(k.fins));
    let ((ex, ey), r) = (on(0.66, 0.16 * k.high), l * 0.105);
    p.disc(ex, ey, r, join(0xfdfdf8));
    p.disc(ex + r * 0.12, ey, r * 0.66, INK);
    p.disc(ex + r * 0.05, ey - r * 0.30, (r * 0.24).max(0.8), WHITE);
}

#[cfg(test)]
mod tests {
    use super::*;

    const DT: f32 = 0.033;

    #[test]
    fn fish_gather_at_a_finger_and_race_for_a_crumb() {
        let mut t = Tank::NEW;
        let (w, h) = (500.0, 300.0);
        let mut hand = Hand::AWAY.step(Some((400.0, 150.0)), DT);
        for i in 0..150 {
            t.step(w, h, &hand, i as f32 * DT, DT);
            hand = hand.step(Some((400.0, 150.0)), DT);
        }
        assert!(t.crumbs.iter().all(|c| c.is_none()), "nobody ate the crumb");
        for f in &t.fish {
            assert!((f.x - 400.0).abs() < 110.0 && (f.y - 150.0).abs() < 110.0, "{} {}", f.x, f.y);
        }
    }

    #[test]
    fn a_bubble_bursts_when_tapped_and_another_comes() {
        let mut t = Tank::NEW;
        t.fill(400.0, 200.0);
        t.bubbles[4] = Bubble { x: 100.0, y: 100.0, r: 6.0, burst: -1.0 };
        t.tap(106.0, 104.0);
        assert!(t.bubbles[4].burst == 0.0 && t.crumbs[0].is_none());
        for _ in 0..12 {
            t.step(400.0, 200.0, &Hand::AWAY, 0.0, DT);
        }
        assert!(t.bubbles[4].burst < 0.0 && t.bubbles[4].y > 150.0);
    }

    #[test]
    fn it_is_drawn_whole_at_any_size() {
        for (w, h) in [(1, 1), (90, 60), (230, 170), (544, 300)] {
            let mut px = [0u16; 544 * 300];
            let mut t = Tank::NEW;
            t.step(w as f32, h as f32, &Hand::AWAY, 0.0, DT);
            t.fish[0].x = -20.0;
            t.fish[1].y = h as f32 + 30.0;
            Tank::bed(&mut Paper { px: &mut px[..w * h], w, h });
            let n = Shoal::room(w, h);
            let (mut a, mut b) = (vec![0; n], vec![0; n]);
            let mut shoal = Shoal { px: &mut a, is: &mut b };
            shoal.draw(w, h, &mut vec![0; Shoal::rough(w, h)]);
            let shoal = Shown { px: &a, is: &b };
            let mut strips = px;
            t.draw(&mut Paper { px: &mut px[..w * h], w, h }, 0, &shoal, 3.0);
            assert!(px[..w * h].iter().all(|&c| c != 0));
            // The same in strips, as two cores draw it, but for the rounding of a soft edge.
            for (i, rows) in strips[..w * h].chunks_mut(w * 40).enumerate() {
                let n = rows.len() / w;
                t.draw(&mut Paper { px: rows, w, h: n }, i * 40, &shoal, 3.0);
            }
            let far = |a: u16, b: u16| [(11, 31), (5, 63), (0, 31)].iter().any(|&(by, of)| ((a >> by & of) as i32 - (b >> by & of) as i32).abs() > 3);
            assert!(strips[..w * h].iter().zip(&px[..w * h]).all(|(&a, &b)| !far(a, b)));
        }
    }

    #[test]
    fn only_what_is_marked_changes_between_two_pictures() {
        let (w, h) = (1024, 600);
        let mut hand = Hand::AWAY;
        (hand.x, hand.y, hand.is_down) = (500.0, 300.0, true);
        let mut t = Tank::NEW;
        let mut bed = vec![0u16; w * h];
        Tank::bed(&mut Paper { px: &mut bed, w, h });
        let n = Shoal::room(w, h);
        let (mut a, mut b) = (vec![0; n], vec![0; n]);
        Shoal { px: &mut a, is: &mut b }.draw(w, h, &mut vec![0; Shoal::rough(w, h)]);
        let shoal = Shown { px: &a, is: &b };
        let (mut kept, mut last, mut most) = (bed.clone(), Marks::ALL, 0);
        for i in 0..240 {
            let s = i as f32 * DT;
            t.step(w as f32, h as f32, if i % 90 > 70 { &hand } else { &Hand::AWAY }, s, DT);
            if i % 50 == 20 {
                t.tap(200.0, 100.0);
                t.bubbles[i % BUBBLES].burst = 0.0;
            }
            let now = t.marks(s);
            let marks = now.with(last);
            last = now;
            let mut all = bed.clone();
            let mut seen = 0;
            for (k, rows) in kept.chunks_mut(w * STRIP).enumerate() {
                for (from, to) in marks.runs(k * STRIP, w) {
                    seen += (to - from) * STRIP;
                    for (row, bed) in rows.chunks_exact_mut(w).zip(bed[k * STRIP * w..].chunks_exact(w)) {
                        row[from..to].copy_from_slice(&bed[from..to]);
                    }
                }
                t.draw(&mut Paper { h: rows.len() / w, px: rows, w }, k * STRIP, &shoal, s);
                let rows = &mut all[k * STRIP * w..(k * STRIP * w + w * STRIP).min(w * h)];
                t.draw(&mut Paper { h: rows.len() / w, px: rows, w }, k * STRIP, &shoal, s);
            }
            most = if i > 0 { most.max(seen) } else { 0 };
            assert!(kept == all, "picture {i}");
        }
        println!("most {}%", most * 100 / (w * h));
        assert!(most < w * h);
    }
}
