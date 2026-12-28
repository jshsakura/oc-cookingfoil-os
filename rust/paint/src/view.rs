//! Two large pictures for the stage of the home: a view that goes with the hour and the weather, and the planets
//! where they stand today. Like those in play.rs they are told the time and the finger, and nothing else moves them.

use crate::paper::Paper;
use crate::play::{chance, Hand};
use crate::vinyl::{cos, mix, over, plain, root, sin, split};

#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Sky { Clear, Cloudy, Fog, Rain, Snow, Storm }

/// What the view is told of the day.
#[derive(Clone, Copy)]
pub struct Day {
    /// 0 to 24, and when the sun comes and goes.
    pub hour: f32,
    pub rise: f32,
    pub set: f32,
    pub sky: Sky,
    pub wind: f32,
    /// Of a turn after new, as in Paper::moon.
    pub moon: f32,
}

/// What is left of `v` after whole rounds of `by`, never below zero.
fn around(v: f32, by: f32) -> f32 {
    let left = v % by;
    if left < 0.0 { left + by } else { left }
}

fn blend(a: u32, b: u32, much: f32) -> u32 {
    let c = over(split(a), b, much.clamp(0.0, 1.0));
    (c[0] as u32) << 16 | (c[1] as u32) << 8 | c[2] as u32
}

/// Head and foot of the sky, and how much light there is, for how far the sun is above the ground in hours.
fn light(up: f32) -> (u32, u32, f32) {
    const AT: [(f32, u32, u32, f32); 6] = [
        (-1.4, 0x0b1026, 0x27305a, 0.0), (-0.4, 0x2c2f66, 0xd97b6c, 0.25), (0.3, 0x5d7fc4, 0xffb27a, 0.6),
        (1.2, 0x5fa8e6, 0xffe2b8, 0.9), (2.5, 0x4a9fe8, 0xcdeaf8, 1.0), (24.0, 0x3f97e6, 0xc2e6f8, 1.0),
    ];
    if up <= AT[0].0 {
        return (AT[0].1, AT[0].2, AT[0].3);
    }
    for pair in AT.windows(2) {
        let (a, b) = (pair[0], pair[1]);
        if up < b.0 {
            let t = (up - a.0) / (b.0 - a.0);
            return (blend(a.1, b.1, t), blend(a.2, b.2, t), a.3 + (b.3 - a.3) * t);
        }
    }
    (AT[5].1, AT[5].2, 1.0)
}

/// Everything under a line of hills. `at` gives how high it is at x.
fn hills(p: &mut Paper, head: u32, foot: u32, at: impl Fn(f32) -> f32) {
    const MOST: usize = 1024;
    let mut line = [0u16; MOST];
    let (w, h) = (p.w.min(MOST), p.h);
    let mut first = h;
    for (x, y) in line.iter_mut().enumerate().take(w) {
        *y = at(x as f32).clamp(0.0, h as f32) as u16;
        first = first.min(*y as usize);
    }
    let from = split(head);
    for y in first..h {
        let c = over(from, foot, (y - first) as f32 / (h - first).max(1) as f32);
        let c = plain((c[0] as u32) << 16 | (c[1] as u32) << 8 | c[2] as u32);
        for (cell, &top) in p.px[y * p.w..y * p.w + w].iter_mut().zip(&line) {
            if y >= top as usize {
                *cell = c;
            }
        }
    }
}

fn cloud(p: &mut Paper, x: f32, y: f32, size: f32, rgb: u32, much: f32) {
    for (dx, dy, r) in [(-1.0, 0.12, 0.55), (-0.35, -0.2, 0.72), (0.4, -0.08, 0.62), (1.0, 0.16, 0.46)] {
        p.oval(x + dx * size, y + dy * size, r * size * 1.15, r * size * 0.62, rgb, much);
    }
}

fn tree(p: &mut Paper, x: f32, foot: f32, size: f32, lean: f32, rgb: u32, bark: u32) {
    p.line((x, foot), (x + lean * 0.4, foot - size * 0.9), size * 0.14, bark);
    for (up, wide) in [(0.75, 0.42), (1.05, 0.36), (1.32, 0.24)] {
        p.disc(x + lean * up, foot - size * up, size * wide, rgb);
    }
}

