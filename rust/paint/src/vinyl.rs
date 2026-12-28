//! The picture of a record player, pixel by pixel, after the one in Solo (oc-solo-music, turntable.dart): the body,
//! a glass platter, the record with the light swaying on it, its label, the arm, and on the body a dial, a lamp and
//! a slider for the speed. Only arithmetic; deck.rs moves it.
//!
//! The grooves are circles, so a turning record looks the same but for its label and a few glints. One frame
//! is a copy of what stands still, the record looked up from two maps of bytes, and what turns laid over it.

/// The design it is measured in.
pub const ACROSS: f32 = 350.0;
pub const DOWN: f32 = 342.0;
const DISC: (f32, f32) = (171.0, 171.0);
const HALF: f32 = 147.0;
pub const PIVOT: (f32, f32) = (318.0, 32.0);
/// The most a picture takes, in pixels.
pub const WIDEST: usize = 402;
pub const HIGHEST: usize = 394;
pub const PIXELS: usize = WIDEST * HIGHEST;
/// A map of the record, and the arm by itself.
pub const ROUND: usize = 338 * 338;
pub const ARM: usize = 98 * 284;
/// The side of the cover it is given.
pub const COVER: usize = 116;
/// The angles of the arm: at rest, on the outermost groove, how far it goes in, and where it ends.
pub const REST: f32 = 0.0;
pub const START: f32 = 7.5;
pub const SPAN: f32 = 23.0;
pub const INMOST: f32 = 32.0;
/// From what it turns about to the needle.
pub const REACH: f32 = 207.0;
const LABEL: f32 = 50.0;
const PAPER: u32 = 0xf6f4ef;
const BUTTER: u32 = 0xffc23d;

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

/// The same way within one turn, from 0 to 360.
fn round_turn(degrees: f32) -> f32 {
    let left = degrees % 360.0;
    if left < 0.0 { left + 360.0 } else { left }
}
fn soft(v: f32) -> f32 {
    let v = v.clamp(0.0, 1.0);
    v * v * (3.0 - 2.0 * v)
}
/// How far a point is outside a box with round corners; less than nothing inside.
fn outside(x: f32, y: f32, half_w: f32, half_h: f32, corner: f32) -> f32 {
    let (qx, qy) = (x.abs() - half_w + corner, y.abs() - half_h + corner);
    root(qx.max(0.0) * qx.max(0.0) + qy.max(0.0) * qy.max(0.0)) + qx.max(qy).min(0.0) - corner
}

