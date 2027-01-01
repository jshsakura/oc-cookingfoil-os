//! A portable radio, drawn at any size in the tone of the theme, and the fine dial that belongs to it: a drum with a line
//! for every tenth of a megahertz. What stands still is drawn once; the speaker, the window, the knob and the antenna are
//! drawn over it again and again.

use crate::paper::Paper;
use crate::vinyl::{angle, cos, fine, mix, over, plain, root, sin, split};

/// As large as it was designed. The antenna is part of it.
pub const W: f32 = 440.0;
pub const H: f32 = 316.0;
const DARK: u32 = 0x141418;
const LIGHT: u32 = 0xf6f4ef;
pub const NEEDLE: u32 = 0xff6a4d;
const TOP: f32 = 94.0;
const SPEAKER: (f32, f32, f32) = (118.0, 196.0, 80.0);
/// The window of the dial: its middle, how wide and how high.
const DIAL: (f32, f32, f32, f32) = (315.0, 152.0, 190.0, 74.0);
/// The first and the last line in it, and what they stand for.
const SCALE: (f32, f32) = (236.0, 394.0);
const FROM: f32 = 880.0;
const TO: f32 = 1080.0;
const KNOB: (f32, f32, f32) = (366.0, 243.0, 41.0);
const KEYS: [f32; 2] = [246.0, 296.0];
const KEY: (f32, f32, f32) = (244.0, 40.0, 30.0);
/// What moves is drawn this far inside the dark it lies on: a soft edge that is laid again and again would become a hard one.
const EDGE: f32 = 4.0;
/// The antenna: where it is held, how long it is, how far it is turned from lying flat.
const ROD: (f32, f32, f32, f32) = (66.0, 100.0, 262.0, 18.0);

#[derive(Clone, Copy, PartialEq, Debug)]
pub struct Tone {
    /// What it lies on.
    pub ground: u32,
    pub body: u32,
    /// Is what it lies on dark? Its antenna and its feet have to be seen there too.
    pub is_dark: bool,
}
#[derive(Clone, Copy, PartialEq, Debug)]
pub struct Look {
    /// Where the needle stands, in tenths of a megahertz.
    pub at: f32,
    /// How bright the dial is, 0 to 1.
    pub glow: f32,
    /// How far the speaker is pushed out, 0 to 1; pressed in it is less than nothing.
    pub beat: f32,
    /// How far the antenna is swung out of its place, in degrees.
    pub sway: f32,
    /// How far each of the two keys is down, 0 to 1.
    pub keys: [f32; 2],
}
impl Look {
    pub const REST: Look = Look { at: FROM, glow: 0.0, beat: 0.0, sway: 0.0, keys: [0.0; 2] };
}
/// A station on the dial.
#[derive(Clone, Copy, PartialEq, Debug)]
pub struct Mark {
    pub at: f32,
    pub rgb: u32,
}
/// What lies under a finger.
#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Part { Speaker, Window, Knob, Back, Next, Rod, Body }

/// Where it stands on the sheet and how large.
#[derive(Clone, Copy, PartialEq, Debug)]
pub struct Place {
    pub x: f32,
    pub y: f32,
    pub scale: f32,
    /// The sheet is all front, and nothing but the speaker is let into it.
    pub near: bool,
}
impl Place {
    /// As large as fits in a box, in its middle.
    pub fn within(x: f32, y: f32, w: f32, h: f32) -> Place {
        let scale = (w / W).min(h / H);
        Place { x: x + (w - W * scale) / 2.0, y: y + (h - H * scale) / 2.0, scale, near: false }
    }
    /// From so near that only its speaker is seen, with the middle there and so large.
    pub fn near(x: f32, y: f32, r: f32) -> Place {
        let scale = r / SPEAKER.2;
        Place { x: x - SPEAKER.0 * scale, y: y - SPEAKER.1 * scale, scale, near: true }
    }
    fn at(&self, x: f32, y: f32) -> (f32, f32) {
        (self.x + x * self.scale, self.y + y * self.scale)
    }
    /// From the middle of the knob, in the dots of the sheet.
    pub fn from_knob(&self, x: f32, y: f32) -> (f32, f32) {
        let k = self.at(KNOB.0, KNOB.1);
        (x - k.0, y - k.1)
    }
    /// What the window shows at this place across the sheet.
    pub fn read(&self, x: f32) -> f32 {
        FROM + ((x - self.x) / self.scale - SCALE.0) / (SCALE.1 - SCALE.0) * (TO - FROM)
    }
    pub fn part(&self, x: f32, y: f32) -> Option<Part> {
        let (u, v) = ((x - self.x) / self.scale, (y - self.y) / self.scale);
        let near = |mx: f32, my: f32, r: f32| (u - mx) * (u - mx) + (v - my) * (v - my) < r * r;
        if !(-8.0..W + 8.0).contains(&u) || !(0.0..H).contains(&v) {
            return None;
        }
        if self.near {
            return Some(if near(SPEAKER.0, SPEAKER.1, SPEAKER.2) { Part::Speaker } else { Part::Body });
        }
        // A fingertip is larger than the knob on a small one.
        Some(if near(KNOB.0, KNOB.1, KNOB.2 + 14.0) {
            Part::Knob
        } else if v < TOP - 4.0 {
            Part::Rod
        } else if near(SPEAKER.0, SPEAKER.1, SPEAKER.2 + 6.0) {
            Part::Speaker
        } else if u > 214.0 && v < 198.0 {
            Part::Window
        } else if (221.0..271.0).contains(&u) {
            Part::Back
        } else if (271.0..321.0).contains(&u) {
            Part::Next
        } else {
            Part::Body
        })
    }
}

/// `part` of `b` in `a`, 0 to 1.
pub fn blend(a: u32, b: u32, part: f32) -> u32 {
    let c = over(split(a), b, part.clamp(0.0, 1.0));
    (c[0] as u32) << 16 | (c[1] as u32) << 8 | c[2] as u32
}
fn grey(v: f32) -> [f32; 3] {
    [v, v, v + 3.0]
}
fn hold(c: [f32; 3]) -> [f32; 3] {
    c.map(|v| v.clamp(0.0, 247.0))
}
/// Light that falls on turned metal: brightest where it looks towards the lamp and right across from there.
fn shine(x: f32, y: f32, r: f32, lx: f32, ly: f32) -> f32 {
    let a = (x * lx + y * ly) / (r + 0.01);
    let a2 = a * a;
    a2 * a2 * a2 * a2
}

