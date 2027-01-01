//! A microphone as it stands in a studio: a head of woven wire, a collar of turned metal and a body in the colour of the
//! theme, with a lamp that is lit while it hears. The louder it is, the more the inside of the head glows.

use crate::paper::Paper;
use crate::vinyl::{fine, mix, root, split};

/// How far it reaches to either side for each 100 it is high.
pub const WIDE: f32 = 21.0;
/// The design is this high; everything below is told in its units, from the middle of its top.
const HIGH: f32 = 200.0;
/// The foot of its head: all that moves is above it.
const NECK: f32 = 100.0;

#[derive(Clone, Copy)]
pub struct Look {
    pub ground: u32,
    pub body: u32,
    pub lamp: u32,
    /// Is the lamp lit, and how much does the head glow, 0 to 1.
    pub is_on: bool,
    pub glow: f32,
}

/// How far (x, y) is outside a tile with round corners around (0, my).
fn off(x: f32, y: f32, my: f32, (a, b): (f32, f32), r: f32) -> f32 {
    let (dx, dy) = (x.abs() - a + r, (y - my).abs() - b + r);
    let (ox, oy) = (dx.max(0.0), dy.max(0.0));
    root(ox * ox + oy * oy) + dx.max(dy).min(0.0) - r
}
fn soft(v: f32) -> f32 {
    let v = v.clamp(0.0, 1.0);
    v * v * (3.0 - 2.0 * v)
}
/// The light on something round that stands: `n` is where across it, -1 to 1.
fn round(n: f32) -> f32 {
    let n = n.clamp(-1.0, 1.0);
    let face = root(1.0 - n * n);
    let near = 1.0 - ((n + 0.42).abs() / 0.34).min(1.0);
    let rim = 1.0 - ((n - 0.84).abs() / 0.14).min(1.0);
    0.16 + 0.62 * face + 0.5 * soft(near) + 0.24 * rim
}
/// Up and down between 0 and 1, once for each whole number.
fn weave(t: f32) -> f32 {
    let t = t - t as i32 as f32;
    let t = if t < 0.0 { t + 1.0 } else { t };
    soft(1.0 - (2.0 * t - 1.0).abs())
}
fn over(c: &mut [f32; 3], on: [f32; 3], much: f32) {
    *c = core::array::from_fn(|i| c[i] + (on[i] - c[i]) * much);
}
fn grey(v: f32) -> [f32; 3] {
    [v, v, v + 4.0]
}

fn head(x: f32, y: f32, look: &Look) -> [f32; 3] {
    let n = x / 38.0;
    // Wire laid round a drum: the cells get narrow towards the sides.
    let n2 = n * n;
    let around = n * (1.0 + n2 * (0.17 + 0.3 * n2 * n2)) * 7.0 + 40.0;
    let down = y / 5.6 + 40.0;
    let wire = (weave(around + down * 0.5)).max(weave(around - down * 0.5 + 40.0));
    let dome = 1.0 - 0.55 * soft((24.0 - y) / 30.0) * (0.4 + n.abs()).min(1.0);
    let lit = round(n) * dome;
    let mut c = grey(10.0 + 8.0 * lit);
    // What glows is behind the wire, in the middle of the head.
    let (gx, gy) = (x / 36.0, (y - 56.0) / 46.0);
    let warm = soft(1.0 - root(gx * gx + gy * gy)) * look.glow;
    over(&mut c, split(look.lamp), warm);
    over(&mut c, grey(218.0 * lit + 20.0), soft((wire - 0.42) / 0.4) * (0.92 - 0.25 * warm));
    // The hoop that holds the two halves together.
    let hoop = 1.0 - ((y - 53.0).abs() / 4.6);
    if hoop > 0.0 {
        over(&mut c, grey(232.0 * round(n) * (0.62 + 0.38 * soft(hoop))), (hoop * 3.0).min(1.0));
    }
    c
}