pub fn view(p: &mut Paper, day: &Day, hand: &Hand, s: f32) {
    let (w, h) = (p.w as f32, p.h as f32);
    let up = (day.hour - day.rise).min(day.set - day.hour);
    let (mut head, mut foot, lit) = light(up);
    let gray = match day.sky { Sky::Clear => 0.0, Sky::Cloudy => 0.3, Sky::Snow => 0.45, Sky::Fog => 0.5, Sky::Rain => 0.55, Sky::Storm => 0.7 };
    let dull = blend(0x1a1f30, 0xa7b2bf, lit);
    head = blend(head, dull, gray);
    foot = blend(foot, dull, gray * 0.8);
    p.fade(head, foot);
    let unit = w.min(h * 1.3) / 460.0;

    if lit < 0.5 && gray < 0.6 {
        let much = (1.0 - lit * 2.0) * (1.0 - gray);
        for i in 0..46 {
            let twinkle = 0.55 + 0.45 * sin(s * (40.0 + 60.0 * chance(i + 9)) + 360.0 * chance(i));
            p.veil(w * chance(i + 300), h * 0.62 * chance(i + 700), (0.8 + 1.3 * chance(i + 40)) * unit.max(0.7), 0xffffff, much * twinkle);
        }
        // Now and then one falls; a finger calls one at once.
        let (since, from) = if hand.age < 1.2 { (hand.age, (hand.x, hand.y)) } else {
            let n = (s / 11.0) as u32;
            (s % 11.0, (w * (0.25 + 0.6 * chance(n + 5)), h * 0.3 * chance(n + 6)))
        };
        if since < 0.7 {
            let t = since / 0.7;
            let (x, y) = (from.0 - 170.0 * unit * t, from.1 + 90.0 * unit * t);
            let long = 60.0 * unit * (1.0 - t);
            p.line((x, y), (x + long, y - long * 0.53), 2.4 * unit, 0xfff4d0);
        }
    }

    // The sun and the moon go the same way over the hills.
    let along = |from: f32, long: f32| around(day.hour - from, 24.0) / long.max(1.0);
    let (sun, moon) = (along(day.rise, day.set - day.rise), along(day.set, 24.0 - day.set + day.rise));
    let path = |t: f32| (w * (0.1 + 0.8 * t), h * (0.6 - 0.46 * sin(180.0 * t)));
    if (0.0..=1.0).contains(&sun) && gray < 0.4 {
        let (x, y) = path(sun);
        let warm = blend(0xff9d5c, 0xffe08a, up);
        for i in 0..3 {
            p.veil(x, y, (30.0 + 22.0 * i as f32 + 3.0 * sin(s * 50.0)) * unit, blend(warm, 0xffffff, 0.75 * (up / 2.0).clamp(0.0, 1.0)), 0.15);
        }
        p.disc(x, y, 27.0 * unit, blend(warm, 0xfff6d8, 0.4));
    } else if (0.0..=1.0).contains(&moon) && gray < 0.6 {
        let (x, y) = path(moon);
        p.veil(x, y, 44.0 * unit, 0xdfe6ff, 0.10);
        p.moon(x, y, 22.0 * unit, day.moon, 0xf3efdc, blend(head, 0x000000, 0.12));
    }

    let gust = s * (5.0 + day.wind * 0.9) + hand.turn * 60.0;
    let count = match day.sky { Sky::Clear => 3, Sky::Cloudy | Sky::Fog => 7, _ => 9 };
    let white = blend(blend(0x39415f, 0xffffff, lit), dull, gray * 0.9);
    for i in 0..count {
        let size = (42.0 + 44.0 * chance(i * 7 + 1)) * unit;
        let room = w + size * 5.0;
        let x = around(chance(i * 7 + 2) * room + gust * (0.5 + chance(i * 7 + 3)) * unit, room) - size * 2.5;
        cloud(p, x, h * (0.08 + 0.3 * chance(i * 7 + 4)), size, white, if day.sky == Sky::Clear { 0.92 } else { 0.95 });
    }

    if lit > 0.5 && !matches!(day.sky, Sky::Rain | Sky::Storm) {
        // Birds keep away from a finger.
        for i in 0..5 {
            let i_f = i as f32;
            let x = around(w * 0.2 * i_f + s * (17.0 + 3.0 * i_f) * unit, w + 60.0) - 30.0;
            let y = h * (0.2 + 0.05 * i_f) + 9.0 * sin(s * 40.0 + i_f * 70.0);
            let (dx, dy) = (x - hand.x, y - hand.y);
            let push = hand.pull.max(0.0) * 60.0 * unit / (1.0 + root(dx * dx + dy * dy) / 50.0);
            let (x, y) = (x + dx.signum() * push, y + dy.signum() * push);
            let flap = 6.0 * unit * sin(s * (420.0 + 160.0 * hand.stir) + i_f * 90.0);
            let ink = blend(0x3b4a63, 0x1d2433, 0.5);
            for side in [-1.0, 1.0] {
                p.line((x, y), (x + side * 9.0 * unit, y - 3.0 * unit - flap), 2.4 * unit, ink);
            }
        }
    }

    let is_white = day.sky == Sky::Snow;
    let shade = |by_day: u32, by_night: u32| blend(blend(by_night, by_day, lit), foot, 0.0);
    let far = blend(shade(if is_white { 0xc9d6e6 } else { 0x86b3c9 }, 0x232c4e), foot, 0.35);
    hills(p, far, blend(far, foot, 0.3), |x| h * 0.66 - h * 0.09 * (sin(x / w * 340.0 + 20.0) + 0.55 * sin(x / w * 830.0)));
    let mid = shade(if is_white { 0xe2eaf2 } else { 0x6fb58a }, 0x1c2c45);
    hills(p, mid, blend(mid, 0x2f6f57, 0.25 * lit), |x| h * 0.77 - h * 0.06 * sin(x / w * 300.0 + 170.0));
    let near = shade(if is_white { 0xf6f9fc } else { 0x4c9a68 }, 0x15223a);
    let ground = |x: f32| h * 0.87 - h * 0.035 * sin(x / w * 250.0 + 40.0);
    let sway = (1.2 + day.wind * 0.12) * unit * (sin(s * 75.0) + 0.4 * sin(s * 190.0));
    let (leaf, bark) = (shade(if is_white { 0xdfe8ef } else { 0x3a8259 }, 0x14263a), shade(0x7a5a44, 0x1a1a2a));
    for i in 0..5 {
        let x = w * (0.08 + 0.2 * i as f32 + 0.07 * chance(i + 60));
        if !(0.55..0.8).contains(&(x / w)) {
            let foot = h * 0.77 - h * 0.06 * sin(x / w * 300.0 + 170.0) + 8.0 * unit;
            tree(p, x, foot + 6.0 * unit, (30.0 + 14.0 * chance(i + 61)) * unit, sway, leaf, bark);
        }
    }
    hills(p, near, blend(near, 0x000000, 0.12), ground);

    // A house with somebody at home once it is dark.
    let (x, y) = (w * 0.68, ground(w * 0.68) + 4.0 * unit);
    let u = unit * 1.15;
    p.tile(x, y - 24.0 * u, 62.0 * u, 48.0 * u, 3.0 * u, 0.0, shade(0xf4e6d0, 0x3a3f5c));
    for i in 0..34 {
        let t = i as f32 / 33.0;
        p.line((x - 42.0 * u * (1.0 - t), y - (47.0 + 28.0 * t) * u), (x + 42.0 * u * (1.0 - t), y - (47.0 + 28.0 * t) * u), 2.0 * u, shade(if is_white { 0xf6f9fc } else { 0xc8553d }, 0x54344a));
    }
    p.tile(x + 20.0 * u, y - 72.0 * u, 9.0 * u, 24.0 * u, 1.0, 0.0, shade(0x9a5b45, 0x3c2a3c));
    for i in 0..3 {
        let t = (s * 0.16 + i as f32 / 3.0) % 1.0;
        p.veil(x + (20.0 + 26.0 * t * (0.5 + day.wind / 30.0)) * u, y - (88.0 + 46.0 * t) * u, (4.0 + 9.0 * t) * u, blend(0x9aa3bb, 0xffffff, lit), 0.34 * (1.0 - t));
    }
    let glass = blend(0xffd36b, 0x9fd0ea, lit * 1.4 - 0.4);
    if lit < 0.6 {
        p.veil(x - 14.0 * u, y - 27.0 * u, 26.0 * u, 0xffd36b, 0.20 * (1.0 - lit));
    }
    p.tile(x - 14.0 * u, y - 27.0 * u, 17.0 * u, 17.0 * u, 2.0, 0.0, glass);
    p.line((x - 14.0 * u, y - 35.0 * u), (x - 14.0 * u, y - 19.0 * u), 1.6 * u, bark);
    p.line((x - 22.0 * u, y - 27.0 * u), (x - 6.0 * u, y - 27.0 * u), 1.6 * u, bark);
    p.tile(x + 13.0 * u, y - 15.0 * u, 15.0 * u, 30.0 * u, 3.0, 0.0, bark);
    tree(p, w * 0.16, ground(w * 0.16) + 8.0 * unit, 66.0 * unit, sway * 1.8, blend(leaf, near, 0.25), bark);
    tree(p, w * 0.9, ground(w * 0.9) + 6.0 * unit, 48.0 * unit, sway * 1.5, blend(leaf, near, 0.35), bark);

    if lit < 0.35 && matches!(day.sky, Sky::Clear | Sky::Cloudy) {
        // Fireflies come to a finger.
        for i in 0..12 {
            let k = i as f32;
            let (hx, hy) = (w * chance(i + 80) + 26.0 * sin(s * 23.0 + k * 50.0), h * (0.72 + 0.22 * chance(i + 81)) + 14.0 * cos(s * 31.0 + k * 80.0));
            let pull = hand.pull.clamp(0.0, 1.0) * 0.8;
            let (cx, cy) = (hand.x + 34.0 * sin(s * 80.0 + k * 30.0), hand.y + 34.0 * cos(s * 80.0 + k * 30.0));
            let glow = 0.5 + 0.5 * sin(s * 110.0 + k * 77.0);
            let (x, y) = (hx + (cx - hx) * pull, hy + (cy - hy) * pull);
            p.veil(x, y, 7.0 * unit, 0xffe27a, 0.25 * glow);
            p.veil(x, y, 2.4 * unit, 0xfff3b0, glow);
        }
    }

    match day.sky {
        Sky::Rain | Sky::Storm => {
            let slant = day.wind * 0.35;
            let ink = blend(0x6f86a8, 0xdcebf7, lit);
            for i in 0..90 {
                let y = (chance(i + 900) + s * (1.5 + 0.5 * chance(i))) % 1.0 * (h + 40.0) - 20.0;
                let x = around(chance(i + 400) * (w + 80.0) - y * slant / 30.0, w + 40.0) - 20.0;
                p.line((x, y), (x - slant * 0.6, y + 15.0 * unit), 1.4 * unit, ink);
            }
            if day.sky == Sky::Storm && (s % 7.0 < 0.12 || (0.2..0.26).contains(&(s % 7.0))) {
                let c = plain(0xffffff);
                p.px.iter_mut().for_each(|cell| *cell = mix(*cell, c, 12));
            }
        }
        Sky::Snow => {
            for i in 0..80 {
                let y = (chance(i + 900) + s * (0.09 + 0.07 * chance(i))) % 1.0 * (h + 20.0) - 10.0;
                let x = around(chance(i + 400) * w + 18.0 * sin(s * 40.0 + i as f32 * 33.0) + gust * 0.4, w);
                p.veil(x, y, (1.6 + 2.4 * chance(i + 20)) * unit, 0xffffff, 0.9);
            }
        }
        Sky::Fog => {
            for i in 0..5 {
                let x = around(w * 0.3 * i as f32 + s * 9.0, w * 1.6) - w * 0.3;
                p.oval(x, h * (0.6 + 0.08 * i as f32), w * 0.42, h * 0.07, blend(0x59617c, 0xeef2f5, lit), 0.35);
            }
        }
        _ => {}
    }
}