/// A sine that is good to a thousandth and costs a few products: for ribs and teeth, of which there are thousands.
fn wave(degrees: f32) -> f32 {
    let t = degrees / 360.0;
    let t = t - t as i32 as f32;
    let t = if t < 0.0 { t + 1.0 } else { t };
    let y = if t < 0.5 { 16.0 * t * (0.5 - t) } else { -16.0 * (t - 0.5) * (1.0 - t) };
    y + 0.225 * (y * y.abs() - y)
}

struct Pen<'a, 'b> {
    p: &'a mut Paper<'b>,
    at: Place,
}
impl Pen<'_, '_> {
    fn tile(&mut self, (x, y): (f32, f32), w: f32, h: f32, r: f32, rgb: u32) {
        let (s, (x, y)) = (self.at.scale, self.at.at(x, y));
        self.p.tile(x, y, w * s, h * s, r * s, 0.0, rgb);
    }
    fn disc(&mut self, (x, y): (f32, f32), r: f32, rgb: u32) {
        let (s, (x, y)) = (self.at.scale, self.at.at(x, y));
        self.p.disc(x, y, r * s, rgb);
    }
    fn veil(&mut self, (x, y): (f32, f32), r: f32, rgb: u32, much: f32) {
        let (s, (x, y)) = (self.at.scale, self.at.at(x, y));
        self.p.veil(x, y, r * s, rgb, much);
    }
    fn line(&mut self, from: (f32, f32), to: (f32, f32), wide: f32, rgb: u32) {
        let (from, to) = (self.at.at(from.0, from.1), self.at.at(to.0, to.1));
        self.p.line(from, to, (wide * self.at.scale).max(1.2), rgb);
    }
    /// Every dot of a disc by itself: `f` is told where it is from the middle, in units of the design, and how far.
    fn turned(&mut self, (x, y, r): (f32, f32, f32), f: impl Fn(f32, f32, f32) -> [f32; 3]) {
        let (s, (mx, my)) = (self.at.scale, self.at.at(x, y));
        let reach = r * s;
        let (w, h) = (self.p.w as i32, self.p.h as i32);
        let span = |m: f32, most: i32| ((m - reach - 1.0) as i32).clamp(0, most)..((m + reach + 2.0) as i32).clamp(0, most);
        for py in span(my, h) {
            for px in span(mx, w) {
                let (dx, dy) = (px as f32 + 0.5 - mx, py as f32 + 0.5 - my);
                let d2 = dx * dx + dy * dy;
                if d2 > (reach + 1.0) * (reach + 1.0) {
                    continue;
                }
                let d = root(d2);
                let part = (reach + 0.5 - d).clamp(0.0, 1.0);
                if part <= 0.0 {
                    continue;
                }
                let colour = fine(hold(f(dx / s, dy / s, d / s)), px as usize, py as usize);
                let cell = &mut self.p.px[(py * w + px) as usize];
                *cell = if part >= 1.0 { colour } else { mix(*cell, colour, (part * 32.0) as u32) };
            }
        }
    }
}

/// All of it.
pub fn draw(p: &mut Paper, at: Place, tone: Tone, look: Look, marks: &[Mark]) {
    still(p, at, tone, look);
    live(p, at, tone, look, marks);
}
/// What does not move, and the antenna.
fn still(p: &mut Paper, at: Place, tone: Tone, look: Look) {
    if at.near {
        return front(p, at, tone, false);
    }
    let foot = if tone.is_dark { 0x4c4c57 } else { DARK };
    rod(p, at, tone, look.sway);
    let mut pen = Pen { p, at };
    pen.tile((86.0, 303.0), 62.0, 22.0, 9.0, foot);
    pen.tile((354.0, 303.0), 62.0, 22.0, 9.0, foot);
    // The light falls from above: a bright edge there, and shade under it.
    pen.tile((220.0, 200.0), W, 212.0, 44.0, blend(tone.body, DARK, 0.26));
    pen.tile((220.0, 194.0), W, 200.0, 44.0, blend(tone.body, 0xffffff, 0.5));
    pen.tile((220.0, 197.0), W, 199.0, 44.0, tone.body);
    // Its back is a second shell; one sees where they meet.
    pen.line((34.0, 283.0), (406.0, 283.0), 1.6, blend(tone.body, DARK, 0.2));
    pen.line((34.0, 285.0), (406.0, 285.0), 1.2, blend(tone.body, 0xffffff, 0.35));
    let (rim, lip) = (blend(tone.body, DARK, 0.24), blend(tone.body, 0xffffff, 0.45));
    for (x, y) in [(26.0, 122.0), (414.0, 122.0), (26.0, 266.0), (414.0, 266.0)] {
        pen.disc((x, y + 1.0), 4.6, lip);
        pen.disc((x, y), 4.4, rim);
        pen.line((x - 2.0, y - 2.0), (x + 2.0, y + 2.0), 1.2, blend(tone.body, DARK, 0.55));
    }
    // Everything that was let into it: shade above, light below.
    let (s, d, k) = ((SPEAKER.0, SPEAKER.1), (DIAL.0, DIAL.1), (KNOB.0, KNOB.1));
    pen.disc((s.0, s.1 + 2.5), SPEAKER.2 + 2.5, lip);
    pen.disc((s.0, s.1 - 1.5), SPEAKER.2 + 2.0, rim);
    pen.disc(s, SPEAKER.2, DARK);
    pen.tile((d.0, d.1 + 2.5), DIAL.2 + 3.0, DIAL.3 + 1.0, 21.0, lip);
    pen.tile((d.0, d.1 - 1.5), DIAL.2 + 3.0, DIAL.3 + 1.0, 21.0, rim);
    pen.tile(d, DIAL.2, DIAL.3, 20.0, DARK);
    pen.veil((k.0, k.1 + 6.0), KNOB.2 + 4.0, DARK, 0.28);
    pen.disc(k, KNOB.2, DARK);
    for x in KEYS {
        pen.tile((x, KEY.0 + 2.5), KEY.1 + 3.0, KEY.2, 10.0, lip);
        pen.tile((x, KEY.0), KEY.1 + 3.0, KEY.2 + 2.0, 10.0, DARK);
    }
}