/// Where everything is, in pixels.
#[derive(Clone, Copy, PartialEq)]
pub struct Plan {
    pub w: usize,
    pub h: usize,
    /// How large a unit of the design is, and where the design begins.
    pub unit: f32,
    left: f32,
    top: f32,
    /// The middle of the record.
    pub x: f32,
    pub y: f32,
    /// What the arm turns about.
    pub px: f32,
    pub py: f32,
}
impl Plan {
    /// The body fills the box; what is on it is as large as fits.
    pub fn new(w: usize, h: usize) -> Plan {
        let (w, h) = (w.min(WIDEST), h.min(HIGHEST));
        let unit = (w as f32 / ACROSS).min(h as f32 / DOWN);
        let (left, top) = ((w as f32 - unit * ACROSS) / 2.0, (h as f32 - unit * DOWN) / 2.0);
        Plan { w, h, unit, left, top, x: left + DISC.0 * unit, y: top + DISC.1 * unit, px: left + PIVOT.0 * unit, py: top + PIVOT.1 * unit }
    }
    /// A place of the design, in pixels, and back.
    pub fn at(&self, x: f32, y: f32) -> (f32, f32) {
        (self.left + x * self.unit, self.top + y * self.unit)
    }
    pub fn back(&self, x: f32, y: f32) -> (f32, f32) {
        ((x - self.left) / self.unit, (y - self.top) / self.unit)
    }
    /// The side of the maps of the record.
    pub fn disc(&self) -> usize {
        ((2.0 * HALF * self.unit) as usize).min(338)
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

/// As many rows as can come of one picture where the dots of the glass are not square.
pub const TALLEST: usize = HIGHEST + HIGHEST / 16;
/// The same picture `tall` rows high, each between the two that are nearest: on a glass whose dots are wider than
/// high (or the other way) that is what makes a round record round.
pub fn stretch(from: &[u16], w: usize, h: usize, to: &mut [u16], tall: usize) {
    const APART: u32 = 0x07e0_f81f;
    let spread = |c: u16| (c as u32 | (c as u32) << 16) & APART;
    if w == 0 || h == 0 {
        return;
    }
    for (y, line) in to.chunks_exact_mut(w).take(tall).enumerate() {
        // In 32nds of a row, from the middle of one to the middle of another.
        let at = ((((2 * y + 1) * h * 16 + tall / 2) / tall).max(16) - 16).min((h - 1) * 32);
        let (row, part) = (at / 32, (at % 32) as u32);
        let a = &from[row * w..][..w];
        if part == 0 {
            line.copy_from_slice(a);
            continue;
        }
        let b = &from[(row + 1) * w..][..w];
        for ((c, &a), &b) in line.iter_mut().zip(a).zip(b) {
            let both = (spread(a) * (32 - part) + spread(b) * part) >> 5 & APART;
            *c = (both | both >> 16) as u16;
        }
    }
}

/// What never moves: the body on `ground`, the glass platter and the pin in its middle.
pub fn bed(p: &Plan, ground: u32, out: &mut [u16]) {
    let u = p.unit;
    let (half_w, half_h) = (p.w as f32 / 2.0, p.h as f32 / 2.0);
    let r0 = HALF + 8.0;
    for (i, to) in out.iter_mut().take(p.w * p.h).enumerate() {
        let (ix, iy) = (i % p.w, i / p.w);
        let (fx, fy) = (ix as f32 + 0.5, iy as f32 + 0.5);
        let out_by = outside(fx - half_w, fy - half_h, half_w, half_h, 22.0 * u);
        if out_by >= 0.5 {
            *to = plain(ground);
            continue;
        }
        let slant = (fx / p.w as f32 + fy / p.h as f32) / 2.0;
        let mut c = over(split(0x2e2e34), 0x26262b, slant);
        c = over(c, 0x3a3a41, (1.5 + out_by).clamp(0.0, 1.0));
        let (dx, dy) = ((fx - p.x) / u, (fy - p.y) / u);
        let r = root(dx * dx + dy * dy);
        let line = |at: f32, wide: f32| ((wide / 2.0 - (r - at).abs()) * u + 0.5).clamp(0.0, 1.0) * (wide * u).min(1.0);
        let within = |r1: f32| ((r1 - r) * u + 0.5).clamp(0.0, 1.0);
        let low = root(dx * dx + (dy - 6.0) * (dy - 6.0));
        c = over(c, 0, 0.25 * soft((r0 + 13.0 - low) / 26.0));
        let inside = within(r0);
        if inside > 0.0 {
            let t = (dx + dy + 2.0 * r0) / (4.0 * r0);
            let glass = if t < 0.5 { over(c, 0xffffff, 0.22 - 0.3 * t) } else { over(c, 0xe4eef3, 0.07 + 0.16 * (t - 0.5)) };
            c = core::array::from_fn(|k| c[k] + (glass[k] - c[k]) * inside);
        }
        c = over(c, 0xffffff, 0.6 * line(r0 - 0.75, 1.5));
        c = over(c, 0x7fa3b8, 0.33 * line(r0 - 4.0, 1.5));
        // The light on the rim lies at the upper left.
        let round = round_turn(angle(dx, dy));
        c = over(c, 0xffffff, 0.8 * line(r0 - 2.0, 2.5) * soft((38.8 - (round - 232.2).abs()) / 3.0));
        for k in 0..4 {
            c = over(c, 0xffffff, 0.063 * line(r0 - 30.0 - 26.0 * k as f32, 1.0));
        }
        c = over(c, 0x2a2a30, 0.2 * within(20.0));
        c = over(c, 0xffffff, 0.27 * line(20.0, 1.0));
        let under = root(dx * dx + (dy - 2.0) * (dy - 2.0));
        c = over(c, 0, 0.4 * ((7.0 - under) * u + 0.5).clamp(0.0, 1.0));
        let shine = root((dx + 2.3) * (dx + 2.3) + (dy + 2.6) * (dy + 2.6)) / 6.5;
        let pin = over(split(0xf4f5f7), 0x9ea1a8, shine.min(1.0));
        let on = within(6.5);
        c = core::array::from_fn(|k| c[k] + (pin[k] - c[k]) * on);
        // Where it is only the ground it is the very colour of the plate around it.
        if out_by > -0.5 {
            c = over(c, ground, out_by + 0.5);
        }
        *to = fine(c, ix, iy);
    }
}

/// The same with the shadow of a record that lies on it.
pub fn shaded(p: &Plan, bed: &[u16], out: &mut [u16]) {
    let u = p.unit;
    for (i, (to, &from)) in out.iter_mut().zip(bed).take(p.w * p.h).enumerate() {
        let (dx, dy) = (((i % p.w) as f32 + 0.5 - p.x) / u, ((i / p.w) as f32 + 0.5 - p.y) / u - 9.0);
        let much = 0.21 * soft((HALF + 21.0 - root(dx * dx + dy * dy)) / 42.0);
        *to = mix(from, 0, (much * 32.0 + 0.5) as u32);
    }
}

/// Which way a pixel lies from the middle, or that no light falls there.
const DULL: u8 = 255;
/// The record as two maps, `disc` pixels square: how light it is in quarters of a step, and which way it lies.
pub fn record(p: &Plan, light: &mut [u8], way: &mut [u8]) {
    let (side, u) = (p.disc(), p.unit);
    let half = side as f32 / 2.0;
    for (i, (light, way)) in light.iter_mut().zip(way).take(side * side).enumerate() {
        let (dx, dy) = (((i % side) as f32 + 0.5 - half) / u, ((i / side) as f32 + 0.5 - half) / u);
        let r = root(dx * dx + dy * dy);
        let line = |at: f32, wide: f32| ((wide / 2.0 - (r - at).abs()) * u + 0.5).clamp(0.0, 1.0) * (wide * u).min(1.0);
        let mut c = 17.0;
        let mut lay = |to: f32, much: f32| c += (to - c) * much;
        lay(255.0, 0.078 * line(HALF - 1.0, 2.0));
        let grooves = HALF - 8.0 - r;
        if grooves > -0.6 && r > LABEL + 12.0 {
            let n = (grooves / 1.7 + 0.5) as i32;
            lay(255.0, line(HALF - 8.0 - n as f32 * 1.7, 0.6) * if n % 2 == 0 { 0.055 } else { 0.028 });
        }
        for inset in [30.0, 52.0, 71.0] {
            lay(12.0, line(HALF - inset, 2.4));
        }
        lay(14.0, line(LABEL + 9.0, 8.0));
        *light = (c * 4.0) as u8;
        *way = if (50.0..HALF - 4.0).contains(&r) { (round_turn(angle(dx, dy)) * (254.0 / 360.0)) as u8 } else { DULL };
    }
}

/// How the light falls on it now, by the way a pixel lies: turned by `sway` degrees, `much` of its most.
fn light_now(sway: f32, much: f32) -> [u8; 256] {
    let mut all = [0; 256];
    for (i, to) in all.iter_mut().enumerate().take(254) {
        let at = (round_turn(i as f32 * (360.0 / 254.0) + 135.0 - sway)) / 360.0;
        let at = if at >= 0.5 { at - 0.5 } else { at };
        let v: f32 = if at < 0.07 { at / 0.07 } else { 1.0 - (at - 0.07) / 0.09 };
        let v = v.max(0.0);
        *to = (v * much * 0.102 * 235.0 * 4.0) as u8;
    }
    all
}

/// What a lightness is on the glass, its steps hidden in a fine pattern.
#[derive(Clone, Copy)]
pub struct Tones([[u16; 256]; 16]);
impl Tones {
    pub const NEW: Tones = Tones([[0; 256]; 16]);
    pub fn set(&mut self) {
        for (at, row) in self.0.iter_mut().enumerate() {
            for (v, to) in row.iter_mut().enumerate() {
                let v = v as f32 / 4.0;
                *to = fine([v, v, v + 2.0], at % 4, at / 4);
            }
        }
    }
}

/// The arm by itself, hanging straight down, colours as far as they cover: laid over the record at any angle.
pub struct Arm<'a> {
    pub pixels: &'a mut [u32],
}
/// The part of the design it takes, counted from what it turns about.
const HANGS: (f32, f32, f32, f32) = (-42.0, -12.0, 84.0, 244.0);
fn arm_size(p: &Plan) -> (usize, usize) {
    (((HANGS.2 * p.unit) as usize).min(98), ((HANGS.3 * p.unit) as usize).min(284))
}
impl Arm<'_> {
    fn lay(&mut self, p: &Plan, area: (f32, f32, f32, f32), f: impl Fn(f32, f32) -> (u32, f32)) {
        let (w, h) = arm_size(p);
        let to = |v: f32, from: f32, most: usize| (((v - from) * p.unit).max(0.0) as usize).min(most);
        let (x0, x1) = (to(area.0, HANGS.0, w), to(area.2 + 1.0, HANGS.0, w));
        let (y0, y1) = (to(area.1, HANGS.1, h), to(area.3 + 1.0, HANGS.1, h));
        for y in y0..y1 {
            for x in x0..x1 {
                let (rgb, much) = f((x as f32 + 0.5) / p.unit + HANGS.0, (y as f32 + 0.5) / p.unit + HANGS.1);
                if much > 0.0 {
                    if let Some(to) = self.pixels.get_mut(y * w + x) {
                        *to = lay(*to, rgb, much.min(1.0));
                    }
                }
            }
        }
    }
    /// `lift` is 1 with the needle in the air: the shadow falls farther off and the head is a little larger.
    pub fn draw(&mut self, p: &Plan, lift: f32) {
        self.pixels.fill(0);
        let up = lift.clamp(-0.2, 1.2);
        let off = (2.0 + 6.0 * up.max(0.0), 3.0 + 7.0 * up.max(0.0));
        const END: (f32, f32) = (10.5, 184.7);
        // It comes down almost straight and bends at its end like a J.
        let mut rod = [(0.0, 0.0); 10];
        for (i, to) in rod.iter_mut().enumerate().skip(1) {
            let (t, s) = ((i - 1) as f32 / 8.0, 1.0 - (i - 1) as f32 / 8.0);
            let bend = |a: f32, b: f32, c: f32| s * s * a + 2.0 * s * t * b + t * t * c;
            *to = (bend(17.8, 21.7, END.0), bend(130.4, 160.7, END.1));
        }
        let from_rod = |x: f32, y: f32| {
            let mut least = f32::MAX;
            for pair in rod.windows(2) {
                let ((ax, ay), (bx, by)) = (pair[0], pair[1]);
                let (vx, vy) = (bx - ax, by - ay);
                let t = (((x - ax) * vx + (y - ay) * vy) / (vx * vx + vy * vy)).clamp(0.0, 1.0);
                let (ex, ey) = (x - ax - vx * t, y - ay - vy * t);
                least = least.min(ex * ex + ey * ey);
            }
            root(least)
        };
        // The head as it hangs from the end of the rod, grown about the needle.
        let grow = 1.0 + 0.08 * up;
        let (s, c) = (sin(0.441 / DEGREE), cos(0.441 / DEGREE));
        let on_head = |x: f32, y: f32| {
            let (x, y) = (x / grow - END.0, (y - REACH) / grow + REACH - END.1);
            ((x * c + y * s) / 0.95, (y * c - x * s) / 0.95)
        };
        let head = |x: f32, y: f32| { let (x, y) = on_head(x, y); outside(x, y - 11.0, 7.0, 13.0, 4.0) * 0.95 * grow };
        let u = p.unit;
        let hard = |d: f32| (0.5 - d * u).clamp(0.0, 1.0);
        self.lay(p, (-8.0, -8.0, 38.0, 206.0), |x, y| (0, 0.33 * soft((4.0 + 2.0 - from_rod(x - off.0, y - off.1)) / 8.0)));
        self.lay(p, (-14.0, 170.0, 38.0, 232.0), |x, y| (0, 0.33 * soft((4.0 - head(x - off.0, y - off.1)) / 8.0)));
        self.lay(p, (-3.0, -3.0, 24.0, 188.0), |x, y| (0xb9bcc2, hard(from_rod(x, y) - 2.0)));
        self.lay(p, (-3.0, -3.0, 24.0, 188.0), |x, y| (0xecedef, hard(from_rod(x, y) - 0.7) * (1.4 * u).min(1.0)));
        self.lay(p, (-14.0, 176.0, 24.0, 214.0), |x, y| { let (x, y) = on_head(x, y); (0xb9bcc2, hard(outside(x, y - 26.0, 4.5, 2.0, 1.5))) });
        self.lay(p, (-14.0, 176.0, 24.0, 214.0), |x, y| (0xf4f3ef, hard(head(x, y))));
        self.lay(p, (-14.0, 176.0, 24.0, 214.0), |x, y| (0xcfcdc6, hard((head(x, y) + 0.5).abs() - 0.5)));
        // From here on its colours count as much as they cover.
        for c in self.pixels.iter_mut() {
            let a = *c >> 24;
            let part = |shift: u32| (*c >> shift & 255) * a / 255;
            *c = a << 24 | part(16) << 16 | part(8) << 8 | part(0);
        }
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

/// A record on its way out of the player or into it.
#[derive(Clone, Copy)]
pub struct Flight {
    /// How far it is from its place, in units of the design, how large, and turned how far by the hand.
    pub x: f32,
    pub y: f32,
    pub scale: f32,
    pub spin: f32,
}
#[derive(Clone, Copy)]
pub enum Disc {
    Lies,
    Flies(Flight),
    Gone,
}
/// The way of the needle, seen while the arm is in the hand.
#[derive(Clone, Copy)]
pub struct Guide {
    pub shown: f32,
    pub snapped: bool,
}
/// What moves.
#[derive(Clone, Copy)]
pub struct Moves {
    pub turned: f32,
    pub sway: f32,
    pub shine: f32,
    pub arm: f32,
    pub disc: Disc,
    pub guide: Guide,
    /// How bright the lamp is, how far the dial is turned (0 is on), and where the slider is, from -1 to 1.
    pub lamp: f32,
    pub dial: f32,
    pub pitch: f32,
}
/// The pictures it is put together from.
pub struct Scene<'a> {
    pub bed: &'a [u16],
    pub shaded: &'a [u16],
    pub light: &'a [u8],
    pub way: &'a [u8],
    pub tones: &'a Tones,
    pub arm: &'a [u32],
    /// What is printed on the label, COVER square.
    pub cover: &'a [u16],
}

struct Sheet<'a> {
    p: &'a Plan,
    out: &'a mut [u16],
}
impl Sheet<'_> {
    /// Lays a shape over a part of the picture, all in units of the design.
    fn shape(&mut self, area: (f32, f32, f32, f32), f: impl Fn(f32, f32) -> (u32, f32)) {
        let p = self.p;
        let ((x0, y0), (x1, y1)) = (p.at(area.0, area.1), p.at(area.2, area.3));
        let (x0, x1) = (x0.max(0.0) as usize, (x1.max(0.0) as usize + 1).min(p.w));
        let (y0, y1) = (y0.max(0.0) as usize, (y1.max(0.0) as usize + 1).min(p.h));
        for iy in y0..y1 {
            for ix in x0..x1 {
                let (x, y) = p.back(ix as f32 + 0.5, iy as f32 + 0.5);
                let (rgb, much) = f(x, y);
                let much = (much.clamp(0.0, 1.0) * 32.0 + 0.5) as u32;
                if much > 0 {
                    if let Some(to) = self.out.get_mut(iy * p.w + ix) {
                        *to = mix(*to, plain(rgb), much);
                    }
                }
            }
        }
    }
    fn circle(&mut self, at: (f32, f32), r: f32, rgb: u32, much: f32) {
        let u = self.p.unit;
        self.shape((at.0 - r - 1.0, at.1 - r - 1.0, at.0 + r + 1.0, at.1 + r + 1.0), |x, y| {
            (rgb, much * ((r - root((x - at.0) * (x - at.0) + (y - at.1) * (y - at.1))) * u + 0.5).clamp(0.0, 1.0))
        });
    }
    /// A box with round corners, by its middle.
    fn slab(&mut self, at: (f32, f32), w: f32, h: f32, corner: f32, rgb: impl Fn(f32) -> u32, much: f32) {
        let u = self.p.unit;
        self.shape((at.0 - w / 2.0 - 1.0, at.1 - h / 2.0 - 1.0, at.0 + w / 2.0 + 1.0, at.1 + h / 2.0 + 1.0), |x, y| {
            (rgb((y - at.1) / h + 0.5), much * (0.5 - outside(x - at.0, y - at.1, w / 2.0, h / 2.0, corner) * u).clamp(0.0, 1.0))
        });
    }
}
fn blend(a: u32, b: u32, t: f32) -> u32 {
    let c = over(split(a), b, t.clamp(0.0, 1.0));
    (c[0] as u32) << 16 | (c[1] as u32) << 8 | c[2] as u32
}

