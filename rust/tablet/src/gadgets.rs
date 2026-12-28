//! The widgets that are pictures: a clock with hands, the moon, the curve of the day's warmth, rings for
//! what is full, the year in dots, and keys for sound and light. The shapes are paper.rs.

use core::ffi::CStr;

use crate::c::*;
use crate::dash::Kind;
use crate::home::{is_editing, Do};
use crate::lv::*;
use crate::paper::{day_number, moon_age, Paper};
use crate::text::Text;
use crate::vinyl::{cos, sin};
use crate::games;

/// A picture in the widget, on its own ground, and what is drawn on it.
fn picture(b: Obj, w: i32, h: i32, ground: u32, draw: impl FnOnce(&mut Paper)) -> Obj {
    let Some((o, px)) = sheet(b, w, h) else { return b.inner(1, 1) };
    let mut p = Paper { px, w: w as usize, h: h as usize };
    p.fill(ground);
    draw(&mut p);
    o.center()
}

/// The corners of a card are round, a sheet's are not: it stays this far inside.
const IN: i32 = 12;

pub fn dial(b: Obj, w: i32, h: i32) -> Action {
    let (t, now, second) = (theme(), moment(), unsafe { ui_second() });
    let (pw, ph) = (w - 2 * IN, h - 2 * IN);
    picture(b, pw, ph, t.card, |p| {
        let (x, y) = (pw as f32 / 2.0, ph as f32 / 2.0);
        let r = x.min(y) - 2.0;
        let k = (r / 95.0).clamp(0.45, 1.8);
        for i in 0..60 {
            let a = i as f32 * 6.0;
            let (from, wide, ink) = if i % 5 == 0 { (r - 12.0 * k, 4.0 * k, t.ink) } else { (r - 4.0 * k, 2.0 * k, t.line) };
            p.line((x + from * sin(a), y - from * cos(a)), (x + r * 0.985 * sin(a), y - r * 0.985 * cos(a)), wide, ink);
        }
        if !now.set {
            return;
        }
        let minute = now.minute as f32 + second as f32 / 60.0;
        let hour = (now.hour % 12) as f32 * 30.0 + minute * 0.5;
        let hand = |p: &mut Paper, a: f32, long: f32, back: f32, wide: f32, ink: u32| {
            p.line((x - back * sin(a), y + back * cos(a)), (x + long * sin(a), y - long * cos(a)), wide, ink)
        };
        hand(p, hour, r * 0.52, 0.0, 10.0 * k, t.ink);
        hand(p, minute * 6.0, r * 0.8, 0.0, 7.0 * k, t.ink);
        hand(p, second as f32 * 6.0, r * 0.86, r * 0.16, 3.0 * k, accent());
        p.disc(x, y, 8.0 * k, accent());
        p.disc(x, y, 3.0 * k, t.card);
    });
    go(S_CLOCK)
}
const PHASES: [&CStr; 8] = [c"New moon", c"Waxing crescent", c"First quarter", c"Waxing gibbous", c"Full moon", c"Waning gibbous", c"Last quarter", c"Waning crescent"];
pub fn moon(b: Obj, w: i32, h: i32) -> Action {
    let now = moment();
    let (light, dark, ground) = (0xf6f4ef, 0x2c2f45, 0x1b1d2e);
    b.ground(ground);
    let age = if now.set { moon_age(day_number(unsafe { ui_year() }, now.month as i32, now.day as i32)) } else { 0.35 };
    let (pw, ph) = (w - 2 * IN, h - 2 * IN);
    let small = h < 220 || w < 180;
    picture(b, pw, ph, ground, |p| {
        for (i, r) in (0..14).zip([1.4f32, 0.9, 1.1].into_iter().cycle()) {
            p.disc((i * 67 % pw) as f32, (i * 41 % ph) as f32, r, 0x8f95b8);
        }
        let (x, y, r) = if small { (pw as f32 / 2.0, ph as f32 / 2.0, pw.min(ph) as f32 / 2.0 - 8.0) } else {
            let r = ((ph as f32 - 76.0) / 2.0 - 7.0).min(pw as f32 / 2.0 - 10.0);
            (pw as f32 / 2.0, (ph as f32 - 62.0) / 2.0, r)
        };
        p.disc(x, y, r + 7.0, 0x23263a);
        p.moon(x, y, r, age, light, dark);
        // The seas, where there is light on them.
        if age > 0.3 && age < 0.7 {
            for (dx, dy, s) in [(-0.3, -0.25, 0.2), (0.2, -0.4, 0.13), (0.3, 0.25, 0.16), (-0.15, 0.4, 0.1)] {
                p.disc(x + r * dx, y + r * dy, r * s, 0xdedbd2);
            }
        }
    });
    if !small {
        let name = word(PHASES[((age * 8.0 + 0.5) as usize) % 8]);
        b.text(name, bold(22), light).align(LV_ALIGN_BOTTOM_MID, 0, -42);
        let day = Text::<32>::new().form(word(c"Lunar day %d or so"), Text::<16>::new().num((age * 29.53) as i32 + 1, 1).bytes());
        b.text_at(day.as_ptr(), plain(), 0xa9aecb).align(LV_ALIGN_BOTTOM_MID, 0, -15);
    }
    Do::Open.action(Kind::Days as i32)
}