/// The antenna swings on its own: only the rows above the body are drawn again, so many of them.
pub fn rod(p: &mut Paper, at: Place, tone: Tone, sway: f32) -> usize {
    if at.near {
        return 0;
    }
    let rows = ((at.y + TOP * at.scale) as usize).min(p.h);
    let w = p.w;
    let mut above = Paper { px: &mut p.px[..rows * w], w, h: rows };
    above.fill(tone.ground);
    let mut pen = Pen { p: &mut above, at };
    let (dark, tip) = if tone.is_dark { (0x7d7d88, LIGHT) } else { (0x8b8982, 0x55545a) };
    let turned = ROD.3 + sway;
    // It bends a little as it swings: the far end comes later.
    let on = |far: f32| {
        let a = turned - sway * 0.5 * far * far;
        (ROD.0 + ROD.2 * far * cos(a), ROD.1 - ROD.2 * far * sin(a))
    };
    for (from, to, wide) in [(0.78, 1.0, 3.6), (0.45, 0.8, 5.6), (0.0, 0.48, 8.4)] {
        let (a, b) = (on(from), on(to));
        pen.line(a, b, wide, dark);
        pen.line((a.0, a.1 - wide * 0.16), (b.0, b.1 - wide * 0.16), wide * 0.42, blend(dark, 0xffffff, 0.62));
    }
    let end = on(1.0);
    pen.disc(end, 9.5, tip);
    pen.veil((end.0 - 2.6, end.1 - 3.0), 3.4, 0xffffff, 0.55);
    let foot = if tone.is_dark { 0x4c4c57 } else { DARK };
    pen.tile((ROD.0, 97.0), 46.0, 24.0, 10.0, foot);
    rows
}

/// What moves, but for the antenna. It covers what was there.
pub fn live(p: &mut Paper, at: Place, tone: Tone, look: Look, marks: &[Mark]) {
    let mut pen = Pen { p, at };
    speaker(&mut pen, tone, look);
    if at.near {
        return;
    }
    window(&mut pen, tone, look, marks);
    knob(&mut pen, look.at);
    keys(&mut pen, look);
}
fn keys(pen: &mut Pen, look: Look) {
    for (x, down) in KEYS.into_iter().zip(look.keys) {
        let y = KEY.0 + 2.0 * down;
        let top = blend(0x4a4a55, 0x2a2a31, down);
        pen.tile((x, KEY.0), KEY.1 - 1.0, KEY.2 - 2.0, 9.0, DARK);
        pen.tile((x, y), KEY.1 - 4.0, KEY.2 - 6.0, 7.0, blend(top, 0xffffff, 0.16 * (1.0 - down)));
        pen.tile((x, y + 1.2), KEY.1 - 4.0, KEY.2 - 7.6, 7.0, top);
        let to = if x < 270.0 { -1.0 } else { 1.0 };
        for (a, b) in [((-3.0, -5.0), (3.0, 0.0)), ((3.0, 0.0), (-3.0, 5.0))] {
            pen.line((x + a.0 * to, y + a.1), (x + b.0 * to, y + b.1), 2.4, LIGHT);
        }
    }
}

/// A pressed cone in a ring of rubber with a rim of turned metal, under a lamp from above to the left. Every part goes
/// over into the next within a dot, at any size: a hard step would be a staircase.
fn speaker(pen: &mut Pen, tone: Tone, look: Look) {
    const LAMP: (f32, f32) = (-0.5, -0.866);
    /// Where the cone is pressed into a step, from the cap to the rubber.
    const STEPS: [f32; 3] = [0.3, 0.56, 0.82];
    let beat = look.beat.clamp(-1.0, 1.0);
    let body = split(tone.body);
    let scale = pen.at.scale;
    let (ring, cap) = (55.0 + 1.6 * beat, 18.5 + 1.8 * beat);
    let soft = |v: f32| { let v = v.clamp(0.0, 1.0); v * v * (3.0 - 2.0 * v) };
    pen.turned((SPEAKER.0, SPEAKER.1, SPEAKER.2 - EDGE), move |x, y, r| {
        // How much of a disc so wide is seen here.
        let within = |of: f32| ((of - r) * scale + 0.5).clamp(0.0, 1.0);
        let to_lamp = (x * LAMP.0 + y * LAMP.1) / (r + 0.01);
        // Metal: two lights that run across it, and a bright lip on either side.
        let bright = shine(x, y, r, -0.6, -0.8);
        let lip = 1.0 - ((r - 73.4).abs() / 2.6).min(1.0);
        let mut c = grey(46.0 + 96.0 * bright + 42.0 * shine(x, y, r, 0.94, -0.34) + 26.0 * to_lamp + 26.0 * lip);
        let lay = |c: &mut [f32; 3], on: [f32; 3], much: f32| *c = core::array::from_fn(|i| c[i] + (on[i] - c[i]) * much);
        let much = within(70.8);
        if much > 0.0 {
            // The rubber: half a pipe laid round, dark in the two grooves beside it.
            let t = ((r - ring) / (69.4 - ring)).clamp(0.0, 1.0);
            let high = 4.0 * t * (1.0 - t);
            let turn = 2.0 * t - 1.0;
            let lit = (to_lamp * turn).max(0.0);
            let v = 9.0 + high * 15.0 + 34.0 * lit * high + 16.0 * lit * lit * high * high;
            lay(&mut c, grey(v), much);
        }
        let much = within(ring);
        if much > 0.0 {
            // A hollow: lit on the side away from the lamp, and in the shade of its rim on the other.
            let t = ((r - cap) / (ring - cap)).clamp(0.0, 1.0);
            let shade = soft((t - 0.72) / 0.28) * (0.55 + 0.45 * to_lamp);
            let sheen = shine(x, y, r, 0.5, 0.866) * (0.35 + 0.65 * t);
            let mut v = 35.0 + 15.0 * t - 11.0 * to_lamp + 30.0 * sheen - 20.0 * shade;
            for at in STEPS {
                // One side of a step is light and the other dark, each running out softly.
                let off = (t - at) * (ring - cap) / 2.5;
                if off.abs() < 1.0 {
                    let fall = 1.0 - off.abs();
                    v += off * fall * 58.0 * to_lamp;
                }
            }
            // The cap stands before it and throws a shade.
            v *= 1.0 - 0.5 * (1.0 - ((r - cap) / 7.0).clamp(0.0, 1.0));
            lay(&mut c, grey(v), much);
        }
        let much = within(cap);
        if much > 0.0 {
            // A drop of the body's colour, clean as the label of a record. What is heard moves it and never changes its colour.
            let d = r / cap;
            let (hx, hy) = (x / cap + 0.36, y / cap + 0.44);
            let far = root(hx * hx + hy * hy);
            let light = 0.94 + 0.20 * to_lamp * d - 0.20 * d * d * d;
            let spot = soft(1.0 - far / 0.52) * 0.42 + soft(1.0 - far / 0.2) * 0.34;
            let drop = body.map(|c| { let c = (c * light).min(255.0); c + (255.0 - c) * spot });
            lay(&mut c, drop, much);
        }
        c
    });
}