/// One frame.
pub fn frame(p: &Plan, s: &Scene, m: &Moves, out: &mut [u16]) {
    let all = p.w * p.h;
    let Some(out) = out.get_mut(..all) else { return };
    let under = if matches!(m.disc, Disc::Lies) { s.shaded } else { s.bed };
    let Some(under) = under.get(..all) else { return };
    match m.disc {
        Disc::Gone => out.copy_from_slice(under),
        Disc::Lies => {
            lie(p, s, m, under, out);
            glints(p, m.turned, out);
            label(p, s.cover, (p.x, p.y), 1.0, m.turned, out);
        }
        Disc::Flies(f) => {
            out.copy_from_slice(under);
            fly(p, s, m, &f, out);
            corners(p, under, out);
        }
    }
    lay_arm(p, s.arm, m.arm, out);
    let mut sheet = Sheet { p, out };
    if m.guide.shown > 0.02 {
        guide(&mut sheet, m);
    }
    pivot(&mut sheet);
    lamp(&mut sheet, m.lamp);
    dial(&mut sheet, m.dial);
    slider(&mut sheet, m.pitch);
}

/// The record in its place, and what stands still around it.
fn lie(p: &Plan, s: &Scene, m: &Moves, under: &[u16], out: &mut [u16]) {
    let side = p.disc();
    let half = side as f32 / 2.0;
    let (left, top) = ((p.x - half) as usize, (p.y - half) as usize);
    let lit = light_now(m.sway, m.shine);
    for (y, (out, under)) in out.chunks_exact_mut(p.w).zip(under.chunks_exact(p.w)).enumerate() {
        let row = y.wrapping_sub(top);
        if row >= side {
            out.copy_from_slice(under);
            continue;
        }
        let dy = row as f32 + 0.5 - half;
        let reach = root(half * half - dy * dy);
        let (first, last) = ((half - reach) as usize + 1, ((half + reach) as usize).min(side));
        if first >= last {
            out.copy_from_slice(under);
            continue;
        }
        let (a, b) = (left + first, left + last);
        out[..a].copy_from_slice(&under[..a]);
        out[b..].copy_from_slice(&under[b..]);
        let cells = row * side + first..row * side + last;
        let (Some(light), Some(way)) = (s.light.get(cells.clone()), s.way.get(cells)) else { continue };
        let tones: [&[u16; 256]; 4] = core::array::from_fn(|k| &s.tones.0[y % 4 * 4 + (a + k) % 4]);
        for (i, ((to, &l), &w)) in out[a..b].iter_mut().zip(light).zip(way).enumerate() {
            *to = tones[i & 3][l.saturating_add(lit[w as usize]) as usize];
        }
        // What the edge covers only in part.
        let part = (((half + reach) - last as f32) * 32.0).clamp(0.0, 31.0) as u32;
        for x in [a - 1, b] {
            if let Some(to) = out.get_mut(x) {
                *to = mix(*to, 0x18c3, part);
            }
        }
    }
}

