//! Small widgets: covers, lists, what the device has to tell, sliders, and things to tap for fun.

use core::ffi::{c_char, c_void, CStr};

use crate::c::*;
use crate::dash::{Kind, KINDS};
use crate::faces::big;
use crate::home::{holds, is_editing, Do};
use crate::lv::*;
use crate::paper::Paper;
use crate::text::Text;
use crate::{games, news, music, toys, widgets};

/// A picture over the whole widget, with a name at its foot.
fn poster_of(b: Obj, w: i32, h: i32, from: *const u16, side: usize, name: *const c_char, under: *const c_char) {
    let Some((o, px)) = sheet(b, w, h) else { return };
    let mut p = Paper { px, w: w as usize, h: h as usize };
    p.cover(unsafe { core::slice::from_raw_parts(from, side * side) }, side);
    if h > 130 {
        p.dusk(h as usize - 84);
    }
    p.round(CARD as f32, crate::home::ground());
    o.pos(0, 0);
    if h > 130 {
        b.own_line(name, bold(22), WHITE, 18, h - 60, w - 36);
        b.line(under, plain(), 0xd8d8de, 18, h - 33, w - 36);
    }
}

pub fn cover(b: Obj, w: i32, h: i32) -> Action {
    let n = music::now();
    let from = if n.song.id[0] == 0 { core::ptr::null() } else { unsafe { foil_music_whole(n.song.id.as_ptr()) } };
    if from.is_null() {
        return widgets::opener(b, w, h, Kind::Music);
    }
    poster_of(b, w, h, from, FOIL_ART_SIDE as usize, n.song.title.as_ptr(), n.song.artist.as_ptr());
    Do::Open.action(Kind::Music as i32)
}

const STAY_MS: u32 = 9000;
pub fn poster_stamp() -> u32 {
    unsafe { lv_tick_get() / STAY_MS }
}
/// One cover after another, of what is here and of what the hub has.
pub fn poster(b: Obj, w: i32, h: i32) -> Action {
    // Only the one that is shown is read; of the others it is enough that they are here.
    let kept = |file: *const c_char| unsafe { foil_art_has(file) }.then_some(file);
    let mine = games::all().filter_map(|g| kept(g.at.file.as_ptr()).map(|p| (p, g.name(), g.at.system.as_ptr(), act(A_DETAIL, g.index))));
    let rows = [FOIL_ROW_NEW, FOIL_ROW_BEST].into_iter().flat_map(|row| {
        (0..unsafe { foil_row_count(row) }).filter_map(move |i| {
            let it = unsafe { foil_row_item(row, i).as_ref() }?;
            let action = Do::Row.action(row as i32 * widgets::STEP_ROW + i);
            kept(it.file.as_ptr()).map(|p| (p, it.name.as_ptr(), it.system.as_ptr(), action))
        })
    });
    let all = || mine.clone().chain(rows.clone());
    let n = all().take(24).count();
    let Some((file, name, system, action)) = all().nth(poster_stamp() as usize % n.max(1)) else {
        return widgets::opener(b, w, h, Kind::Store);
    };
    let from = unsafe { ui_image_pixels(foil_art(file)) };
    if from.is_null() {
        return widgets::opener(b, w, h, Kind::Store);
    }
    poster_of(b, w, h, from, FOIL_ART_SIDE as usize, name, unsafe { ui_word(system) });
    action
}

/// Only headlines, as many as fit.
pub fn press(b: Obj, w: i32, h: i32) -> Action {
    const TALL: i32 = 62;
    let t = theme();
    let n = ((h - 16) / TALL).min(unsafe { foil_story_count() });
    if n == 0 || w < 230 {
        return widgets::opener(b, w, h, Kind::News);
    }
    let top = (h - n * TALL) / 2;
    for i in 0..n {
        let Some(s) = news::story(i) else { break };
        let k = b.plate(8, top + i * TALL + 2, w - 16, TALL - 4, t.card, 18);
        if is_editing() { k.unflag(LV_OBJ_FLAG_CLICKABLE) } else { holds(k.press(t.line, Do::Story.action(i))); k };
        k.plate(10, 10, 4, TALL - 24, crate::juke::PASTELS[i as usize % 7], PILL);
        news::lines(k, s.title, bold(18), t.ink, (26, 5), w - 56, 1);
        news::lines(k, news::source(&s).as_ptr(), plain(), t.quiet, (26, 29), w - 56, 1);
    }
    Do::Open.action(Kind::News as i32)
}

