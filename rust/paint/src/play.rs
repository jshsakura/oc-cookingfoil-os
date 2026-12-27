//! Pictures that answer a finger: a tank of fish, cells to draw, stars, bars, water, a vane, eyes, dice and a
//! coin. Each is told how much time went by and where the finger is, and nothing else moves it.

use crate::paper::Paper;
use crate::vinyl::{cos, root, sin};

const NIGHT: u32 = 0x12121c;
const WHITE: u32 = 0xffffff;
const INK: u32 = 0x16161a;
const BUTTER: u32 = 0xffc23d;
const ALERT: u32 = 0xd9534f;

/// The colours of the page it lies on.
#[derive(Clone, Copy)]
pub struct Look {
    pub card: u32,
    pub line: u32,
    pub pastels: [u32; 7],
}

/// The finger as a picture feels it: it comes softly, springs off, and what it stirred calms down slowly.
#[derive(Clone, Copy)]
pub struct Hand {
    pub x: f32,
    pub y: f32,
    /// 0 without a finger, 1 with one, and a little beyond either on the way.
    pub pull: f32,
    speed: f32,
    /// 1 while a finger is there, then less and less for some seconds.
    pub stir: f32,
    /// All of `stir` so far: what a finger speeds up has come this much further.
    pub turn: f32,
    /// Seconds since a finger came down.
    pub age: f32,
    pub is_down: bool,
    pub is_new: bool,
}
impl Hand {
    pub const AWAY: Hand = Hand { x: 0.0, y: 0.0, pull: 0.0, speed: 0.0, stir: 0.0, turn: 0.0, age: 99.0, is_down: false, is_new: false };

    pub fn step(self, finger: Option<(f32, f32)>, dt: f32) -> Hand {
        let is_down = finger.is_some();
        let is_new = is_down && !self.is_down;
        let (x, y) = finger.unwrap_or((self.x, self.y));
        // It jumps to where a finger comes down, and follows it from there.
        let near = if is_new { 1.0 } else { (dt * 18.0).min(1.0) };
        let (mut pull, mut speed) = (self.pull, self.speed);
        for _ in 0..4 {
            let h = dt / 4.0;
            speed += (170.0 * (is_down as u8 as f32 - pull) - 13.0 * speed) * h;
            pull += speed * h;
        }
        let stir = if is_down { (self.stir + dt * 5.0).min(1.0) } else { self.stir * (1.0 - (dt * 0.9).min(1.0)) };
        Hand {
            x: self.x + (x - self.x) * near,
            y: self.y + (y - self.y) * near,
            pull,
            speed,
            stir: if stir < 0.004 { 0.0 } else { stir },
            turn: (self.turn + stir * dt) % 3600.0,
            age: if is_new { 0.0 } else { (self.age + dt).min(99.0) },
            is_down,
            is_new,
        }
    }
}

/// Something between 0 and 1 that is always the same for the same n.
pub fn chance(n: u32) -> f32 {
    let mut v = n.wrapping_mul(2654435761) ^ 0x9e37_79b9;
    v ^= v >> 15;
    v = v.wrapping_mul(0x85eb_ca6b);
    ((v ^ v >> 13) & 0xffff) as f32 / 65536.0
}
/// 1 where `off` is 0 and nothing from 1 on, round at both ends.
fn hill(off: f32) -> f32 {
    let left = (1.0 - off * off).max(0.0);
    left * left
}

/// Four seconds in and four out. A finger opens it wide.
pub fn breath(p: &mut Paper, hand: &Hand, s: f32) {
    let (w, h) = (p.w as f32, p.h as f32);
    p.fill(0x182430);
    let open = 0.5 - 0.5 * cos(s * 45.0);
    let open = open + (1.15 - open) * hand.pull.clamp(0.0, 1.2);
    let most = w.min(h) / 2.0 - 8.0;
    let r = most * (0.3 + 0.18 * open);
    for i in 0..6 {
        let a = i as f32 * 60.0 + s * 8.0 + hand.turn * 60.0;
        let out = most * 0.44 * open;
        p.veil(w / 2.0 + out * sin(a), h / 2.0 - out * cos(a), r, if i % 2 == 0 { 0x9fd3c7 } else { 0xb9c8f0 }, 0.36);
    }
    p.veil(w / 2.0, h / 2.0, most * (0.16 + 0.05 * hand.pull), 0xf6f4ef, 0.8);
}