/// The front from near: light across it, and the hollow the speaker sits in.
fn front(p: &mut Paper, at: Place, tone: Tone, is_flat: bool) {
    let (w, h) = (p.w as f32, p.h as f32);
    let body = split(tone.body);
    let (mx, my) = at.at(SPEAKER.0, SPEAKER.1);
    let r = SPEAKER.2 * at.scale;
    for y in 0..p.h {
        // Down the front it goes from a little light to a little shade, as a painted board does.
        let v = y as f32 / h;
        for x in 0..p.w {
            let u = x as f32 / w;
            let (dx, dy) = (x as f32 + 0.5 - mx, y as f32 + 0.5 - my);
            let d = root(dx * dx + dy * dy) - r;
            let to_lamp = (-0.5 * dx - 0.866 * dy) / (d + r + 0.01);
            let s = at.scale;
            // The cut round it: the edge towards the lamp is in the shade, the other one catches the light.
            let bevel = (1.0 - d.max(0.0) / (3.6 * s)).max(0.0);
            // And a wide soft shade that says how deep it sits.
            let deep = (1.0 - d.max(0.0) / (17.0 * s)).max(0.0);
            let across = if is_flat { 0.0 } else { 0.06 * (1.0 - v) + 0.05 * (0.5 - u) - 0.05 * v };
            let light = across - 0.13 * deep * deep - 0.30 * bevel * to_lamp.max(0.0);
            let white = 0.42 * bevel * (-to_lamp).max(0.0) + light.max(0.0);
            let dark = 1.0 + light.min(0.0);
            if is_flat && dark > 0.998 && white < 0.002 {
                // As whoever draws the rest of the front has it.
                p.px[y * p.w + x] = plain(tone.body);
                continue;
            }
            p.px[y * p.w + x] = fine(body.map(|c| { let c = c * dark; (c + (255.0 - c) * white).min(250.0) }), x, y);
        }
    }
    let mut pen = Pen { p, at };
    pen.disc((SPEAKER.0, SPEAKER.1), SPEAKER.2, 0x0b0b0e);
}

/// The speaker by itself on whatever is there; with `bare` the hollow for it first, in a front of one colour.
pub fn alone(p: &mut Paper, at: Place, body: u32, glow: f32, beat: f32, bare: bool) {
    let tone = Tone { ground: body, body, is_dark: false };
    if bare {
        front(p, at, tone, true);
    }
    speaker(&mut Pen { p, at }, tone, Look { glow, beat, ..Look::REST });
}

/// How much of the lamp behind the needle is seen so far from it.
fn lamp(glow: f32, far: f32) -> f32 {
    glow * (0.14 + 0.30 / (1.0 + far * far))
}

fn window(pen: &mut Pen, tone: Tone, look: Look, marks: &[Mark]) {
    let across = |v: f32| SCALE.0 + (v - FROM) / (TO - FROM) * (SCALE.1 - SCALE.0);
    // Past the end of the scale it leans on the edge of the window.
    let x = across(look.at).clamp(SCALE.0 - 9.0, SCALE.1 + 9.0);
    let (s, (left, top)) = (pen.at.scale, pen.at.at(DIAL.0 - DIAL.2 / 2.0 + EDGE, DIAL.1 - DIAL.3 / 2.0 + EDGE));
    let (w, h) = ((DIAL.2 - 2.0 * EDGE) * s, (DIAL.3 - 2.0 * EDGE) * s);
    glass(pen.p, (left, top, w, h), 16.0 * s, tone.body, |u| (lamp(look.glow, (u / s + DIAL.0 - DIAL.2 / 2.0 + EDGE - x) / 26.0), 1.0, 0.0));
    let ink = blend(0x8c8c96, LIGHT, look.glow);
    for i in 0..=40 {
        let at = FROM + i as f32 * 5.0;
        let (is_long, is_middle) = (i % 8 == 0, i % 4 == 0);
        // On a small one only the long ones have room.
        if (s < 0.42 && !is_long) || (s < 0.62 && i % 2 == 1) {
            continue;
        }
        let long = if is_long { 17.0 } else if is_middle { 12.0 } else { 7.0 };
        let colour = blend(DARK, ink, if is_long { 0.95 } else if is_middle { 0.7 } else { 0.42 });
        pen.line((across(at), 128.0), (across(at), 128.0 + long), if is_long { 2.2 } else { 1.3 }, colour);
    }
    pen.line((SCALE.0, 155.0), (SCALE.1, 155.0), 1.4, blend(DARK, ink, 0.32));
    for m in marks.iter().filter(|m| m.at <= TO) {
        let near = (1.0 - (m.at - look.at).abs() / 6.0).clamp(0.0, 1.0);
        pen.disc((across(m.at), 164.0), 2.6 + 1.6 * near, blend(DARK, m.rgb, 0.5 + 0.5 * look.glow.max(near)));
    }
    // The needle hangs before the scale and throws a shade on it.
    pen.line((x + 3.0, 125.0), (x + 3.0, 177.0), 3.0, blend(DARK, 0, 0.5));
    pen.line((x, 124.0), (x, 178.0), 3.4, blend(0xa94a39, NEEDLE, 0.35 + 0.65 * look.glow));
    pen.line((x - 0.8, 125.0), (x - 0.8, 177.0), 1.0, blend(NEEDLE, 0xffffff, 0.45));
}

/// A box with round corners, and light on the upper half as on glass. Down a column only the light from above changes, so
/// `f` is asked once for each: how much of the lamp is seen there, by how much all of it is dimmed, and what is added.
fn glass(p: &mut Paper, (left, top, w, h): (f32, f32, f32, f32), r: f32, tone: u32, f: impl Fn(f32) -> (f32, f32, f32)) {
    let (wide, high) = (p.w as i32, p.h as i32);
    let r = r.min(w / 2.0).min(h / 2.0);
    let tone = split(tone);
    for px in (left as i32).clamp(0, wide)..((left + w) as i32 + 1).clamp(0, wide) {
        let u = px as f32 + 0.5 - left;
        let (lamp, dim, more) = f(u);
        let own = (1.0 - lamp) * dim;
        let add: [f32; 3] = core::array::from_fn(|i| tone[i] * lamp * dim + more + if i == 2 { 3.0 * own } else { 0.0 });
        let qx = (u - w / 2.0).abs() - w / 2.0 + r;
        for py in (top as i32).clamp(0, high)..((top + h) as i32 + 1).clamp(0, high) {
            let v = py as f32 + 0.5 - top;
            let qy = (v - h / 2.0).abs() - h / 2.0 + r;
            let off = if qx > 0.0 && qy > 0.0 { root(qx * qx + qy * qy) - r } else { qx.max(qy) - r };
            let part = (0.5 - off).clamp(0.0, 1.0);
            if part <= 0.0 {
                continue;
            }
            let from_above = (27.0 - v * (12.0 / h)) * own + (15.0 - v * (15.0 / 0.42 / h)).max(0.0);
            let colour = fine(hold(add.map(|c| c + from_above)), px as usize, py as usize);
            let cell = &mut p.px[(py * wide + px) as usize];
            *cell = if part >= 1.0 { colour } else { mix(*cell, colour, (part * 32.0) as u32) };
        }
    }
}