/// The library as a list, played last first.
pub fn recent(b: Obj, w: i32, h: i32) -> Action {
    const TALL: i32 = 56;
    let t = theme();
    let n = ((h - 16) / TALL).min(games::count() + games::last().is_some_and(|g| g.at.tool) as i32);
    if n == 0 {
        return widgets::opener(b, w, h, Kind::Games);
    }
    let top = if n * TALL + 60 > h { (h - n * TALL) / 2 } else { 12 };
    let first = games::last();
    let rest = games::all().filter(|g| first.as_ref().is_none_or(|f| f.index != g.index));
    for (i, g) in (0..n).zip(first.into_iter().chain(rest)) {
        let k = b.plate(8, top + i * TALL, w - 16, TALL, t.card, 16);
        if is_editing() { k.unflag(LV_OBJ_FLAG_CLICKABLE) } else { holds(k.press(t.line, act(A_DETAIL, g.index))); k };
        games::cover(k, g.at, 6, 6, 44, 20).0.unflag(LV_OBJ_FLAG_CLICKABLE);
        if w > 200 {
            news::lines(k, g.name(), bold(18), t.ink, (62, 6), w - 90, 1);
            news::lines(k, unsafe { ui_word(ui_system_words(g.at)) }, plain(), t.quiet, (62, 28), w - 90, 1);
        }
    }
    go(S_HOME)
}

pub fn battery(b: Obj, w: i32, h: i32) -> Action {
    let t = theme();
    let mut charging = false;
    let percent = unsafe { ui_battery_now(&mut charging) };
    let (full, words) = if percent < 0 { (100, c"Plugged in") } else { (percent, if charging { c"Charging" } else { c"Battery" }) };
    let (pw, ph) = ((w - 40).min((h - 50) * 5 / 2), (h - 58).min((w - 40) * 2 / 3));
    if let Some((o, px)) = sheet(b, pw, ph) {
        let mut p = Paper { px, w: pw as usize, h: ph as usize };
        p.fill(t.card);
        let (wide, mid) = (ph as f32 - 4.0, ph as f32 / 2.0);
        let (from, to) = (wide / 2.0 + 2.0, pw as f32 - wide / 2.0 - 12.0);
        p.line((pw as f32 - 6.0, mid - ph as f32 * 0.12), (pw as f32 - 6.0, mid + ph as f32 * 0.12), 6.0, t.quiet);
        p.line((from, mid), (to.max(from), mid), wide, t.line);
        let color = if full < 20 && !charging { ALERT } else { t.good };
        p.line((from, mid), (from + (to - from).max(0.0) * full as f32 / 100.0, mid), wide, color);
        o.align(LV_ALIGN_CENTER, 0, -13);
    }
    if percent >= 0 {
        big(b, Text::<8>::new().num(full, 1).add(b"%").as_ptr(), t.ink, (-5, -13), (pw - 30, ph));
    } else {
        b.icon(fixed!(foil_icon_bolt), t.paper).align(LV_ALIGN_CENTER, -5, -13);
    }
    b.text(words, plain(), t.quiet).align(LV_ALIGN_BOTTOM_MID, 0, -10);
    go(S_SET)
}

pub fn signal(b: Obj, w: i32, h: i32) -> Action {
    let t = theme();
    let is_up = unsafe { foil_wifi_state() } == FOIL_WIFI_UP;
    b.badge(fixed!(foil_icon_wifi), (h - 60).min(w - 40).clamp(48, 110)).align(LV_ALIGN_CENTER, 0, -14);
    let name = if is_up { unsafe { foil_wifi_name() } } else { word(c"Not connected").as_ptr() };
    let l = news::lines(b, name, plain(), if is_up { t.ink } else { ALERT }, (0, 0), (unsafe { ui_text_width(name, plain()) } + 2).min(w - 20), 1);
    l.align(LV_ALIGN_BOTTOM_MID, 0, -10);
    go(S_WIFI)
}

// ---------------------------------------------------------------- sliders