pub const LIFE_ROWS: usize = 42;
const LIFE_CELL: i32 = 12;
const LIFE_STEP: f32 = 0.18;
/// How long what a finger drew stays before it starts to live.
const LIFE_REST: f32 = 0.7;
const LIFE_LONGEST: u16 = 260;
pub struct Life {
    pub rows: [u128; LIFE_ROWS],
    age: u16,
    wait: f32,
    last: (i32, i32),
}
impl Life {
    pub const NEW: Life = Life { rows: [0; LIFE_ROWS], age: u16::MAX, wait: 0.0, last: (0, 0) };

    fn sow(&mut self, seed: u32, inside: u128) {
        let mut seed = seed | 1;
        let mut bits = || {
            (0..4).fold(0u128, |all, _| {
                seed ^= seed << 13;
                seed ^= seed >> 17;
                seed ^= seed << 5;
                all << 32 | seed as u128
            })
        };
        self.rows = core::array::from_fn(|_| bits() & bits() & inside);
        self.age = 0;
    }

    /// Conway's: a cell lives on with two or three neighbours and is born with three.
    pub fn grow(&mut self, across: usize, down: usize) {
        let was = self.rows;
        for y in 0..down {
            let mut next = 0u128;
            for x in 0..across {
                let near = |dy: usize| {
                    let row = was[(y + dy + down - 1) % down];
                    [(x + across - 1) % across, x, (x + 1) % across].iter().map(|&x| (row >> x & 1) as u32).sum::<u32>()
                };
                let is_on = was[y] >> x & 1 == 1;
                let n = near(0) + near(1) + near(2) - is_on as u32;
                if n == 3 || (n == 2 && is_on) {
                    next |= 1 << x;
                }
            }
            self.rows[y] = next;
        }
        self.age = if self.rows[..down] == was[..down] { u16::MAX } else { self.age.saturating_add(1) };
    }

    /// Every cell on the way from where the finger was.
    fn draw(&mut self, to: (i32, i32), is_new: bool, across: i32, down: i32) {
        let from = if is_new { to } else { self.last };
        let steps = (to.0 - from.0).abs().max((to.1 - from.1).abs()).max(1);
        for i in 0..=steps {
            let (x, y) = (from.0 + (to.0 - from.0) * i / steps, from.1 + (to.1 - from.1) * i / steps);
            if (0..across).contains(&x) && (0..down).contains(&y) {
                self.rows[y as usize] |= 1 << x;
            }
        }
        self.last = to;
        self.age = 0;
        self.wait = -LIFE_REST;
    }
}
/// `finger` is where it really is, for a line must not lag behind.
pub fn life(p: &mut Paper, l: &mut Life, look: &Look, hand: &Hand, finger: Option<(f32, f32)>, seed: u32, dt: f32) {
    let (w, h) = (p.w as i32, p.h as i32);
    let (across, down) = ((w / LIFE_CELL).clamp(1, 128), (h / LIFE_CELL).clamp(1, LIFE_ROWS as i32));
    let (left, top) = ((w - across * LIFE_CELL) / 2, (h - down * LIFE_CELL) / 2);
    let inside = if across == 128 { u128::MAX } else { (1 << across) - 1 };
    if let Some((x, y)) = finger {
        l.draw(((x as i32 - left).div_euclid(LIFE_CELL), (y as i32 - top).div_euclid(LIFE_CELL)), hand.is_new, across, down);
    } else if l.age > LIFE_LONGEST {
        l.sow(seed, inside);
    } else {
        l.wait += dt;
        if l.wait >= LIFE_STEP {
            l.wait = 0.0;
            l.grow(across as usize, down as usize);
        }
    }
    p.fill(NIGHT);
    for (y, row) in l.rows[..down as usize].iter().enumerate() {
        let mut left_on = row & inside;
        while left_on != 0 {
            let x = left_on.trailing_zeros() as usize;
            left_on &= left_on - 1;
            let color = look.pastels[(x / 6 + y / 4) % look.pastels.len()];
            p.block(left + x as i32 * LIFE_CELL + 1, top + y as i32 * LIFE_CELL + 1, LIFE_CELL - 2, LIFE_CELL - 2, color);
        }
    }
}