/// How large each is drawn, its colour, days for one round, and where it stood on 1 January 2000 at noon.
const PLANETS: [(f32, u32, f32, f32); 8] = [
    (4.0, 0xb9aea2, 87.969, 252.25), (6.5, 0xf0cf8e, 224.701, 181.98), (7.0, 0x5aa9ee, 365.256, 100.46), (5.2, 0xe0714a, 686.98, 355.45),
    (14.0, 0xdcb185, 4332.59, 34.40), (11.5, 0xe8d29a, 10759.2, 49.94), (8.5, 0x9fdfe0, 30688.5, 313.23), (8.2, 0x5b7ff0, 60182.0, 304.88),
];
/// Which way each stands from the sun, in degrees, on a day counted from the first of 1970.
pub fn stands(planet: usize, day: i32, further: f32) -> f32 {
    let (_, _, round, began) = PLANETS[planet];
    let since = day - 10957; // 1 January 2000
    // The whole rounds go first: a float cannot hold both them and the day.
    let left = since as f32 - (since as f32 / round) as i32 as f32 * round;
    around(began + (left + further) * 360.0 / round, 360.0)
}

/// Seen from a little above. A finger lets the days run.
pub fn planets(p: &mut Paper, day: i32, hand: &Hand, s: f32) {
    let (w, h) = (p.w as f32, p.h as f32);
    p.fade(0x0a0c1c, 0x191433);
    for i in 0..70 {
        let much = 0.35 + 0.35 * sin(s * 50.0 * chance(i + 3) + 360.0 * chance(i));
        p.veil(w * chance(i + 100), h * chance(i + 200), 0.7 + 1.1 * chance(i + 50), 0xffffff, much);
    }
    const FLAT: f32 = 0.56;
    let (mx, my) = (w / 2.0, h / 2.0);
    let most = (w / 2.0 - 16.0).min((h / 2.0 - 14.0) / FLAT);
    let unit = (most / 280.0).clamp(0.45, 1.4);
    let far = |i: usize| most * (0.2 + 0.8 * i as f32 / 7.0);
    // How far a finger has let it run, and that it is never quite still.
    let further = hand.turn * 45.0 + s * 0.35;
    let at = |i: usize| {
        let a = stands(i, day, further);
        (mx + far(i) * cos(a), my - far(i) * FLAT * sin(a))
    };
    for i in 0..8 {
        let mut was = (mx + far(i), my);
        for k in 1..=72 {
            let a = k as f32 * 5.0;
            let now = (mx + far(i) * cos(a), my - far(i) * FLAT * sin(a));
            p.line(was, now, 1.0, 0x2f3158);
            was = now;
        }
    }
    let sun = |p: &mut Paper| {
        for i in 0..3 {
            p.veil(mx, my, (24.0 + 9.0 * i as f32 + 2.0 * sin(s * 60.0)) * unit, 0xffb347, 0.16);
        }
        p.disc(mx, my, 20.0 * unit, 0xffc23d);
        p.disc(mx - 4.0 * unit, my - 4.0 * unit, 11.0 * unit, 0xffe08a);
    };
    // Those behind the sun first, then the sun, then those before it.
    for is_near in [false, true] {
        for (i, &(size, rgb, ..)) in PLANETS.iter().enumerate() {
            let (x, y) = at(i);
            if (y > my) != is_near {
                continue;
            }
            let r = size * unit * (1.0 + 0.22 * (y - my) / (most * FLAT));
            if i == 5 {
                // Its ring is behind it above and before it below.
                p.oval(x, y, r * 2.1, r * 0.72, 0xb59f6b, 0.8);
                p.oval(x, y, r * 1.55, r * 0.45, 0x171433, 0.9);
                p.disc(x, y, r, rgb);
                for k in 0..18 {
                    let (a, b) = (180.0 + k as f32 * 10.0, 190.0 + k as f32 * 10.0);
                    p.line((x + r * 1.85 * cos(a), y - r * 0.6 * sin(a)), (x + r * 1.85 * cos(b), y - r * 0.6 * sin(b)), r * 0.2, 0xd9c48c);
                }
                continue;
            }
            p.disc(x, y, r, rgb);
            // Lit from the sun.
            let (dx, dy) = (mx - x, my - y);
            let off = root(dx * dx + dy * dy).max(1.0);
            p.veil(x + dx / off * r * 0.3, y + dy / off * r * 0.3, r * 0.55, 0xffffff, 0.3);
            if i == 2 {
                let a = (day as f32 % 27.32 + further) * 13.18;
                p.disc(x + r * 2.0 * cos(a), y - r * 1.3 * sin(a), r * 0.3, 0xd9dbe6);
            }
            if i == 4 {
                p.line((x - r * 0.85, y + r * 0.2), (x + r * 0.85, y + r * 0.2), r * 0.18, 0xb98560);
                p.line((x - r * 0.8, y - r * 0.35), (x + r * 0.8, y - r * 0.35), r * 0.14, 0xc79a72);
            }
        }
        if !is_near {
            sun(p);
        }
    }
}