/// Turned metal with a milled edge. The light stays where it is while the knob goes round under it.
fn knob(pen: &mut Pen, at: f32) {
    let turned = turned_at(at);
    let (c, s) = (cos(turned), sin(turned));
    let tiny = 1.0 / pen.at.scale.max(0.2);
    pen.turned((KNOB.0, KNOB.1, KNOB.2 - 2.5), move |x, y, r| {
        let up = -y / (r + 0.01);
        if r > 31.0 {
            // Thirty-six teeth; so small a ring needs no more than their light and shade.
            let tooth = wave((angle(x, y) - turned) * 36.0);
            return grey(58.0 + 30.0 * tooth + 34.0 * up - (r - 31.0) * 2.4);
        }
        if r > 28.6 {
            return grey(150.0 + 90.0 * up);
        }
        marked(metal(x, y, r, up), (x * c + y * s, y * c - x * s), y, tiny)
    });
}
fn turned_at(at: f32) -> f32 {
    (at / crate::tuner::TURN * 360.0) % 360.0
}
/// The face of the knob, which looks the same however it is turned.
fn metal(x: f32, y: f32, r: f32, up: f32) -> f32 {
    104.0 + wave(r * 150.0) * 2.6 + 92.0 * shine(x, y, r, 0.5, -0.866) + 40.0 * shine(x, y, r, 0.94, 0.34) + 8.0 * up
}
/// The mark of the knob goes with it, and so does the hollow for a fingertip: (u, v) is the place as the knob sees it.
fn marked(light: f32, (u, v): (f32, f32), y: f32, tiny: f32) -> [f32; 3] {
    if u.abs() > 7.5 {
        return grey(light);
    }
    let along = v + 21.0 - (v + 21.0).clamp(-4.0, 4.0);
    let mark = (1.7 + tiny * 0.5 - root(u * u + along * along)) / tiny;
    let is_hollow = u * u + (v - 13.0) * (v - 13.0) < 7.5 * 7.5;
    let light = if is_hollow { light - 26.0 + 5.0 * y / 7.5 } else { light };
    over(grey(light), NEEDLE, mark.clamp(0.0, 1.0))
}

// ---------------------------------------------------------------- the fine dial

/// So many dots lie between two tenths in the middle of the drum.
pub const FINE: f32 = 10.0;
/// How far down the stations are, of its height.
pub const MARKS_AT: f32 = 0.36;
/// Where a place on the drum is seen across `w` dots: how far from the left, and how much it looks this way.
pub fn on_drum(w: f32, at: f32, place: f32) -> Option<(f32, f32)> {
    let radius = w * 0.56;
    let turned = (place - at) * FINE / radius * 57.29578;
    (turned.abs() < 63.0).then(|| (w / 2.0 + radius * sin(turned), cos(turned)))
}
/// How many tenths lie between the middle and this place.
pub fn off_drum(w: f32, x: f32) -> f32 {
    let radius = w * 0.56;
    let u = ((x - w / 2.0) / radius).clamp(-0.95, 0.95);
    angle(root(1.0 - u * u), u) / 57.29578 * radius / FINE
}

/// It fills its sheet. The numbers and names on it are written by whoever has letters.
pub fn drum(p: &mut Paper, tone: Tone, at: f32, glow: f32, marks: &[Mark]) {
    drum_bed(p, tone, glow);
    drum_lines(p, at, glow, marks);
}
/// The drum without its lines: it stays as it is while the drum turns.
pub fn drum_bed(p: &mut Paper, tone: Tone, glow: f32) {
    let (w, h) = (p.w as f32, p.h as f32);
    p.fill(DARK);
    p.round(18.0, tone.ground);
    glass(p, (2.0, 2.0, w - 4.0, h - 4.0), 16.0, tone.body, |u| {
        let x = (u + 2.0 - w / 2.0) / (w * 0.56);
        let round = root(1.0 - x * x);
        (lamp(glow, (u + 2.0 - w / 2.0) / 90.0), 0.25 + 0.75 * round, 7.0 * round)
    });
}
/// Over a bed that was just laid anew.
pub fn drum_lines(p: &mut Paper, at: f32, glow: f32, marks: &[Mark]) {
    let (w, h) = (p.w as f32, p.h as f32);
    let ink = blend(0x9c9ca6, LIGHT, glow);
    let foot = h - 9.0;
    let first = (at - 45.0) as i32;
    for tenth in first..first + 92 {
        let Some((x, round)) = on_drum(w, at, tenth as f32) else { continue };
        if !(8.0..w - 8.0).contains(&x) || !(FROM as i32..=TO as i32).contains(&tenth) {
            continue;
        }
        let (long, much, wide) = match tenth % 10 {
            0 => (h * 0.24, 1.0, 2.6),
            5 => (h * 0.18, 0.75, 1.9),
            _ => (h * 0.11, 0.45, 1.4),
        };
        p.line((x, foot - long), (x, foot), wide * (0.4 + 0.6 * round), blend(DARK, ink, much * round * round));
    }
    for m in marks {
        let Some((x, round)) = on_drum(w, at, m.at) else { continue };
        if !(14.0..w - 14.0).contains(&x) {
            continue;
        }
        let near = (1.0 - (m.at - at).abs() / 4.0).clamp(0.0, 1.0);
        p.veil(x, h * MARKS_AT, 9.0 * near + 0.1, m.rgb, 0.35 * near);
        p.disc(x, h * MARKS_AT, 3.4 + 1.4 * near, blend(DARK, m.rgb, round * round));
    }
}

// ---------------------------------------------------------------- what is kept, so that little is drawn

/// Dots of the sheet: from here to there, the last not among them.
#[derive(Clone, Copy, PartialEq, Debug)]
pub struct Area {
    pub x0: i32,
    pub y0: i32,
    pub x1: i32,
    pub y1: i32,
}
impl Area {
    fn around(at: Place, (x, y): (f32, f32), w: f32, h: f32) -> Area {
        let (a, b) = (at.at(x - w / 2.0, y - h / 2.0), at.at(x + w / 2.0, y + h / 2.0));
        Area { x0: a.0 as i32 - 2, y0: a.1 as i32 - 2, x1: b.0 as i32 + 3, y1: b.1 as i32 + 3 }
    }
}