/// They come out of the finger, faster and longer.
pub fn stars(p: &mut Paper, hand: &Hand, s: f32) {
    let (w, h) = (p.w as f32, p.h as f32);
    p.fill(NIGHT);
    let pull = hand.pull.clamp(0.0, 1.0);
    let (mx, my) = (w / 2.0 + (hand.x - w / 2.0) * pull, h / 2.0 + (hand.y - h / 2.0) * pull);
    for i in 0..80 {
        let a = chance(i) * 360.0;
        let t = (chance(i + 500) + s * 0.16 + hand.turn * 0.6) % 1.0;
        let far = t * t * (w + h) * (0.5 + 0.3 * pull);
        let (x, y) = (mx + far * sin(a), my - far * cos(a));
        let long = far * (0.07 + 0.2 * hand.stir);
        let color = if i % 9 == 0 { BUTTER } else if i % 7 == 0 { 0xb9c8f0 } else { 0xe8e8f4 };
        p.line((x, y), (x - long * sin(a), y + long * cos(a)), 1.0 + 2.6 * t, color);
    }
}

/// They follow a finger wherever it is, wander when there is none, and squeeze shut when poked.
pub fn eyes(p: &mut Paper, hand: &Hand, finger: Option<(f32, f32)>, s: f32) {
    const SQUEEZE: f32 = 0.24;
    let (w, h) = (p.w as f32, p.h as f32);
    p.fill(0x9fd3c7);
    let r = (h / 2.0 - 10.0).min(w / 4.0 - 8.0).max(4.0);
    let step = (s / 1.7) as u32;
    let (tx, ty) = finger.unwrap_or((w * (chance(step) * 1.6 - 0.3), h * (chance(step + 99) * 1.6 - 0.3)));
    let is_shut = finger.is_none() && s % 3.9 < 0.13;
    for side in [-1.0, 1.0] {
        let (x, y) = (w / 2.0 + side * (r + 5.0), h / 2.0);
        if hand.age < SQUEEZE {
            // > <
            let tip = x - side * r * 0.42;
            for up in [-1.0, 1.0] {
                p.line((x + side * r * 0.5, y + up * r * 0.5), (tip, y), 8.0, INK);
            }
            continue;
        }
        if is_shut {
            p.line((x - r * 0.8, y), (x + r * 0.8, y), 7.0, INK);
            continue;
        }
        p.disc(x, y, r, WHITE);
        let (dx, dy) = (tx - x, ty - y);
        let far = root(dx * dx + dy * dy).max(1.0);
        let out = (r * 0.46).min(far);
        let (px, py) = (x + dx / far * out, y + dy / far * out);
        p.disc(px, py, r * (0.42 + 0.09 * hand.pull.clamp(0.0, 1.2)), INK);
        p.disc(px - r * 0.14, py - r * 0.16, r * 0.12, WHITE);
    }
}