#[cfg(test)]
mod tests {
    extern crate std;
    use super::*;
    use crate::paper::day_number;
    use std::vec;

    #[test]
    fn the_planets_stand_where_the_almanac_says() {
        // The great conjunction of 21 December 2020: seen from the sun, Jupiter and Saturn were on one line on 2 November.
        let day = day_number(2020, 11, 2);
        let off = (stands(4, day, 0.0) - stands(5, day, 0.0)).abs();
        assert!(off < 8.0, "{off}"); // mean places: the true ones differ by some degrees
        // The earth is back after a year.
        let (a, b) = (stands(2, day, 0.0), stands(2, day + 365, 0.0));
        assert!((a - b).abs() < 1.0, "{a} {b}");
    }

    #[test]
    fn every_hour_and_sky_can_be_drawn_at_any_size() {
        for (w, h) in [(1, 1), (130, 90), (576, 460), (1100, 40)] {
            let mut px = vec![0u16; w * h];
            for sky in [Sky::Clear, Sky::Cloudy, Sky::Fog, Sky::Rain, Sky::Snow, Sky::Storm] {
                for hour in [0.0, 6.4, 12.0, 18.9, 23.9] {
                    let day = Day { hour, rise: 6.5, set: 18.5, sky, wind: 12.0, moon: 0.3 };
                    let hand = Hand::AWAY.step(Some((40.0, 30.0)), 0.03);
                    view(&mut Paper { px: &mut px, w, h }, &day, &hand, 3599.0);
                }
            }
            planets(&mut Paper { px: &mut px, w, h }, 20000, &Hand::AWAY, 12.0);
        }
    }