fn below(x: f32, y: f32, look: &Look) -> ([f32; 3], f32) {
    let body = off(x, y, 146.0, (34.0, 38.0), 13.0);
    let collar = off(x, y, 105.0, (41.0, 9.0), 4.0);
    let foot = off(x, y, 190.0, (11.0, 12.0), 3.0);
    let scale = |d: f32| 0.5 - d;
    if scale(collar) > 0.0 {
        let groove = 1.0 - ((y - 105.0).abs() / 1.6).min(1.0);
        return (grey((226.0 * round(x / 41.0) + 8.0) * (1.0 - 0.55 * groove)), collar);
    }
    if scale(body) > 0.0 {
        let paint = split(look.body);
        let light = round(x / 34.0);
        // Under the collar lies its shade, and the foot turns away from the light.
        let light = light * (0.62 + 0.38 * soft((y - 112.0) / 12.0)) * (1.0 - 0.35 * soft((y - 168.0) / 16.0));
        let mut c = paint.map(|v| if light < 1.0 { v * light } else { v + (255.0 - v) * (light - 1.0) * 1.6 });
        let (lx, ly) = (x, y - 143.0);
        let far = root(lx * lx + ly * ly);
        over(&mut c, grey(24.0), soft(9.5 - far));
        let bright = soft(1.0 - root((lx + 2.0) * (lx + 2.0) + (ly + 2.4) * (ly + 2.4)) / 4.0);
        let lamp = split(look.lamp).map(|v| if look.is_on { v + (255.0 - v) * bright * 0.7 } else { v * 0.28 + 50.0 * bright });
        over(&mut c, lamp, soft(7.0 - far));
        if look.is_on {
            over(&mut c, split(look.lamp), soft(1.0 - (far - 8.0) / 14.0) * if far > 8.5 { 0.3 } else { 0.0 });
        }
        return (c, body);
    }
    let ring = weave((y - 180.0) / 5.0);
    (grey(150.0 * round(x / 11.0) * (0.6 + 0.4 * ring)), foot)
}

/// How far down the head reaches of one so high.
pub fn head_of(high: f32) -> f32 {
    NECK * high / HIGH
}
/// Draws it with its top in the middle at (x, y), on a ground of one colour; `only_head` when nothing else has changed.
pub fn draw(p: &mut Paper, (x, y): (f32, f32), high: f32, look: &Look, only_head: bool) {
    let s = high / HIGH;
    let half = WIDE * high / 100.0 + 1.0;
    let ground = split(look.ground);
    let ground = crate::vinyl::plain((ground[0] as u32) << 16 | (ground[1] as u32) << 8 | ground[2] as u32);
    let end = y + if only_head { (NECK - 4.0) * s } else { high };
    for py in y.max(0.0) as usize..(end.max(0.0) as usize).min(p.h) {
        for px in (x - half).max(0.0) as usize..((x + half + 1.0).max(0.0) as usize).min(p.w) {
            let (u, v) = ((px as f32 + 0.5 - x) / s, (py as f32 + 0.5 - y) / s);
            let is_head = v < 96.0;
            let (colour, far) = if is_head { (head(u, v, look), off(u, v, 52.0, (38.0, 50.0), 35.0)) } else { below(u, v, look) };
            let part = (0.5 - far * s).clamp(0.0, 1.0);
            let cell = &mut p.px[py * p.w + px];
            *cell = if part <= 0.0 { ground } else { mix(ground, fine(colour.map(|c| c.clamp(0.0, 250.0)), px, py), (part * 32.0) as u32) };
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const LOOK: Look = Look { ground: 0x202020, body: 0xffc43a, lamp: 0xe0524a, is_on: true, glow: 0.7 };

    #[test]
    fn it_stays_in_its_box_and_its_head_alone_is_the_same_head() {
        for (w, h, high) in [(120, 180, 170.0), (40, 60, 90.0), (90, 120, 110.0)] {
            let mut px = vec![0; w * h];
            let mut p = Paper { px: &mut px, w, h };
            p.fill(LOOK.ground);
            let bare = p.px[0];
            draw(&mut p, (w as f32 / 2.0, 2.0), high, &LOOK, false);
            assert!(p.px[..w].iter().all(|&c| c == bare));
            let whole = p.px.to_vec();
            draw(&mut p, (w as f32 / 2.0, 2.0), high, &Look { glow: 0.0, ..LOOK }, true);
            assert!(p.px != &whole[..]);
            draw(&mut p, (w as f32 / 2.0, 2.0), high, &LOOK, true);
            assert!(p.px == &whole[..]);
        }
    }
}