const FISH: usize = 7;
const BUBBLES: usize = 12;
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
        let size = h.min(w * 0.8);
        for (i, f) in (0..).zip(&mut self.fish) {
            *f = Swimmer { x: w * chance(i + 21), y: h * (0.15 + 0.65 * chance(i + 31)), size: size * (0.045 + 0.045 * chance(i + 11)), ..*f };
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
                let leg = (s * 0.17 + chance(i)) as u32 * 31 + i;
                ((w * (0.08 + 0.84 * chance(leg)), h * (0.12 + 0.68 * chance(leg + 77))), 34.0 + 30.0 * chance(i + 5))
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

    pub fn draw(&self, p: &mut Paper, look: &Look, s: f32) {
        let (w, h) = (self.w, self.h);
        p.fade(0x2f86a8, 0x0f2f48);
        for i in 0..(w / 60.0) as u32 {
            let x = 24.0 + i as f32 * 60.0 + 20.0 * chance(i);
            let bend = 9.0 * sin(s * 60.0 + i as f32 * 70.0);
            p.line((x, h), (x + bend, h - h * (0.14 + 0.2 * chance(i + 3))), 9.0, if i % 2 == 0 { 0x3f9c7a } else { 0x5fb98c });
        }
        for b in &self.bubbles {
            if b.burst >= 0.0 {
                p.ring((b.x, b.y), b.r + 60.0 * b.burst, 3.0 * (1.0 - b.burst / POP).max(0.2), 1.0, 0xdff2fa);
                continue;
            }
            p.veil(b.x, b.y, b.r, 0xdff2fa, 0.4);
            p.disc(b.x - b.r * 0.3, b.y - b.r * 0.3, b.r * 0.22, WHITE);
        }
        for (x, y) in self.crumbs.iter().flatten() {
            p.disc(*x, *y, 4.0, BUTTER);
        }
        for (i, f) in self.fish.iter().enumerate() {
            let size = f.size * (1.0 + 0.35 * f.fed);
            let way = if f.way.abs() < 0.3 { if f.way < 0.0 { -0.3 } else { 0.3 } } else { f.way };
            let (x, y) = (f.x, f.y + 4.0 * sin(s * 80.0 + i as f32 * 90.0));
            let color = look.pastels[(i * 2 + 1) % look.pastels.len()];
            let hurry = (f.vx.abs() + f.vy.abs()).min(240.0) / 240.0;
            let flap = size * (0.4 + 0.3 * hurry) * sin(s * 620.0 + i as f32 * 40.0);
            for up in [-1.0, 1.0] {
                p.line((x - way * size, y), (x - way * size * 2.6, y + up * size * 0.8 + flap), size * 0.55, color);
            }
            p.line((x - way * size * 0.9, y), (x + way * size * 0.9, y), size * 1.7, color);
            p.line((x - way * size * 0.2, y - size * 0.4), (x - way * size * 0.2, y + size * 0.4), size * 0.4, WHITE);
            p.disc(x + way * size * 1.05, y - size * 0.2, size * 0.2, INK);
        }
    }
}

/// They jump while a song plays and only breathe while none does; near a finger they reach up to it.
pub fn bars(p: &mut Paper, look: &Look, hand: &Hand, s: f32, is_loud: bool) {
    let (w, h) = (p.w as f32, p.h as f32);
    p.fill(look.card);
    let n = ((w / 24.0) as usize).max(1);
    let step = (w - 28.0) / n as f32;
    let foot = h - 16.0 - step * 0.3;
    let room = (h - 46.0).max(1.0);
    for i in 0..n {
        let f = i as f32;
        let x = 14.0 + (f + 0.5) * step;
        let own = (0.5 + 0.28 * sin(s * 410.0 + f * 67.0) + 0.22 * sin(s * 733.0 + f * 131.0)) * if is_loud { 1.0 } else { 0.22 } + 0.06;
        let v = own + ((foot - hand.y) / room - own) * hill((x - hand.x) / 150.0) * hand.pull;
        p.line((x, foot - room * v.clamp(0.02, 1.0)), (x, foot), step * 0.6, look.pastels[i % look.pastels.len()]);
    }
}