    /// VIEW_OUT=<folder> cargo test look -- --ignored: writes some of them, to be looked at.
    #[test]
    #[ignore]
    fn look() {
        let out = std::env::var("VIEW_OUT").unwrap();
        let (w, h) = (576usize, 460usize);
        let mut px = vec![0u16; w * h];
        let keep = |name: &str, px: &[u16]| {
            let mut all = std::format!("P6 {w} {h} 255\n").into_bytes();
            px.iter().for_each(|&c| all.extend([(c >> 11 << 3) as u8, (c >> 5 << 2) as u8, (c << 3) as u8]));
            std::fs::write(std::format!("{out}/{name}.ppm"), all).unwrap();
        };
        for (name, hour, sky) in [("noon", 12.0, Sky::Clear), ("dusk", 18.3, Sky::Cloudy), ("night", 22.5, Sky::Clear), ("rain", 15.0, Sky::Rain), ("snow", 10.0, Sky::Snow)] {
            view(&mut Paper { px: &mut px, w, h }, &Day { hour, rise: 6.5, set: 18.5, sky, wind: 9.0, moon: 0.35 }, &Hand::AWAY, 33.3);
            keep(name, &px);
        }
        let began = std::time::Instant::now();
        planets(&mut Paper { px: &mut px, w, h }, day_number(2026, 12, 28), &Hand::AWAY, 12.0);
        std::println!("{:?}", began.elapsed());
        keep("planets", &px);
    }
}