/// The record in the air: its picture of that moment, carried along.
fn fly(p: &Plan, s: &Scene, m: &Moves, f: &Flight, out: &mut [u16]) {
    let side = p.disc();
    let half = side as f32 / 2.0;
    let (cx, cy) = (p.x + f.x * p.unit, p.y + f.y * p.unit);
    let r = half * f.scale;
    let lit = light_now(m.sway + f.spin, m.shine);
    for y in (cy - r).max(0.0) as i32..((cy + r) as i32 + 1).clamp(0, p.h as i32) {
        let dy = y as f32 + 0.5 - cy;
        let reach = root(r * r - dy * dy);
        let (first, last) = (((cx - reach) as i32 + 1).max(0), ((cx + reach) as i32).min(p.w as i32));
        let row = ((dy / f.scale + half) as i32).clamp(0, side as i32 - 1) as usize * side;
        let step = (65536.0 / f.scale) as i32;
        let mut at = (((first as f32 + 0.5 - cx) / f.scale + half) * 65536.0) as i32;
        for x in first..last {
            let from = row + ((at >> 16) as usize).min(side - 1);
            at += step;
            if let (Some(&l), Some(&w), Some(to)) = (s.light.get(from), s.way.get(from), out.get_mut(y as usize * p.w + x as usize)) {
                *to = s.tones.0[y as usize % 4 * 4 + x as usize % 4][l.saturating_add(lit[w as usize]) as usize];
            }
        }
    }
    label(p, s.cover, (cx, cy), f.scale, m.turned + f.spin, out);
}
/// What flew over the corners of the body does not show there.
fn corners(p: &Plan, under: &[u16], out: &mut [u16]) {
    let r = 22.0 * p.unit;
    for y in 0..p.h {
        let dy = r - (y as f32 + 0.5).min(p.h as f32 - y as f32 - 0.5);
        if dy <= 0.0 {
            continue;
        }
        let n = (r - root(r * r - dy * dy)) as usize + 1;
        for span in [y * p.w..y * p.w + n, (y + 1) * p.w - n..(y + 1) * p.w] {
            out[span.clone()].copy_from_slice(&under[span]);
        }
    }
}