/// `fast` is the wind in km/h. A finger gives it a push that takes some seconds to die down.
pub fn wind(p: &mut Paper, look: &Look, hand: &Hand, s: f32, fast: f32) {
    let (w, h) = (p.w as f32, p.h as f32);
    p.fill(look.card);
    let head = if h > 170.0 { 58.0 } else { 0.0 };
    let r = ((h - head) * 0.44).min(w * 0.42);
    let (x, y) = (if h > 170.0 { w / 2.0 } else { w - r - 12.0 }, r + 10.0);
    p.line((x, y), (x, h - head - 6.0), 6.0, look.line);
    let turned = (s * (20.0 + fast * 14.0) + hand.turn * 700.0) % 360.0;
    for i in 0..3 {
        let a = turned + i as f32 * 120.0;
        p.line((x + 6.0 * sin(a), y - 6.0 * cos(a)), (x + r * sin(a), y - r * cos(a)), 9.0, 0xb9c8f0);
    }
    p.disc(x, y, 9.0, BUTTER);
}

/// Water as high as `full`, 0 to 1. It rises to a finger, falls back and sloshes.
pub fn water(p: &mut Paper, look: &Look, hand: &Hand, s: f32, full: f32) {
    let h = p.h as f32;
    p.fill(look.card);
    let wild = 1.0 + 2.6 * hand.stir;
    for (color, by, up) in [(0x35607f, 40.0, 9.0), (0x4f93bd, -62.0, 0.0)] {
        for x in 0..p.w as i32 {
            let f = x as f32;
            let wave = 6.0 * sin(f * 1.7 + s * by + hand.turn * by * 4.0) + 3.0 * sin(f * 3.1 - s * by);
            let top = h * (1.0 - full * 0.92) - up + wave * wild - 42.0 * hand.pull * hill((f - hand.x) / 90.0);
            p.block(x, top.max(0.0) as i32, 1, h as i32, color);
        }
    }
}

/// From 0 at `from` to 1 at `to`, soft at both ends.
fn ease(t: f32, from: f32, to: f32) -> f32 {
    let t = ((t - from) / (to - from)).clamp(0.0, 1.0);
    t * t * (3.0 - 2.0 * t)
}
/// How large something thrown is on its way: small in the air, as it was where it lies.
fn thrown(t: f32) -> f32 {
    1.0 - 0.4 * ease(t, 0.0, 0.18) * (1.0 - ease(t, 0.62, 0.95))
}

/// A die that shows `n`, `t` of the way through its throw: 1 is where it lies.
pub fn dice(p: &mut Paper, look: &Look, n: u32, t: f32) {
    let (w, h) = (p.w as f32, p.h as f32);
    p.fill(look.card);
    let left = 1.0 - t;
    let side = (w.min(h) - 28.0) * thrown(t);
    let n = if t < 0.7 { (chance((t * 14.0) as u32 * 7 + n) * 6.0) as u32 + 1 } else { n };
    let turned = left * left * 620.0;
    // Three jumps, each lower than the one before.
    let jump = sin(t * 540.0).abs() * left * (h - side).max(0.0) * 0.9;
    let (x, y) = (w / 2.0, h / 2.0 + (h - 28.0 - side) / 2.0 * (1.0 - ease(t, 0.62, 0.95)) - jump);
    if t < 1.0 {
        p.oval(x, h - 12.0, side * 0.5, 7.0, 0x000000, 0.22);
    }
    p.tile(x, y, side, side, side / 5.0, turned, WHITE);
    let spots: &[(f32, f32)] = match n {
        1 => &[(0.0, 0.0)],
        2 => &[(-1.0, -1.0), (1.0, 1.0)],
        3 => &[(-1.0, -1.0), (0.0, 0.0), (1.0, 1.0)],
        4 => &[(-1.0, -1.0), (1.0, 1.0), (1.0, -1.0), (-1.0, 1.0)],
        5 => &[(-1.0, -1.0), (1.0, 1.0), (1.0, -1.0), (-1.0, 1.0), (0.0, 0.0)],
        _ => &[(-1.0, -1.0), (1.0, 1.0), (1.0, -1.0), (-1.0, 1.0), (-1.0, 0.0), (1.0, 0.0)],
    };
    let (c, sn, out) = (cos(turned), sin(turned), side * 0.27);
    for &(dx, dy) in spots {
        p.disc(x + (dx * c - dy * sn) * out, y + (dx * sn + dy * c) * out, side * if n == 1 { 0.13 } else { 0.095 }, if n == 1 { ALERT } else { INK });
    }
}