/// The speaker is kept as it looks at these many places on its way out, and on its way in.
const OUT: usize = 10;
const IN: usize = 3;
const STILLS: usize = OUT + IN + 1;
fn still_of(beat: f32) -> usize {
    let beat = beat.clamp(-1.0, 1.0);
    if beat >= 0.0 { (beat * OUT as f32 + 0.5) as usize } else { [0, OUT + 1, OUT + 2, OUT + 3][(-beat * IN as f32 + 0.5) as usize] }
}
fn beat_of(still: usize) -> f32 {
    if still <= OUT { still as f32 / OUT as f32 } else { -((still - OUT) as f32) / IN as f32 }
}

/// What lies in the room it is given: the speaker's stills, and what of the knob does not turn. For one place, on one
/// sheet; with another tone it draws the stills again by itself.
#[derive(Clone, Copy)]
pub struct Stock {
    tone: Tone,
    glow: i32,
    have: u32,
    has_knob: bool,
    /// The still that is on the sheet.
    shown: usize,
}
impl Stock {
    pub const NEW: Stock = Stock { tone: Tone { ground: 0, body: 0, is_dark: false }, glow: -1, have: 0, has_knob: false, shown: usize::MAX };

    /// All of it on a new sheet, as draw() does.
    pub fn draw(&mut self, p: &mut Paper, at: Place, tone: Tone, look: Look, marks: &[Mark], room: &mut [u16]) {
        Stock::stand(p, at, tone, look);
        self.wake(p, at, tone, look, marks, room);
    }
    /// The first half of draw(): what stands still, and the antenna. It is the same for the same place, tone and sway,
    /// so who has it already may lay that on the sheet instead.
    pub fn stand(p: &mut Paper, at: Place, tone: Tone, look: Look) {
        still(p, at, tone, look);
    }
    /// The other half, on a sheet where that is.
    pub fn wake(&mut self, p: &mut Paper, at: Place, tone: Tone, look: Look, marks: &[Mark], room: &mut [u16]) {
        self.shown = usize::MAX;
        let nowhere = Look { at: -1.0, glow: -1.0, keys: [-1.0; 2], ..look };
        self.turn(p, at, tone, (nowhere, look), marks, room, false);
    }

    fn side(r: f32, at: Place) -> usize {
        (2.0 * r * at.scale) as usize + 8
    }
    /// So many dots of room it needs.
    pub fn room(at: Place) -> usize {
        let (s, k) = (Stock::side(SPEAKER.2, at), Stock::side(KNOB.2, at));
        s * s * STILLS + k * k * 2
    }

    /// Brings the sheet from `was` to `look`, but for the antenna, and tells what changed: the speaker, the window,
    /// the knob, the two keys. While it `hurries`, the speaker makes do with a still that is there.
    pub fn turn(&mut self, p: &mut Paper, at: Place, tone: Tone, (was, look): (Look, Look), marks: &[Mark], room: &mut [u16], hurries: bool) -> [Option<Area>; 4] {
        let mut touched = [None; 4];
        if room.len() < Stock::room(at) {
            live(p, at, tone, look, marks);
            return [Some(Area { x0: 0, y0: 0, x1: p.w as i32, y1: p.h as i32 }), None, None, None];
        }
        let side = Stock::side(SPEAKER.2, at);
        let (stills, cells) = room.split_at_mut(side * side * STILLS);
        if self.speaker(p, at, tone, look, stills, hurries) {
            touched[0] = Some(Area::around(at, (SPEAKER.0, SPEAKER.1), 2.0 * SPEAKER.2, 2.0 * SPEAKER.2));
        }
        if at.near {
            return touched;
        }
        let mut pen = Pen { p, at };
        if look.at != was.at || look.glow != was.glow {
            window(&mut pen, tone, look, marks);
            touched[1] = Some(Area::around(at, (DIAL.0, DIAL.1), DIAL.2, DIAL.3));
        }
        if look.at != was.at {
            self.knob(&mut pen, look.at, cells);
            touched[2] = Some(Area::around(at, (KNOB.0, KNOB.1), 2.0 * KNOB.2, 2.0 * KNOB.2));
        }
        if look.keys != was.keys {
            keys(&mut pen, look);
            touched[3] = Some(Area::around(at, ((KEYS[0] + KEYS[1]) / 2.0, KEY.0), KEYS[1] - KEYS[0] + KEY.1, KEY.2 + 4.0));
        }
        touched
    }

    /// Did it change?
    fn speaker(&mut self, p: &mut Paper, at: Place, tone: Tone, look: Look, stills: &mut [u16], hurries: bool) -> bool {
        const LIGHTS: f32 = 4.0;
        let glow = (look.glow * LIGHTS + 0.5) as i32;
        if tone != self.tone || (glow != self.glow && !(hurries && self.have != 0)) {
            (self.tone, self.glow, self.have, self.shown) = (tone, glow, 0, usize::MAX);
        }
        let mut still = still_of(look.beat);
        if hurries && self.have != 0 {
            still = (0..STILLS).filter(|i| self.have >> i & 1 != 0).min_by_key(|&i| ((beat_of(i) - look.beat).abs() * 100.0) as i32).unwrap_or(still);
        }
        if still == self.shown {
            return false;
        }
        let side = Stock::side(SPEAKER.2, at);
        let (mx, my) = at.at(SPEAKER.0, SPEAKER.1);
        let reach = (SPEAKER.2 - EDGE) * at.scale;
        // Its pattern of steps has to go on as on the sheet: so it is moved by whole fours.
        let corner = |m: f32| ((m - reach) as i32 - 2).max(0) & !3;
        let (left, top) = (corner(mx), corner(my));
        let from = &mut stills[side * side * still..][..side * side];
        if self.have >> still & 1 == 0 {
            let mut own = Paper { px: from, w: side, h: side };
            own.fill(DARK);
            let moved = Place { x: at.x - left as f32, y: at.y - top as f32, ..at };
            speaker(&mut Pen { p: &mut own, at: moved }, tone, Look { glow: self.glow as f32 / LIGHTS, beat: beat_of(still), ..look });
            self.have |= 1 << still;
        }
        self.shown = still;
        for y in 0..side as i32 {
            let dy = (top + y) as f32 + 0.5 - my;
            let half = (reach + 0.5) * (reach + 0.5) - dy * dy;
            if half <= 0.0 || top + y >= p.h as i32 {
                continue;
            }
            let half = root(half);
            let (a, b) = ((mx - half + 0.5) as i32, ((mx + half + 0.5) as i32).min(p.w as i32).min(left + side as i32));
            let a = a.max(left);
            if a < b {
                let to = ((top + y) * p.w as i32 + a) as usize;
                let n = (b - a) as usize;
                p.px[to..to + n].copy_from_slice(&from[y as usize * side + (a - left) as usize..][..n]);
            }
        }
        true
    }