/// Broken arcs of light that go round with the record, so that one sees it turn.
fn glints(p: &Plan, turned: f32, out: &mut [u16]) {
    const ARCS: [(f32, f32, f32); 4] = [(18.0, 22.9, 40.1), (40.0, 149.0, 28.6), (61.0, 252.1, 45.8), (80.0, 85.9, 28.6)];
    for (inset, from, long) in ARCS {
        let r = (HALF - inset) * p.unit;
        let step = 1.0 / (r * DEGREE); // a pixel along the arc
        let (sn, cs) = (sin(step), cos(step));
        let (mut x, mut y) = (r * cos(from + turned), r * sin(from + turned));
        for _ in 0..(long / step) as i32 {
            dot(p, p.x + x, p.y + y, 0.2, out);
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
                *to = mix(*to, 0xffff, (part * much * 32.0 + 0.5) as u32);
            }
        }
    }
}

fn label(p: &Plan, cover: &[u16], (cx, cy): (f32, f32), scale: f32, turned: f32, out: &mut [u16]) {
    const ONE: f32 = 65536.0;
    let r = LABEL * p.unit * scale;
    let zoom = (COVER as f32 / 2.0 - 1.0) / r;
    let (c, sn) = (cos(turned) * zoom, sin(turned) * zoom);
    let middle = COVER as f32 / 2.0 - 0.5;
    let pin = 4.0 * p.unit * scale;
    for y in ((cy - r) as i32).max(0)..=((cy + r) as i32).min(p.h as i32 - 1) {
        let dy = y as f32 + 0.5 - cy;
        let reach = root(r * r - dy * dy);
        let (first, last) = (((cx - reach) as i32).max(0), ((cx + reach) as i32).min(p.w as i32 - 1));
        if first > last || reach < 1.0 {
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
            let pixel = if d2 < pin * pin { plain(PAPER) } else { sample(cover, u, v) };
            // The last pixel around is laid on softly.
            *to = if d2 > (r - 1.0) * (r - 1.0) { mix(*to, pixel, ((r - root(d2)).clamp(0.0, 1.0) * 31.0) as u32) } else { pixel };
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

/// The arm, turned about its pivot.
fn lay_arm(p: &Plan, arm: &[u32], angle: f32, out: &mut [u16]) {
    let (w, h) = arm_size(p);
    let (s, c) = (sin(angle), cos(angle));
    let (ox, oy) = (HANGS.0 * p.unit, HANGS.1 * p.unit);
    // Where along a row the arm's own picture is met.
    let clip = |at: f32, by: f32, most: f32, span: &mut (f32, f32)| {
        if by.abs() < 1e-5 {
            if at < 0.0 || at >= most {
                span.1 = span.0 - 1.0;
            }
            return;
        }
        let (a, b) = (-at / by, (most - at) / by);
        (span.0, span.1) = (span.0.max(a.min(b)), span.1.min(a.max(b)));
    };
    for y in 0..p.h {
        let (dx, dy) = (0.5 - p.px, y as f32 + 0.5 - p.py);
        let (u, v) = (dx * c + dy * s - ox - 0.5, dy * c - dx * s - oy - 0.5);
        let mut span = (0.0, p.w as f32 - 1.0);
        clip(u, c, w as f32 - 1.0, &mut span);
        clip(v, -s, h as f32 - 1.0, &mut span);
        if span.0 >= span.1 {
            continue;
        }
        let (first, last) = (span.0 as usize + 1, span.1 as usize);
        let mut fu = ((u + first as f32 * c) * 65536.0) as i32;
        let mut fv = ((v - first as f32 * s) * 65536.0) as i32;
        let (du, dv) = ((c * 65536.0) as i32, (-s * 65536.0) as i32);
        for x in first..last {
            let (iu, iv) = (fu >> 16, fv >> 16);
            let (au, av) = ((fu >> 8 & 255) as u32, (fv >> 8 & 255) as u32);
            fu += du;
            fv += dv;
            if iu < 0 || iv < 0 || iu as usize + 1 >= w || iv as usize + 1 >= h {
                continue;
            }
            let at = iv as usize * w + iu as usize;
            let (Some(&[a, b]), Some(&[e, f])) = (arm.get(at..at + 2), arm.get(at + w..at + w + 2)) else { continue };
            if a | b | e | f == 0 {
                continue;
            }
            let on = between(between(a, b, au), between(e, f, au), av);
            if let Some(to) = out.get_mut(y * p.w + x) {
                let left = 255 - (on >> 24);
                let r = (on >> 16 & 255) + (((*to >> 11) as u32) * 255 / 31) * left / 255;
                let g = (on >> 8 & 255) + (((*to >> 5 & 63) as u32) * 255 / 63) * left / 255;
                let b = (on & 255) + (((*to & 31) as u32) * 255 / 31) * left / 255;
                *to = ((r.min(255) >> 3) << 11 | (g.min(255) >> 2) << 5 | b.min(255) >> 3) as u16;
            }
        }
    }
}
fn between(a: u32, b: u32, much: u32) -> u32 {
    let half = |a: u32, b: u32| ((a & 0xff00ff) * (256 - much) + (b & 0xff00ff) * much) >> 8 & 0xff00ff;
    half(a, b) | half(a >> 8, b >> 8) << 8
}

fn pivot(s: &mut Sheet) {
    let (px, py) = PIVOT;
    s.shape((px - 26.0, py - 24.0, px + 26.0, py + 28.0), |x, y| {
        let d = root((x - px) * (x - px) + (y - py - 2.0) * (y - py - 2.0));
        (0, 0.4 * soft((23.0 - d) / 10.0))
    });
    s.circle(PIVOT, 18.0, 0x55565d, 1.0);
    let u = s.p.unit;
    s.shape((px - 8.0, py - 8.0, px + 8.0, py + 8.0), |x, y| {
        let far = |dx: f32, dy: f32| root((x - px - dx) * (x - px - dx) + (y - py - dy) * (y - py - dy));
        (blend(0xffffff, 0xc9cace, far(-2.1, -2.1) / 7.0), ((7.0 - far(0.0, 0.0)) * u + 0.5).clamp(0.0, 1.0))
    });
}
/// The light that is on while it runs, and beside it the plate that says how fast.
fn lamp(s: &mut Sheet, on: f32) {
    const AT: (f32, f32) = (262.0, 324.0);
    if on > 0.02 {
        s.shape((AT.0 - 14.0, AT.1 - 14.0, AT.0 + 14.0, AT.1 + 14.0), |x, y| {
            (BUTTER, 0.55 * on * soft((14.0 - root((x - AT.0) * (x - AT.0) + (y - AT.1) * (y - AT.1))) / 14.0))
        });
    }
    s.circle(AT, 6.0, blend(0x6b5a2e, BUTTER, on), 1.0);
    s.slab((295.0, 324.0), 34.0, 12.0, 4.0, |_| 0x3c3c44, 1.0);
}
/// Start and stop. `turned` is 0 when it is on and -90 when it is off.
fn dial(s: &mut Sheet, turned: f32) {
    const AT: (f32, f32) = (29.0, 315.0);
    s.shape((AT.0 - 20.0, AT.1 - 18.0, AT.0 + 20.0, AT.1 + 22.0), |x, y| {
        (0, 0.33 * soft((19.0 - root((x - AT.0) * (x - AT.0) + (y - AT.1 - 2.0) * (y - AT.1 - 2.0))) / 8.0))
    });
    s.circle(AT, 15.0, 0x5a5b63, 1.0);
    let (u, sn, cs) = (s.p.unit, sin(turned), cos(turned));
    s.shape((AT.0 - 15.0, AT.1 - 15.0, AT.0 + 15.0, AT.1 + 15.0), |x, y| {
        let (x, y) = (x - AT.0, y - AT.1);
        let (x, y) = (x * cs + y * sn, y * cs - x * sn);
        let mark = (0.5 - outside(x, y + 6.5, 1.3, 4.5, 1.3) * u).clamp(0.0, 1.0);
        let far = root((x + 4.5) * (x + 4.5) + (y + 6.0) * (y + 6.0)) / 15.0;
        (blend(blend(0x4a4a53, 0x34343b, far), BUTTER, mark), ((14.0 - root(x * x + y * y)) * u + 0.5).clamp(0.0, 1.0))
    });
}
/// Where the slider is: its middle, how tall its way is, and how far the knob goes to either side.
pub const SLIDER: (f32, f32) = (332.0, 294.0);
pub const SLIDES: f32 = 30.0;
fn slider(s: &mut Sheet, pitch: f32) {
    let (x, y) = SLIDER;
    s.slab(SLIDER, 6.0, 68.0, 3.0, |_| 0x17171b, 1.0);
    for k in 0..=8 {
        let (long, rgb, much) = if k == 4 { (5.0, BUTTER, 1.0) } else { (3.0, 0xffffff, 0.33) };
        s.slab((x - 10.0 + long / 2.0, y - SLIDES + 60.0 * k as f32 / 8.0), long, 1.0, 0.0, |_| rgb, much);
    }
    let knob = (x, y - pitch.clamp(-1.0, 1.0) * SLIDES);
    s.slab((knob.0, knob.1 + 2.0), 18.0, 14.0, 4.0, |_| 0, 0.3);
    s.slab(knob, 16.0, 12.0, 3.0, |t| blend(0xe4e6ea, 0x9ea1a8, t), 1.0);
    s.slab(knob, 10.0, 1.5, 0.0, |_| 0x4a4b52, 1.0);
}
/// The way of the needle over the record, from the first groove to the last.
fn guide(s: &mut Sheet, m: &Moves) {
    let u = s.p.unit;
    let tip = |a: f32| (PIVOT.0 - REACH * sin(a), PIVOT.1 + REACH * cos(a));
    let (start, end) = (tip(START), tip(START + SPAN));
    let path = |s: &mut Sheet, to: f32, wide: f32, much: f32| {
        s.shape((end.0 - 8.0, end.1 - 8.0, start.0 + 8.0, start.1 + 14.0), |x, y| {
            let (dx, dy) = (PIVOT.0 - x, y - PIVOT.1);
            let along = 90.0 - angle(dx, dy);
            let near = tip(along.clamp(START, to));
            let d = root((x - near.0) * (x - near.0) + (y - near.1) * (y - near.1));
            (BUTTER, much * ((wide / 2.0 - d) * u + 0.5).clamp(0.0, 1.0))
        });
    };
    let shown = m.guide.shown;
    path(s, START + SPAN, 12.0, 0.28 * shown);
    if m.arm > START && !m.guide.snapped {
        path(s, m.arm.min(START + SPAN), 5.0, shown);
    }
    let large = if m.guide.snapped { 9.0 } else { 7.0 };
    if m.guide.snapped {
        s.circle(start, 16.0, BUTTER, 0.45 * shown);
    }
    s.circle(start, large + 1.0, 0x16161a, shown);
    s.circle(start, large - 1.0, BUTTER, shown);
    s.circle(end, 5.5, PAPER, shown);
    s.circle(end, 3.5, 0x16161a, shown);
}

#[cfg(test)]
mod tests {
    use super::*;

    struct Drawn {
        plan: Plan,
        bed: Vec<u16>,
        shaded: Vec<u16>,
        light: Vec<u8>,
        way: Vec<u8>,
        tones: Box<Tones>,
        arm: Vec<u32>,
    }
    fn drawn(w: usize, h: usize) -> Drawn {
        let plan = Plan::new(w, h);
        let mut d = Drawn { plan, bed: vec![0; PIXELS], shaded: vec![0; PIXELS], light: vec![0; ROUND], way: vec![0; ROUND], tones: Box::new(Tones::NEW), arm: vec![0; ARM] };
        bed(&plan, 0x222228, &mut d.bed);
        shaded(&plan, &d.bed, &mut d.shaded);
        record(&plan, &mut d.light, &mut d.way);
        d.tones.set();
        Arm { pixels: &mut d.arm }.draw(&plan, 0.0);
        d
    }
    fn cover() -> Vec<u16> {
        (0..COVER * COVER).map(|i| { let (x, y) = (i % COVER, i / COVER); if (x / 20 + y / 20) % 2 == 0 { 0xfd20 } else { (x / 4) as u16 | 0x2000 } }).collect()
    }
    const STILL: Moves = Moves { turned: 0.0, sway: 0.0, shine: 0.55, arm: 0.0, disc: Disc::Lies, guide: Guide { shown: 0.0, snapped: false }, lamp: 0.0, dial: -90.0, pitch: 0.0 };
    fn shot(d: &Drawn, m: &Moves) -> Vec<u16> {
        let mut out = vec![0; PIXELS];
        let cover = cover();
        let s = Scene { bed: &d.bed, shaded: &d.shaded, light: &d.light, way: &d.way, tones: &d.tones, arm: &d.arm, cover: &cover };
        frame(&d.plan, &s, m, &mut out);
        out
    }
    fn differs(a: &[u16], b: &[u16]) -> usize {
        a.iter().zip(b).filter(|(a, b)| a != b).count()
    }

    #[test]
    fn it_fits_the_room_there_is_and_the_needle_is_where_the_finger_points() {
        for (w, h) in [(150, 140), (214, 205), (350, 342), (402, 393)] {
            let p = Plan::new(w, h);
            assert!(p.disc() * p.disc() <= ROUND && p.x + HALF * p.unit < p.w as f32);
            let (aw, ah) = arm_size(&p);
            assert!(aw * ah <= ARM);
            for angle in [2.0, 7.5, 20.0, 31.0] {
                let (x, y) = p.tip(angle);
                assert!((p.arm_to(x, y) - angle).abs() < 0.1, "{angle} {}", p.arm_to(x, y));
            }
        }
    }

    #[test]
    fn a_whole_turn_is_the_same_picture_and_half_a_turn_is_not() {
        let d = drawn(350, 342);
        let at = |turned| shot(&d, &Moves { turned, ..STILL });
        let near = at(0.0);
        assert!(differs(&near, &at(180.0)) > 3000);
        // Rounding may move a pixel by a shade.
        let bright = |v: &[u16]| v.iter().map(|&c| (c >> 5 & 63) as i64).sum::<i64>();
        assert!((bright(&near) - bright(&at(360.0))).abs() < bright(&near) / 500);
    }

    #[test]
    fn a_record_on_its_way_out_leaves_the_platter() {
        let d = drawn(350, 342);
        let empty = shot(&d, &Moves { disc: Disc::Gone, ..STILL });
        let flies = |x| shot(&d, &Moves { disc: Disc::Flies(Flight { x, y: 0.0, scale: 1.1, spin: 200.0 }), ..STILL });
        assert_eq!(flies(-380.0), empty);
        assert_eq!(flies(380.0), empty);
        assert!(differs(&flies(-100.0), &empty) > 10000);
    }

    #[test]
    fn a_stretched_picture_keeps_its_ends_and_its_colours() {
        let from: Vec<u16> = (0..30u16).flat_map(|y| [y << 11, y << 5, y, 0xffff]).collect();
        for tall in [28, 30, 31, 33] {
            let mut to = vec![7; 4 * tall];
            stretch(&from, 4, 30, &mut to, tall);
            assert!(to[2] <= 1 && to[4 * tall - 2] >= 28, "{tall}");
            assert!(to.chunks(4).all(|l| l[3] == 0xffff && l[0] >> 11 == l[2] && l[1] >> 5 == l[2]));
            assert!(to.chunks(4).zip(to.chunks(4).skip(1)).all(|(a, b)| b[2] >= a[2] && b[2] - a[2] <= 2));
        }
        let mut same = vec![0; 120];
        stretch(&from, 4, 30, &mut same, 30);
        assert_eq!(same, from);
    }

    /// To look at: DECK=<folder> cargo test look_at_it
    #[test]
    fn look_at_it() {
        let Ok(to) = std::env::var("DECK") else { return };
        let on = Moves { turned: 25.0, shine: 1.0, arm: 14.0, lamp: 1.0, dial: 0.0, ..STILL };
        let shots = [
            ("play", 350, 342, on),
            ("rest", 350, 342, STILL),
            ("fly", 350, 342, Moves { disc: Disc::Flies(Flight { x: -140.0, y: -110.0, scale: 1.18, spin: -200.0 }), arm: 0.0, ..on }),
            ("gone", 350, 342, Moves { disc: Disc::Gone, ..STILL }),
            ("hand", 350, 342, Moves { guide: Guide { shown: 1.0, snapped: false }, arm: 18.0, ..on }),
            ("small", 214, 205, on),
        ];
        for (name, w, h, m) in shots {
            let d = drawn(w, h);
            let out = shot(&d, &m);
            let mut file = format!("P6 {} {} 255\n", d.plan.w, d.plan.h).into_bytes();
            for c in &out[..d.plan.w * d.plan.h] {
                file.extend([(c >> 11 << 3) as u8, (c >> 5 << 2) as u8, (c << 3) as u8]);
            }
            std::fs::write(format!("{to}/deck-{name}.ppm"), file).unwrap();
        }
    }
}