/// A coin that lands on its head or its tail.
pub fn coin(p: &mut Paper, look: &Look, is_head: bool, t: f32) {
    let (w, h) = (p.w as f32, p.h as f32);
    p.fill(look.card);
    let r = (w.min(h) - 24.0) / 2.0 * thrown(t);
    let left = 1.0 - t;
    let flat = cos(left * left * 1440.0);
    let y = h / 2.0 - sin(t * 180.0) * (h / 2.0 - r).max(0.0) * 0.8;
    if t < 1.0 {
        p.oval(w / 2.0, h - 12.0, r * 0.7, 6.0, 0x000000, 0.22);
    }
    let (rim, face) = if (flat >= 0.0) == is_head { (0xe0a21f, BUTTER) } else { (0x9a99a1, 0xd8d8de) };
    let tall = (r * flat.abs()).max(3.0);
    p.oval(w / 2.0, y + (r - tall) * 0.12, r, tall, shade(rim), 1.0);
    p.oval(w / 2.0, y, r, tall, rim, 1.0);
    let inner = r - 7.0;
    p.oval(w / 2.0, y, inner, (inner * flat.abs()).max(1.0), face, 1.0);
}
fn shade(rgb: u32) -> u32 {
    (rgb >> 1) & 0x7f7f7f
}

#[cfg(test)]
mod tests {
    use super::*;

    const LOOK: Look = Look { card: 0x232328, line: 0x34343a, pastels: [0xb9c8f0, 0xffc23d, 0x9fd3c7, 0xf4b6c2, 0xcdbdf2, 0xd6e9a8, 0xf6c9a0] };
    const DT: f32 = 0.033;

    fn held(x: f32, y: f32, frames: usize) -> Hand {
        (0..frames).fold(Hand::AWAY, |h, _| h.step(Some((x, y)), DT))
    }

    #[test]
    fn a_hand_comes_springs_off_and_calms_down() {
        let h = held(50.0, 20.0, 40);
        assert!((h.pull - 1.0).abs() < 0.05 && h.stir == 1.0 && (h.x, h.y) == (50.0, 20.0));
        let (mut h, mut least) = (h, 1.0f32);
        for _ in 0..30 {
            h = h.step(None, DT);
            least = least.min(h.pull);
        }
        assert!(least < -0.02 && h.stir > 0.2, "{least} {}", h.stir);
        for _ in 0..300 {
            h = h.step(None, DT);
        }
        assert!(h.pull.abs() < 0.001 && h.stir == 0.0);
    }

    #[test]
    fn a_long_pause_does_not_throw_the_hand_away() {
        let h = held(9.0, 9.0, 3).step(None, 0.1).step(Some((5.0, 5.0)), 0.1);
        assert!(h.pull.abs() < 3.0 && h.is_new && h.age == 0.0);
    }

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
    fn a_finger_draws_an_unbroken_line_of_cells_that_waits() {
        let mut px = vec![0; 240 * 120];
        let mut l = Life::NEW;
        l.age = 0;
        let mut p = Paper { px: &mut px, w: 240, h: 120 };
        let mut hand = Hand::AWAY;
        for at in [(6.0, 6.0), (125.0, 6.0)] {
            hand = hand.step(Some(at), DT);
            life(&mut p, &mut l, &LOOK, &hand, Some(at), 1, DT);
        }
        assert_eq!(l.rows[0], (1 << 11) - 1);
        life(&mut p, &mut l, &LOOK, &hand.step(None, DT), None, 1, DT);
        assert_eq!(l.rows[0], (1 << 11) - 1);
        // Off the sheet it draws nothing and breaks nothing.
        life(&mut p, &mut l, &LOOK, &hand, Some((-900.0, 9000.0)), 1, DT);
    }