    /// The same knob as `knob` draws, from what was found out about each of its dots once: how light it is, where on the
    /// round of a tooth, how much of it is there, and what it belongs to.
    fn knob(&mut self, pen: &mut Pen, at: f32, cells: &mut [u16]) {
        const NONE: u16 = 0;
        const TEETH: u16 = 1;
        const RIM: u16 = 2;
        let (s, (mx, my)) = (pen.at.scale, pen.at.at(KNOB.0, KNOB.1));
        let (side, reach) = (Stock::side(KNOB.2, pen.at), (KNOB.2 - 2.5) * s);
        let (left, top) = ((mx - reach) as i32 - 2, (my - reach) as i32 - 2);
        let place = |i: usize| ((left + (i % side) as i32) as f32 + 0.5 - mx, (top + (i / side) as i32) as f32 + 0.5 - my);
        if !self.has_knob {
            self.has_knob = true;
            for (i, cell) in cells.chunks_exact_mut(2).take(side * side).enumerate() {
                let (dx, dy) = place(i);
                let part = (reach + 0.5 - root(dx * dx + dy * dy)).clamp(0.0, 1.0);
                let (x, y) = (dx / s, dy / s);
                let r = root(x * x + y * y);
                let up = -y / (r + 0.01);
                let (what, light, phase) = if part <= 0.0 {
                    (NONE, 0.0, 0.0)
                } else if r > 31.0 {
                    let turn = angle(x, y) / 10.0 + 36.0;
                    (TEETH, 58.0 + 34.0 * up - (r - 31.0) * 2.4, (turn - turn as i32 as f32) * 256.0)
                } else if r > 28.6 {
                    (RIM, 150.0 + 90.0 * up, 0.0)
                } else {
                    (RIM + 1, metal(x, y, r, up), 0.0)
                };
                cell[0] = light.clamp(0.0, 255.0) as u16 | (phase as u16 & 255) << 8;
                cell[1] = (part * 32.0) as u16 | what << 8;
            }
        }
        let turned = turned_at(at);
        let (c, n) = (cos(turned), sin(turned));
        let tiny = 1.0 / s.max(0.2);
        let shift = turned / 10.0;
        let shift = (shift - shift as i32 as f32) * 256.0;
        let teeth: [i16; 256] = core::array::from_fn(|i| (30.0 * wave((i as f32 - shift) * (360.0 / 256.0))) as i16);
        let (w, h) = (pen.p.w as i32, pen.p.h as i32);
        for (i, cell) in cells.chunks_exact(2).take(side * side).enumerate() {
            let what = cell[1] >> 8;
            let (px, py) = (left + (i % side) as i32, top + (i / side) as i32);
            if what == NONE || px < 0 || py < 0 || px >= w || py >= h {
                continue;
            }
            let light = (cell[0] & 255) as f32;
            let colour = match what {
                TEETH => grey(light + teeth[(cell[0] >> 8) as usize] as f32),
                RIM => grey(light),
                _ => {
                    let (dx, dy) = place(i);
                    let (x, y) = (dx / s, dy / s);
                    marked(light, (x * c + y * n, y * c - x * n), y, tiny)
                }
            };
            let colour = fine(hold(colour), px as usize, py as usize);
            let (to, part) = (&mut pen.p.px[(py * w + px) as usize], (cell[1] & 255) as u32);
            *to = if part >= 32 { colour } else { mix(*to, colour, part) };
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const TONE: Tone = Tone { ground: 0xffffff, body: 0xffc23d, is_dark: false };
    const MARKS: [Mark; 4] = [Mark { at: 891.0, rgb: 0xb9c8f0 }, Mark { at: 959.0, rgb: 0xffc23d }, Mark { at: 973.0, rgb: 0xb9c8f0 }, Mark { at: 1100.0, rgb: 0xf4b6c2 }];

    #[test]
    fn it_stays_in_its_box_at_any_size() {
        for (w, h) in [(440, 316), (120, 90), (60, 200), (3, 2)] {
            let mut px = vec![0x1234; w * h];
            let mut p = Paper { px: &mut px, w, h };
            draw(&mut p, Place::within(0.0, 0.0, w as f32, h as f32), TONE, Look { at: 9999.0, glow: 1.0, beat: 9.0, sway: 80.0, keys: [1.0, 0.0] }, &MARKS);
            drum(&mut p, TONE, 973.0, 1.0, &MARKS);
        }
    }

    /// What moves has to cover what it was before, or it would leave a trail.
    #[test]
    fn it_leaves_no_trail() {
        for scale in [1.0, 0.7, 0.33] {
            let (w, h) = ((W * scale) as usize, (H * scale) as usize);
            let at = Place { x: 0.0, y: 0.0, scale, near: false };
            let still = Look { at: 973.0, ..Look::REST };
            let (mut one, mut two) = (vec![0xffff; w * h], vec![0xffff; w * h]);
            draw(&mut Paper { px: &mut one, w, h }, at, TONE, still, &MARKS);
            let mut p = Paper { px: &mut two, w, h };
            draw(&mut p, at, TONE, Look { at: 890.0, glow: 1.0, beat: 1.0, sway: -9.0, keys: [1.0; 2] }, &MARKS);
            for _ in 0..4 {
                rod(&mut p, at, TONE, 0.0);
                live(&mut p, at, TONE, still, &MARKS);
            }
            // The soft edges are laid twice and come out a shade harder; nothing else may differ.
            let far = |a: u16, b: u16| (a >> 11).abs_diff(b >> 11).max((a & 31).abs_diff(b & 31)).max((a >> 6 & 31).abs_diff(b >> 6 & 31));
            let off = one.iter().zip(&two).filter(|(a, b)| far(**a, **b) > 12).count();
            assert!(off * 400 < w * h, "{off} of {}", w * h);
        }
    }

    /// What is brought there step by step looks like what is drawn there at once.
    #[test]
    fn its_stock_draws_the_same() {
        let far = |a: u16, b: u16| (a >> 11).abs_diff(b >> 11).max((a & 31).abs_diff(b & 31)).max((a >> 6 & 31).abs_diff(b >> 6 & 31));
        for (scale, x, y) in [(1.0, 0.0, 0.0), (0.823, 0.0, 0.4), (0.7, 5.5, 3.2), (0.33, 1.0, 9.0), (0.2, 0.0, 0.0)] {
            let (w, h) = ((W * scale) as usize + 12, (H * scale) as usize + 12);
            let at = Place { x, y, scale, near: false };
            let mut px = vec![0xffff; w * h];
            let mut room = vec![0; Stock::room(at)];
            let mut stock = Stock::NEW;
            let mut was = Look { at: 890.0, ..Look::REST };
            stock.draw(&mut Paper { px: &mut px, w, h }, at, TONE, was, &MARKS, &mut room);
            for (i, (to, glow, beat, key)) in [(890.0, 0.0, 0.0, 0.0), (931.0, 1.0, 0.4, 1.0), (973.0, 1.0, 1.0, 0.0), (1004.7, 0.5, -1.0, 0.0), (1100.0, 1.0, 0.0, 0.4), (890.0, 0.0, 0.7, 0.0)].into_iter().enumerate() {
                let tone = Tone { body: if i > 3 { 0x9fd3c7 } else { TONE.body }, ..TONE };
                let look = Look { at: to, glow, beat, sway: 0.0, keys: [key, 0.0] };
                if i == 4 {
                    px.fill(0xffff);
                    draw(&mut Paper { px: &mut px, w, h }, at, tone, was, &MARKS);
                }
                let before = px.clone();
                let touched = stock.turn(&mut Paper { px: &mut px, w, h }, at, tone, (was, look), &MARKS, &mut room, false);
                // Nothing changes that it does not tell of.
                for (n, _) in before.iter().zip(&px).enumerate().filter(|(_, (a, b))| a != b) {
                    let (x, y) = ((n % w) as i32, (n / w) as i32);
                    assert!(touched.iter().flatten().any(|a| (a.x0..a.x1).contains(&x) && (a.y0..a.y1).contains(&y)), "{scale} step {i}: {x} {y}");
                }
                let mut fresh = vec![0xffff; w * h];
                draw(&mut Paper { px: &mut fresh, w, h }, at, tone, look, &MARKS);
                let off = fresh.iter().zip(&px).filter(|(a, b)| far(**a, **b) > 4).count();
                assert!(off * 200 < w * h, "{scale} step {i}: {off} of {}", w * h);
                was = look;
            }
            // In a hurry it takes what is there.
            let have = stock.have;
            stock.turn(&mut Paper { px: &mut px, w, h }, at, stock.tone, (was, Look { beat: 0.31, ..was }), &MARKS, &mut room, true);
            assert_eq!(stock.have, have);
        }
    }

    #[test]
    fn a_wave_is_a_sine() {
        for i in -900..900 {
            assert!((wave(i as f32) - sin(i as f32)).abs() < 0.002, "{i}");
        }
    }

    #[test]
    fn a_finger_finds_its_parts() {
        let at = Place { x: 10.0, y: 20.0, scale: 0.8, near: false };
        let on = |x: f32, y: f32| at.part(10.0 + x * 0.8, 20.0 + y * 0.8);
        assert_eq!(on(118.0, 196.0), Some(Part::Speaker));
        assert_eq!(on(366.0, 243.0), Some(Part::Knob));
        assert_eq!((on(246.0, 244.0), on(296.0, 244.0)), (Some(Part::Back), Some(Part::Next)));
        assert_eq!((on(300.0, 150.0), on(300.0, 30.0), on(10.0, 280.0)), (Some(Part::Window), Some(Part::Rod), Some(Part::Body)));
        assert_eq!(on(-60.0, 150.0), None);
        assert!((at.read(10.0 + 315.0 * 0.8) - 980.0).abs() < 0.1);
    }

    #[test]
    fn the_drum_is_read_where_it_is_drawn() {
        for off in [-14.0, -3.0, 0.0, 7.0, 15.0] {
            let (x, _) = on_drum(362.0, 973.0, 973.0 + off).unwrap();
            assert!((off_drum(362.0, x) - off).abs() < 0.05, "{off}");
        }
    }

    /// PAPER=<folder> cargo test radio
    #[test]
    fn a_sheet_to_look_at() {
        let Ok(to) = std::env::var("PAPER") else { return };
        let (w, h) = (1140, 690);
        let mut px = vec![0xffff; w * h];
        let mut put = |x: usize, y: usize, (sw, sh): (usize, usize), f: &dyn Fn(&mut Paper)| {
            let mut s = vec![0xffff; sw * sh];
            f(&mut Paper { px: &mut s, w: sw, h: sh });
            for (i, row) in s.chunks_exact(sw).enumerate() {
                px[(y + i) * w + x..][..sw].copy_from_slice(row);
            }
        };
        let look = Look { at: 973.0, glow: 1.0, beat: 0.6, sway: 0.0, keys: [0.0, 1.0] };
        let whole = |s: f32| ((W * s) as usize, (H * s) as usize);
        put(10, 10, whole(1.0), &|p| draw(p, Place { x: 0.0, y: 0.0, scale: 1.0, near: false }, TONE, look, &MARKS));
        put(480, 10, whole(0.6), &|p| draw(p, Place { x: 0.0, y: 0.0, scale: 0.6, near: false }, Tone { body: 0xf4b6c2, ..TONE }, Look { sway: 5.0, ..Look::REST }, &MARKS));
        put(780, 10, whole(0.35), &|p| draw(p, Place { x: 0.0, y: 0.0, scale: 0.35, near: false }, Tone { body: 0x9fd3c7, ..TONE }, look, &MARKS));
        put(480, 230, (362, 96), &|p| drum(p, TONE, 973.0, 1.0, &MARKS));
        put(480, 340, (440, 96), &|p| drum(p, Tone { body: 0x9fd3c7, ..TONE }, 962.4, 0.0, &MARKS));
        // From near: at rest, and while it is heard.
        for (i, (side, body, beat)) in [(216, 0xffc23d, 0.0), (216, 0xf79ab0, 0.8), (216, 0x9fd3c7, -1.0), (132, 0xffc23d, 0.0), (96, 0xf79ab0, 0.4)].into_iter().enumerate() {
            put(10 + i * 224, 460, (side, side), &|p| {
                let (at, tone) = (Place::near(side as f32 / 2.0, side as f32 / 2.0, side as f32 * 0.44), Tone { body, ..TONE });
                draw(p, at, tone, Look { glow: beat, beat, ..look }, &MARKS);
            });
        }
        let mut file = format!("P6 {w} {h} 255\n").into_bytes();
        px.iter().for_each(|c| file.extend([(c >> 11 << 3) as u8, (c >> 5 << 2) as u8, (c << 3) as u8]));
        std::fs::write(format!("{to}/radio.ppm"), file).unwrap();
    }
}