fn level(kind: Kind) -> i32 {
    unsafe { if kind as u8 == Kind::Sound as u8 { foil_settings.volume } else { ui_lit() } }
}
/// What stood there before the finger came: a finger that only rests is not there to change it.
static BEFORE: Kept<Option<(bool, i32)>> = Kept::new(None);
/// The finger turned out to rest there.
pub fn unslide() {
    let Some((is_sound, was)) = BEFORE.replace(None) else { return };
    unsafe {
        if is_sound {
            foil_settings.volume = was;
        } else {
            foil_settings.brightness = was;
            port_brightness(was);
        }
    }
}
unsafe extern "C" fn slid(e: *mut c_void) {
    let track = Obj(lv_event_get_target(e));
    let is_sound = lv_event_get_user_data(e) as usize == Kind::Sound as usize;
    let code = lv_event_get_code(e);
    if code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST {
        BEFORE.set(None);
        return foil_settings_save();
    }
    if code == LV_EVENT_PRESSED {
        BEFORE.set(Some((is_sound, if is_sound { foil_settings.volume } else { foil_settings.brightness })));
    }
    let mut at = lv_point_t { x: 0, y: 0 };
    lv_indev_get_point(lv_indev_active(), &mut at);
    let mut box_ = lv_area_t { x1: 0, y1: 0, x2: 0, y2: 0 };
    lv_obj_get_coords(track.0, &mut box_);
    let (w, h) = (box_.x2 - box_.x1 + 1, box_.y2 - box_.y1 + 1);
    let percent = if h >= w { (box_.y2 - at.y) * 100 / h } else { (at.x - box_.x1) * 100 / w };
    let percent = (percent + 2) / 5 * 5;
    if is_sound {
        foil_settings.volume = percent.clamp(0, 100);
    } else {
        foil_settings.brightness = percent.clamp(10, 100);
        port_brightness(foil_settings.brightness);
    }
    lay_level(track, w, h, level(if is_sound { Kind::Sound } else { Kind::Bright }));
}
/// The level is painted on the track's first child, its number is the third.
fn lay_level(track: Obj, w: i32, h: i32, level: i32) {
    let t = theme();
    let (o, number) = unsafe { (lv_obj_get_child(track.0, 0), lv_obj_get_child(track.0, 2)) };
    let px = LEVELS.get()[(track_kind(track) == Kind::Sound as usize) as usize];
    if o.is_null() || px.is_null() {
        return;
    }
    // Card above, the level under an edge of butter.
    let mut p = Paper { px: unsafe { core::slice::from_raw_parts_mut(px, (w * h) as usize) }, w: w as usize, h: h as usize };
    const EDGE: i32 = 3;
    p.fill(t.card);
    if h >= w {
        let top = (h - h * level / 100).min(h - EDGE);
        p.block(0, top, w, h - top, t.line);
        p.block(0, top, w, EDGE, accent());
    } else {
        let wide = (w * level / 100).max(EDGE);
        p.block(0, 0, wide, h, t.line);
        p.block(wide - EDGE, 0, EDGE, h, accent());
    }
    p.round(CARD as f32, crate::home::ground());
    unsafe {
        lv_obj_invalidate(o);
        if !number.is_null() {
            lv_label_set_text(number, Text::<8>::new().num(level, 1).as_ptr());
        }
    }
}
/// The sheets of the two: brightness and sound.
static LEVELS: Kept<[*mut u16; 2]> = Kept::new([core::ptr::null_mut(); 2]);
static TRACKS: Kept<[Obj; 2]> = Kept::new([Obj::NONE; 2]);
fn track_kind(track: Obj) -> usize {
    if TRACKS.get()[1] == track { Kind::Sound as usize } else { Kind::Bright as usize }
}
/// The whole widget is the slider.
pub fn slider(b: Obj, w: i32, h: i32, kind: Kind) -> Action {
    let t = theme();
    let is_sound = kind as u8 == Kind::Sound as u8;
    let track = b.plate(0, 0, w, h, t.card, CARD);
    let Some((_, px)) = sheet(track, w, h) else { return go(S_SET) };
    let (mut tracks, mut levels) = (TRACKS.get(), LEVELS.get());
    (tracks[is_sound as usize], levels[is_sound as usize]) = (track, px.as_mut_ptr());
    TRACKS.set(tracks);
    LEVELS.set(levels);
    let icon = if is_sound { fixed!(foil_icon_sound) } else { fixed!(foil_icon_sun) };
    let is_tall = h >= w;
    let picture = track.icon_duo(icon);
    if is_tall { picture.align(LV_ALIGN_CENTER, 0, -16) } else { picture.align(LV_ALIGN_LEFT_MID, 18, 0) };
    let number = track.text(c"", bold(22), t.ink);
    if is_tall { number.align(LV_ALIGN_CENTER, 0, 20) } else { number.align(LV_ALIGN_RIGHT_MID, -18, 0) };
    lay_level(track, w, h, level(kind));
    if !is_editing() {
        track.flag(LV_OBJ_FLAG_CLICKABLE).unflag(LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_SCROLL_CHAIN);
        for code in [LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST] {
            track.on(code, slid, kind as usize);
        }
        crate::home::holds_still(track);
    }
    go(S_SET)
}