    #[test]
    fn three_in_a_row_blink() {
        let mut l = Life::NEW;
        l.age = 0;
        l.rows[5] = 0b111 << 4;
        l.grow(20, 10);
        assert_eq!((l.rows[4], l.rows[5], l.rows[6]), (1 << 5, 1 << 5, 1 << 5));
        l.grow(20, 10);
        assert_eq!((l.rows[4], l.rows[5], l.rows[6]), (0, 0b111 << 4, 0));
    }

    #[test]
    fn every_picture_fills_a_sheet_of_any_size() {
        let hand = held(-30.0, 500.0, 6);
        for (w, h) in [(154, 111), (111, 480), (984, 480), (40, 40)] {
            for which in 0..11 {
                let mut px = vec![0x0821; w * h];
                let mut p = Paper { px: &mut px, w, h };
                all(&mut p, which, &hand, 3.3, 0.4);
                assert!(!px[..w].contains(&0x0821), "{which} at {w}x{h}");
            }
        }
    }

    fn all(p: &mut Paper, which: usize, hand: &Hand, s: f32, t: f32) {
        let at = Some((hand.x, hand.y)).filter(|_| hand.is_down);
        match which {
            0 => breath(p, hand, s),
            1 => {
                let mut l = Life::NEW;
                life(p, &mut l, &LOOK, &Hand::AWAY, None, 77, DT);
                life(p, &mut l, &LOOK, hand, at, 77, DT);
            }
            2 => stars(p, hand, s),
            3 => eyes(p, hand, at, s),
            4 => {
                let mut tank = Tank::NEW;
                (0..60).for_each(|i| tank.step(p.w as f32, p.h as f32, hand, s + i as f32 * DT, DT));
                tank.draw(p, &LOOK, s);
            }
            5 => bars(p, &LOOK, hand, s, true),
            6 => wind(p, &LOOK, hand, s, 12.0),
            7 => water(p, &LOOK, hand, s, 0.55),
            8 => dice(p, &LOOK, 5, t),
            9 => dice(p, &LOOK, 5, 1.0),
            _ => coin(p, &LOOK, true, t),
        }
    }

    /// PAPER=<folder> cargo test: every picture, above without a finger and below with one.
    #[test]
    fn pictures_to_look_at() {
        let Ok(to) = std::env::var("PAPER") else { return };
        const W: usize = 230;
        const H: usize = 170;
        let mut whole = vec![0u16; 6 * W * 4 * H];
        for which in 0..12 {
            for row in 0..2 {
                let hand = if row == 0 { Hand::AWAY } else { held(160.0, 60.0, 12) };
                let mut px = vec![0; W * H];
                let mut p = Paper { px: &mut px, w: W, h: H };
                let t = if which == 11 { 1.0 } else if row == 0 { 0.3 } else { 0.55 };
                all(&mut p, which, &hand, 3.3, t);
                p.round(28.0, 0);
                for y in 0..H {
                    let at = ((which / 6 * 2 + row) * H + y) * 6 * W + which % 6 * W;
                    whole[at..at + W].copy_from_slice(&px[y * W..(y + 1) * W]);
                }
            }
        }
        let mut file = format!("P6 {} {} 255\n", 6 * W, 4 * H).into_bytes();
        whole.iter().for_each(|c| file.extend([(c >> 11 << 3) as u8, (c >> 5 << 2) as u8, (c << 3) as u8]));
        std::fs::write(format!("{to}/play.ppm"), file).unwrap();
    }
}