/// How warm it gets, hour by hour.
pub fn graph(b: Obj, w: i32, h: i32) -> Action {
    let t = theme();
    let action = Do::Open.action(Kind::Weather as i32);
    if w < 320 || h < 170 {
        return crate::airs::feels(b, w, h);
    }
    b.text(c"Temperature", bold(20), t.ink).pos(22, 14);
    let mut now = core::mem::MaybeUninit::<foil_weather_t>::zeroed();
    if !unsafe { foil_weather(now.as_mut_ptr()) } {
        b.text(c"No weather yet", plain(), t.quiet).center();
        return action;
    }
    let now = unsafe { now.assume_init() };
    const N: usize = FOIL_HOURS as usize + 1;
    let mut temps = [now.temp; N];
    now.next.iter().zip(&mut temps[1..]).for_each(|(n, to)| *to = n.temp);
    let (low, high) = temps.iter().fold((i32::MAX, i32::MIN), |(l, h), &v| (l.min(v), h.max(v)));
    let (pw, ph) = (w - 2 * IN, h - 96);
    let at = |i: usize| {
        let x = 16.0 + (pw as f32 - 32.0) * i as f32 / (N - 1) as f32;
        let y = 34.0 + (ph as f32 - 52.0) * (high - temps[i]) as f32 / (high - low).max(1) as f32;
        (x, y)
    };
    let mut points = [(0.0, 0.0); (N - 1) * 12 + 1];
    for (k, to) in points.iter_mut().enumerate() {
        // Smooth from one hour to the next.
        let (i, part) = ((k / 12).min(N - 2), (k - (k / 12).min(N - 2) * 12) as f32 / 12.0);
        let (a, z) = (at(i), at(i + 1));
        let s = part * part * (3.0 - 2.0 * part);
        *to = (a.0 + (z.0 - a.0) * part, a.1 + (z.1 - a.1) * s);
    }
    picture(b, pw, ph, t.card, |p| {
        p.under(&points, ph as f32, accent());
        points.windows(2).for_each(|s| p.line(s[0], s[1], 5.0, accent()));
        for i in 0..N {
            let (x, y) = at(i);
            p.disc(x, y, 7.0, t.card);
            p.disc(x, y, 4.5, if i == 0 { t.ink } else { accent() });
        }
    })
    .align(LV_ALIGN_TOP_LEFT, IN, 48);
    for i in 0..N {
        let (x, y) = at(i);
        let degrees = Text::<16>::new().num(temps[i], 1).add("°".as_bytes());
        b.text_at(degrees.as_ptr(), bold(18), t.ink).align(LV_ALIGN_TOP_MID, IN + x as i32 - w / 2, 48 + y as i32 - 34);
        let hour = if i == 0 { Text::<24>::new().add(word(c"Now").to_bytes()) } else { Text::new().form(word(c"%d:00"), Text::<16>::new().num(now.next[i - 1].hour, 1).bytes()) };
        b.text_at(hour.as_ptr(), plain(), t.quiet).align(LV_ALIGN_BOTTOM_MID, IN + x as i32 - w / 2, -14);
    }
    let rain = Text::<32>::new().form(word(c"Rain %d%%"), Text::<16>::new().num(now.rain, 1).bytes());
    b.text_at(rain.as_ptr(), plain(), t.quiet).align(LV_ALIGN_TOP_RIGHT, -22, 15);
    action
}