// ---------------------------------------------------------------- to tap

/// What tapping has made of each, and when it was tapped last.
static COUNTS: Kept<[u16; KINDS.len()]> = Kept::new([0; KINDS.len()]);
/// When each was tapped last, 0 for never.
static TAPPED: Kept<[u32; KINDS.len()]> = Kept::new([0; KINDS.len()]);
fn thrown_at(kind: Kind) -> u32 {
    TAPPED.get()[kind as usize]
}
fn count(kind: Kind) -> u16 {
    COUNTS.get()[kind as usize]
}
pub fn poke_stamp(kind: Kind) -> u32 {
    count(kind) as u32
}
/// A tap on one of them: the counter counts, the others get something by chance.
pub fn poke(n: i32) {
    let mut all = COUNTS.get();
    let Some(c) = all.get_mut(n as usize) else { return };
    let chance = unsafe { lv_tick_get() }.wrapping_mul(2654435761) >> 16;
    // The upper part always changes, so that the same side twice is still a throw.
    *c = if n == Kind::Counter as i32 { c.wrapping_add(1) } else { (*c & 0xff00).wrapping_add(0x100) | (chance % 240) as u16 };
    COUNTS.set(all);
    let mut tapped = TAPPED.get();
    tapped[n as usize] = unsafe { lv_tick_get() }.max(1);
    TAPPED.set(tapped);
}
fn pokes(kind: Kind) -> Action {
    Do::Poke.action(kind as i32)
}

pub fn dice(b: Obj, w: i32, h: i32) -> Action {
    toys::throw(b, Kind::Dice, w, h, count(Kind::Dice) as u32 % 256 % 6 + 1, thrown_at(Kind::Dice));
    pokes(Kind::Dice)
}
pub fn coin(b: Obj, w: i32, h: i32) -> Action {
    let side = count(Kind::Coin) as u32 % 2;
    toys::throw(b, Kind::Coin, w, h, side, thrown_at(Kind::Coin));
    let room = (w.min(h) - 24) * 2 / 3;
    toys::label(Kind::Coin, big(b, word(if side == 0 { c"Heads" } else { c"Tails" }).as_ptr(), INK, (0, 0), (room, room)));
    pokes(Kind::Coin)
}
pub fn counter(b: Obj, w: i32, h: i32) -> Action {
    let t = theme();
    let number = big(b, Text::<8>::new().num(count(Kind::Counter) as i32, 1).as_ptr(), t.ink, (0, -14), (w - 32, h - 50));
    b.text(c"Tap to count", plain(), t.quiet).align(LV_ALIGN_BOTTOM_MID, 0, -14);
    arrives(number, Kind::Counter, -14);
    pokes(Kind::Counter)
}
/// What a tap has just brought springs into its place.
fn arrives(o: Obj, kind: Kind, y: i32) {
    if thrown_at(kind) != 0 && unsafe { lv_tick_get() }.wrapping_sub(thrown_at(kind)) < 200 {
        unsafe { ui_slide(o.0, y - 34, y, 320) };
    }
}

static LINES: [&CStr; 16] = [
    c"A small start is a start", c"Pick one thing for today", c"Resting is a skill too", c"Done comes before perfect",
    c"One step past yesterday will do", c"Time for a glass of water", c"Rush it and do it twice", c"A good question is half the answer",
    c"Slow still gets there", c"Not sure? Ask now", c"Open a window", c"A laugh solves half of it",
    c"Never trust \"one more round\"", c"Slept well, went well", c"Call someone you are thankful for", c"You are never younger than now",
];
pub fn fortune(b: Obj, w: i32, h: i32) -> Action {
    let (t, now) = (theme(), moment());
    let at = now.month as usize * 31 + now.day as usize + count(Kind::Fortune) as usize % 256;
    let words = word(LINES[at % LINES.len()]).as_ptr();
    let size = if h > 170 && w > 300 { 32 } else { 22 };
    let room = w - 48;
    let most = ((h - 56) / (size * 5 / 4)).clamp(1, 4);
    b.text(c"A word for today", plain(), t.quiet).align(LV_ALIGN_TOP_LEFT, 24, 14);
    let tall = most.min((unsafe { ui_text_width(words, bold(size)) } + room - 1) / room + 1);
    let line = news::lines(b, words, bold(size), t.ink, (24, 44), room, tall.min(most));
    arrives(line, Kind::Fortune, 44);
    pokes(Kind::Fortune)
}
