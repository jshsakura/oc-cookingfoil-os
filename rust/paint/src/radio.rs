//! A portable radio, drawn at any size in the tone of the theme, and the fine dial that belongs to it: a drum with a line
//! for every tenth of a megahertz. What stands still is drawn once; the speaker, the window, the knob and the antenna are
//! drawn over it again and again.

use crate::paper::Paper;
use crate::vinyl::{angle, cos, fine, mix, over, root, sin, split};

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
}
impl Place {
    /// As large as fits in a box, in its middle.
    pub fn within(x: f32, y: f32, w: f32, h: f32) -> Place {
        let scale = (w / W).min(h / H);
        Place { x: x + (w - W * scale) / 2.0, y: y + (h - H * scale) / 2.0, scale }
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
    live(p, at, tone, look, marks);
}

/// The antenna swings on its own: only the rows above the body are drawn again.
pub fn rod(p: &mut Paper, at: Place, tone: Tone, sway: f32) {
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
}

/// What moves, but for the antenna. It covers what was there.
pub fn live(p: &mut Paper, at: Place, tone: Tone, look: Look, marks: &[Mark]) {
    let mut pen = Pen { p, at };
    speaker(&mut pen, tone, look);
    window(&mut pen, tone, look, marks);
    knob(&mut pen, look.at);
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

/// A cone of paper in a ring of rubber, under a lamp from above.
fn speaker(pen: &mut Pen, tone: Tone, look: Look) {
    let beat = look.beat.clamp(-1.0, 1.0);
    let body = split(tone.body);
    let (ring, cap) = (56.0 + 1.5 * beat, 19.0 + 1.6 * beat);
    pen.turned((SPEAKER.0, SPEAKER.1, SPEAKER.2 - EDGE), |x, y, r| {
        let up = -y / (r + 0.01);
        if r > 70.0 {
            // A ring of the body's own colour holds it.
            let v = 0.50 + 0.22 * up + 0.4 * shine(x, y, r, 0.6, -0.8);
            return body.map(|c| c * v);
        }
        if r > ring {
            // The rubber bulges, and more so when it is pushed.
            let t = (r - ring) / (70.0 - ring);
            let round = 4.0 * t * (1.0 - t);
            let slope = 1.0 - 2.0 * t;
            return grey(24.0 + round * (16.0 + 14.0 * beat) - slope * up * 26.0 * (1.0 + 0.6 * beat));
        }
        if r > cap {
            let t = (r - cap) / (ring - cap);
            // Fine ribs, which go flat towards the rim. It is a hollow: lit on the side away from the lamp.
            let rib = sin(r * 72.0 - 200.0 * beat) * 3.4 * (1.0 - 0.5 * t);
            let v = 44.0 + 22.0 * t + rib - up * 20.0 + 34.0 * shine(x, y, r, 0.38, -0.925) * (0.5 + 0.5 * t);
            return grey(v * (1.0 + 0.16 * beat));
        }
        // The cap: a drop of the body's colour that lights up with what is heard.
        let (hx, hy) = (x + cap * 0.32, y + cap * 0.38);
        let far = root(hx * hx + hy * hy) / cap;
        let light = 0.40 + 0.22 * look.glow + 0.38 * beat.max(0.0) - 0.26 * far + if far < 0.3 { (0.3 - far) * 1.6 } else { 0.0 };
        body.map(|c| c * light + 26.0 * (0.3 - far).max(0.0) * 3.0)
    });
}

/// How bright the glass is at this place: a lamp behind the needle.
fn lit(tone: u32, glow: f32, far: f32, down: f32) -> [f32; 3] {
    let lamp = glow * (0.14 + 0.30 / (1.0 + far * far));
    over(grey(15.0 + 12.0 * (1.0 - down)), tone, lamp)
}

fn window(pen: &mut Pen, tone: Tone, look: Look, marks: &[Mark]) {
    let across = |v: f32| SCALE.0 + (v - FROM) / (TO - FROM) * (SCALE.1 - SCALE.0);
    // Past the end of the scale it leans on the edge of the window.
    let x = across(look.at).clamp(SCALE.0 - 9.0, SCALE.1 + 9.0);
    let (s, (left, top)) = (pen.at.scale, pen.at.at(DIAL.0 - DIAL.2 / 2.0 + EDGE, DIAL.1 - DIAL.3 / 2.0 + EDGE));
    let (w, h) = ((DIAL.2 - 2.0 * EDGE) * s, (DIAL.3 - 2.0 * EDGE) * s);
    glass(pen.p, (left, top, w, h), 16.0 * s, |u, v| lit(tone.body, look.glow, (u / s + DIAL.0 - DIAL.2 / 2.0 + EDGE - x) / 26.0, v / h));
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

/// A box with round corners, each of its dots by itself, and light on the upper half as on glass.
fn glass(p: &mut Paper, (left, top, w, h): (f32, f32, f32, f32), r: f32, f: impl Fn(f32, f32) -> [f32; 3]) {
    let (wide, high) = (p.w as i32, p.h as i32);
    let r = r.min(w / 2.0).min(h / 2.0);
    for py in (top as i32).clamp(0, high)..((top + h) as i32 + 1).clamp(0, high) {
        for px in (left as i32).clamp(0, wide)..((left + w) as i32 + 1).clamp(0, wide) {
            let (u, v) = (px as f32 + 0.5 - left, py as f32 + 0.5 - top);
            let (qx, qy) = ((u - w / 2.0).abs() - w / 2.0 + r, (v - h / 2.0).abs() - h / 2.0 + r);
            let off = if qx > 0.0 && qy > 0.0 { root(qx * qx + qy * qy) - r } else { qx.max(qy) - r };
            let part = (0.5 - off).clamp(0.0, 1.0);
            if part <= 0.0 {
                continue;
            }
            let mut c = f(u, v);
            let sheen = 1.0 - v / (h * 0.42);
            if sheen > 0.0 {
                c = c.map(|c| c + 15.0 * sheen);
            }
            let colour = fine(hold(c), px as usize, py as usize);
            let cell = &mut p.px[(py * wide + px) as usize];
            *cell = if part >= 1.0 { colour } else { mix(*cell, colour, (part * 32.0) as u32) };
        }
    }
}

/// Turned metal with a milled edge. The light stays where it is while the knob goes round under it.
fn knob(pen: &mut Pen, at: f32) {
    let turned = (at / crate::tuner::TURN * 360.0) % 360.0;
    let (c, s) = (cos(turned), sin(turned));
    let tiny = 1.0 / pen.at.scale.max(0.2);
    pen.turned((KNOB.0, KNOB.1, KNOB.2 - 2.5), move |x, y, r| {
        let up = -y / (r + 0.01);
        if r > 31.0 {
            // Thirty-six teeth; so small a ring needs no more than their light and shade.
            let tooth = sin((angle(x, y) - turned) * 36.0);
            return grey(58.0 + 30.0 * tooth + 34.0 * up - (r - 31.0) * 2.4);
        }
        if r > 28.6 {
            return grey(150.0 + 90.0 * up);
        }
        // The mark of the knob goes with it, and so does the hollow for a fingertip.
        let (u, v) = (x * c + y * s, y * c - x * s);
        let mark = (1.7 + tiny * 0.5 - root(u * u + (v + 21.0 - (v + 21.0).clamp(-4.0, 4.0)) * (v + 21.0 - (v + 21.0).clamp(-4.0, 4.0)))) / tiny;
        let ring = sin(r * 150.0) * 2.6;
        let light = 104.0 + ring + 92.0 * shine(x, y, r, 0.5, -0.866) + 40.0 * shine(x, y, r, 0.94, 0.34) + 8.0 * up;
        let hollow = root(u * u + (v - 13.0) * (v - 13.0));
        let light = if hollow < 7.5 { light - 26.0 + 5.0 * y / 7.5 } else { light };
        over(grey(light), NEEDLE, mark.clamp(0.0, 1.0))
    });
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
    let (w, h) = (p.w as f32, p.h as f32);
    p.fill(tone.ground);
    p.tile(w / 2.0, h / 2.0, w, h, 18.0, 0.0, DARK);
    glass(p, (2.0, 2.0, w - 4.0, h - 4.0), 16.0, |u, v| {
        let x = (u + 2.0 - w / 2.0) / (w * 0.56);
        let round = root(1.0 - x * x);
        lit(tone.body, glow, (u + 2.0 - w / 2.0) / 90.0, v / h).map(|c| c * (0.25 + 0.75 * round) + 7.0 * round)
    });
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
            let at = Place { x: 0.0, y: 0.0, scale };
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

    #[test]
    fn a_finger_finds_its_parts() {
        let at = Place { x: 10.0, y: 20.0, scale: 0.8 };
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
        let (w, h) = (960, 450);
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
        put(10, 10, whole(1.0), &|p| draw(p, Place { x: 0.0, y: 0.0, scale: 1.0 }, TONE, look, &MARKS));
        put(480, 10, whole(0.6), &|p| draw(p, Place { x: 0.0, y: 0.0, scale: 0.6 }, Tone { body: 0xf4b6c2, ..TONE }, Look { sway: 5.0, ..Look::REST }, &MARKS));
        put(780, 10, whole(0.35), &|p| draw(p, Place { x: 0.0, y: 0.0, scale: 0.35 }, Tone { body: 0x9fd3c7, ..TONE }, look, &MARKS));
        put(480, 230, (362, 96), &|p| drum(p, TONE, 973.0, 1.0, &MARKS));
        put(480, 340, (440, 96), &|p| drum(p, Tone { body: 0x9fd3c7, ..TONE }, 962.4, 0.0, &MARKS));
        let mut file = format!("P6 {w} {h} 255\n").into_bytes();
        px.iter().for_each(|c| file.extend([(c >> 11 << 3) as u8, (c >> 5 << 2) as u8, (c << 3) as u8]));
        std::fs::write(format!("{to}/radio.ppm"), file).unwrap();
    }
}