/// The battery, the room on the device and the way of the day, as three rings.
pub fn gauges(b: Obj, w: i32, h: i32) -> Action {
    let (t, now) = (theme(), moment());
    let (mut all, mut left, mut charging) = (0u64, 0u64, false);
    let battery = unsafe {
        ui_storage_now(&mut all, &mut left);
        ui_battery_now(&mut charging)
    };
    let (all, used) = ((all >> 16) as u32, (all.saturating_sub(left) >> 16) as u32);
    let full = if all == 0 { 0 } else { (used * 100 / all) as i32 };
    let day = (now.hour as i32 * 60 + now.minute as i32) * 100 / 1440;
    // A device that runs on the cable alone has no battery to tell of.
    let rings: [(&CStr, i32, u32); 3] = [
        if battery >= 0 { (c"Battery", battery, 0x5fd39a) } else { (c"Plugged in", 100, 0x5fd39a) },
        (c"Storage", full, 0xb9c8f0),
        (c"Today", day, accent()),
    ];
    let (pw, ph) = (w - 2 * IN, h - 2 * IN);
    let share = |percent: i32| percent as f32 / 100.0;
    if w < 400 || h < 170 {
        // One in the other.
        let most = pw.min(ph) as f32 / 2.0;
        picture(b, pw, ph, t.card, |p| {
            for (i, (_, percent, ink)) in rings.iter().enumerate() {
                let (r, wide) = (most * (0.9 - i as f32 * 0.27), most * 0.19);
                p.ring((pw as f32 / 2.0, ph as f32 / 2.0), r, wide, 1.0, t.line);
                p.ring((pw as f32 / 2.0, ph as f32 / 2.0), r, wide, share(*percent), *ink);
            }
        });
        return go(S_STORAGE);
    }
    let each = pw as f32 / 3.0;
    let r = (each / 2.0 - 18.0).min((ph as f32 - 34.0) / 2.0 - 8.0);
    let y = (ph as f32 - 34.0) / 2.0 + 2.0;
    picture(b, pw, ph, t.card, |p| {
        for (i, (_, percent, ink)) in rings.iter().enumerate() {
            let at = (each * (i as f32 + 0.5), y);
            p.ring(at, r, r * 0.25, 1.0, t.line);
            p.ring(at, r, r * 0.25, share(*percent), *ink);
        }
    });
    for (i, (name, percent, _)) in (0..).zip(&rings) {
        let x = (each * (i as f32 + 0.5)) as i32 - pw / 2;
        let words = Text::<16>::new().num(*percent, 1).add(b"%");
        crate::faces::big(b, words.as_ptr(), t.ink, (x, y as i32 + IN - h / 2), ((r * 1.45) as i32, r as i32));
        b.text(name, plain(), t.quiet).align(LV_ALIGN_BOTTOM_MID, x, -14);
    }
    go(S_STORAGE)
}

/// Every day of the year as a dot, those that are over lit.
pub fn year(b: Obj, w: i32, h: i32) -> Action {
    let (t, now, year) = (theme(), moment(), unsafe { ui_year() });
    let first = day_number(year, 1, 1);
    let days = day_number(year + 1, 1, 1) - first;
    let today = day_number(year, now.month as i32, now.day as i32) - first;
    let head = if h < 170 { 0 } else { 42 };
    if head > 0 {
        b.text_at(Text::<16>::new().num(year, 1).as_ptr(), bold(26), t.ink).pos(22, 14);
        if w > 300 {
            let left = Text::<48>::new().form(word(c"%d days left"), Text::<16>::new().num(days - today - 1, 1).bytes());
            b.text_at(left.as_ptr(), plain(), t.quiet).align(LV_ALIGN_TOP_RIGHT, -22, 19);
        }
    }
    let (pw, ph) = (w - 32, h - 28 - head);
    // As many in a row as makes the dots stand evenly both ways.
    let across = (crate::vinyl::root(days as f32 * pw as f32 / ph as f32) + 0.99) as i32;
    let (step_x, step_y) = (pw as f32 / across as f32, ph as f32 / ((days + across - 1) / across) as f32);
    let r = step_x.min(step_y) * 0.36;
    picture(b, pw, ph, t.card, |p| {
        for d in 0..days {
            let (x, y) = (((d % across) as f32 + 0.5) * step_x, ((d / across) as f32 + 0.5) * step_y);
            let (r, ink) = if d == today { (r * 1.45, accent()) } else { (r, if d < today { t.ink } else { t.line }) };
            p.disc(x, y, r, ink);
        }
    })
    .align(LV_ALIGN_BOTTOM_MID, 0, -14);
    Do::Open.action(Kind::Days as i32)
}

/// Louder and softer, brighter and darker, without leaving the page.
pub fn quick(b: Obj, w: i32, h: i32) -> Action {
    let t = theme();
    if w < 320 || h < 170 {
        return crate::bits::slider(b, w, h, Kind::Sound);
    }
    let settings = unsafe { (&raw const foil_settings).read() };
    let rows = [(fixed!(foil_icon_sound), settings.volume, A_VOLUME), (fixed!(foil_icon_sun), if settings.brightness == 0 { -1 } else { settings.brightness }, A_BRIGHT)];
    let tall = (h - 24) / 2;
    for (i, (icon, level, what)) in (0..).zip(rows) {
        let y = 12 + i * tall + (tall - 60) / 2;
        let key = |x: i32, icon: Fixed, by: i32| {
            let k = b.plate(x, y, 60, 60, t.paper, PILL);
            k.icon(icon, t.ink).center();
            if is_editing() { k.unflag(LV_OBJ_FLAG_CLICKABLE) } else { k.press(t.line, act(what, by)) }
        };
        key(14, fixed!(foil_icon_low), -1);
        key(w - 74, fixed!(foil_icon_up), 1);
        let long = w - 88 - 88;
        b.icon_small(icon, t.ink, 88 + 12, y + 16 - h / 2);
        let words = if level < 0 { Text::<24>::new().add(word(c"Auto").to_bytes()) } else { Text::new().num(level, 1).add(b"%") };
        b.text_at(words.as_ptr(), bold(20), t.ink).align(LV_ALIGN_TOP_RIGHT, -88, y + 2);
        let track = b.plate(88, y + 38, long, 12, t.line, PILL);
        track.plate(0, 0, (long * level.clamp(0, 100) / 100).max(12), 12, accent(), PILL);
    }
    go(S_SET)
}

/// What the library is made of, as one bar in colours.
pub fn library(b: Obj, w: i32, h: i32) -> Action {
    let t = theme();
    let mut kinds: [(*const core::ffi::c_char, i32); 6] = [(core::ptr::null(), 0); 6];
    for g in games::all() {
        let name = unsafe { ui_system_words(g.at) };
        let slot = kinds.iter().position(|k| k.0 == name || k.0.is_null()).unwrap_or(5);
        kinds[slot] = (name, kinds[slot].1 + 1);
    }
    let count = games::count();
    let words = Text::<16>::new().num(count, 1);
    if w < 230 || h < 170 {
        crate::faces::told(b, w, h, words.as_ptr(), c"My games", t.ink, t.quiet);
        return go(S_HOME);
    }
    let n = b.text_at(words.as_ptr(), bold(50), t.ink).pos(22, 10);
    unsafe { lv_obj_update_layout(n.0) };
    b.text(c"My games", plain(), t.quiet).pos(30 + unsafe { lv_obj_get_width(n.0) }, 36);
    if count == 0 {
        b.text(c"Get games from the store", plain(), t.quiet).align(LV_ALIGN_BOTTOM_LEFT, 22, -20);
        return go(S_STORE);
    }
    let long = w - 44;
    let mut x = 0;
    for (i, &(name, n)) in kinds.iter().enumerate().filter(|k| k.1 .1 > 0) {
        let color = crate::juke::PASTELS[i];
        let part = (long * n / count.max(1)).max(8);
        b.plate(22 + x, 84, (part - 4).max(4), 18, color, 9);
        x += part;
        if (i as i32) < (h - 124) / 26 {
            let y = 118 + i as i32 * 26;
            b.plate(24, y + 7, 12, 12, color, PILL);
            b.line(name, plain(), t.ink, 46, y, w - 110);
            b.text_at(Text::<16>::new().num(n, 1).as_ptr(), bold(18), t.ink).align(LV_ALIGN_TOP_RIGHT, -22, y);
        }
    }
    go(S_HOME)
}

/// Covers edge to edge.
pub fn wall(b: Obj, w: i32, h: i32) -> Action {
    let gap = 6;
    // Covers of about a hundred, and never less than one row of them.
    let across = ((w - 14) / 106).max((w - 14) / (h - 14)).max(1);
    let size = (w - 20 - gap * (across - 1)) / across;
    let rows = ((h - 20 + gap) / (size + gap)).max(1);
    let top = (h - rows * (size + gap) + gap) / 2;
    let count = games::count();
    if count == 0 {
        // Empty sleeves, until there are games to fill them.
        for i in 0..across * rows {
            let color = crate::juke::PASTELS[(i * 3 + i / across) as usize % 7];
            let (x, y) = (10 + i % across * (size + gap), top + i / across * (size + gap));
            let sleeve = b.plate(x, y, size, size, color, 14);
            sleeve.unflag(LV_OBJ_FLAG_CLICKABLE);
            sleeve.icon(fixed!(foil_icon_games), INK).center();
        }
        return go(S_STORE);
    }
    for i in 0..across * rows {
        let Some(g) = games::all().nth((i % count) as usize) else { break };
        let (x, y) = (10 + i % across * (size + gap), top + i / across * (size + gap));
        if is_editing() {
            games::cover(b, g.at, x, y, size, size / 2).0.unflag(LV_OBJ_FLAG_CLICKABLE);
        } else {
            crate::home::holds(g.cover_key(b, x, y, size));
        }
    }
    go(S_HOME)
}
