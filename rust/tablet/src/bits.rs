//! Small widgets: covers, lists, what the device has to tell, sliders, and things to tap for fun.

use core::ffi::{c_char, c_void, CStr};

use crate::c::*;
use crate::dash::{Kind, KINDS};
use crate::faces::big;
use crate::home::{holds, is_editing, Do};
use crate::lv::*;
use crate::paper::Paper;
use crate::text::Text;
use crate::{games, news, solo, toys, widgets};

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
        b.line(name, bold(22), WHITE, 18, h - 60, w - 36);
        b.line(under, plain(), 0xd8d8de, 18, h - 33, w - 36);
    }
}

pub fn cover(b: Obj, w: i32, h: i32) -> Action {
    let n = solo::now();
    let from = if n.song.id[0] == 0 { core::ptr::null() } else { unsafe { foil_solo_whole(n.song.id.as_ptr()) } };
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
    let n = ((h - 16) / TALL).min(games::count());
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
            news::lines(k, unsafe { ui_system_words(g.at) }, plain(), t.quiet, (62, 28), w - 90, 1);
        }
    }
    go(S_HOME)
}

pub fn battery(b: Obj, w: i32, h: i32) -> Action {
    let t = theme();
    let mut charging = false;
    let percent = unsafe { ui_battery_now(&mut charging) };
    let (full, words) = if percent < 0 { (100, c"전원 연결") } else { (percent, if charging { c"충전 중" } else { c"배터리" }) };
    let (pw, ph) = ((w - 40).min((h - 50) * 5 / 2), (h - 58).min((w - 40) * 2 / 3));
    if let Some((o, px)) = sheet(b, pw, ph) {
        let mut p = Paper { px, w: pw as usize, h: ph as usize };
        p.fill(t.card);
        let (wide, mid) = (ph as f32 - 4.0, ph as f32 / 2.0);
        let (from, to) = (wide / 2.0 + 2.0, pw as f32 - wide / 2.0 - 12.0);
        p.line((pw as f32 - 6.0, mid - ph as f32 * 0.12), (pw as f32 - 6.0, mid + ph as f32 * 0.12), 6.0, t.quiet);
        p.line((from, mid), (to.max(from), mid), wide, t.line);
        let color = if full < 20 && !charging { ALERT } else { 0x5fd39a };
        p.line((from, mid), (from + (to - from).max(0.0) * full as f32 / 100.0, mid), wide, color);
        o.align(LV_ALIGN_CENTER, 0, -13);
    }
    if percent >= 0 {
        big(b, Text::<8>::new().num(full, 1).add(b"%").as_ptr(), t.ink, (-5, -13), (pw - 30, ph));
    } else {
        b.icon(fixed!(foil_icon_bolt), INK).align(LV_ALIGN_CENTER, -5, -13);
    }
    b.text(words, plain(), t.quiet).align(LV_ALIGN_BOTTOM_MID, 0, -10);
    go(S_SET)
}

pub fn signal(b: Obj, w: i32, h: i32) -> Action {
    let t = theme();
    let is_up = unsafe { foil_wifi_state() } == FOIL_WIFI_UP;
    b.badge(fixed!(foil_icon_wifi), (h - 60).min(w - 40).clamp(48, 110)).align(LV_ALIGN_CENTER, 0, -14);
    let name = if is_up { unsafe { foil_wifi_name() } } else { word(c"연결 안 됨").as_ptr() };
    let l = news::lines(b, name, plain(), if is_up { t.ink } else { ALERT }, (0, 0), (unsafe { ui_text_width(name, plain()) } + 2).min(w - 20), 1);
    l.align(LV_ALIGN_BOTTOM_MID, 0, -10);
    go(S_WIFI)
}

// ---------------------------------------------------------------- sliders

fn level(kind: Kind) -> i32 {
    unsafe { if kind as u8 == Kind::Sound as u8 { foil_settings.volume } else { ui_lit() } }
}
unsafe extern "C" fn slid(e: *mut c_void) {
    let track = Obj(lv_event_get_target(e));
    let is_sound = lv_event_get_user_data(e) as usize == Kind::Sound as usize;
    let code = lv_event_get_code(e);
    if code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST {
        return foil_settings_save();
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
/// The lit part is the track's first child, its number the third.
fn lay_level(track: Obj, w: i32, h: i32, level: i32) {
    unsafe {
        let lit = Obj(lv_obj_get_child(track.0, 0));
        let least = if h >= w && h > 150 { 78 } else { 2 * CARD };
        if h >= w {
            let tall = least + (h - least).max(0) * level / 100;
            lv_obj_set_size(lit.0, w, tall);
            lit.pos(0, h - tall);
        } else {
            lv_obj_set_size(lit.0, least + (w - least).max(0) * level / 100, h);
        }
        let number = lv_obj_get_child(track.0, 2);
        if !number.is_null() {
            // On the lit part it is ink, or it could not be read.
            let number = Obj(number);
            if h >= w {
                // It rides on the edge: above it while there is room, below it after.
                let edge = h - (least + (h - least).max(0) * level / 100);
                let is_above = edge >= 48;
                number.ink(if is_above { theme().quiet } else { INK }).align(LV_ALIGN_TOP_MID, 0, if is_above { edge - 38 } else { edge + 12 });
            } else {
                number.ink(if level > 72 { INK } else { theme().quiet });
            }
            let number = number.0;
            lv_label_set_text(number, Text::<8>::new().num(level, 1).as_ptr());
        }
    }
}
/// The whole widget is the slider.
pub fn slider(b: Obj, w: i32, h: i32, kind: Kind) -> Action {
    let t = theme();
    let track = b.plate(0, 0, w, h, t.line, CARD);
    track.plate(0, 0, w, h, if kind as u8 == Kind::Sound as u8 { 0xf6f3ec } else { BUTTER }, CARD);
    let icon = if kind as u8 == Kind::Sound as u8 { fixed!(foil_icon_sound) } else { fixed!(foil_icon_sun) };
    let (icon_at, number_at) = if h >= w { ((LV_ALIGN_BOTTOM_MID, 0, if h > 150 { -40 } else { -14 }), (LV_ALIGN_TOP_MID, 0, 16)) } else { ((LV_ALIGN_LEFT_MID, 14, 0), (LV_ALIGN_RIGHT_MID, -20, 0)) };
    track.icon(icon, INK).align(icon_at.0, icon_at.1, icon_at.2);
    if h > 130 || w > 200 {
        track.text(c"", bold(26), t.quiet).align(number_at.0, number_at.1, number_at.2);
    }
    if h > 150 && h >= w {
        track.text(crate::widgets::face(kind).1, bold(16), INK).align(LV_ALIGN_BOTTOM_MID, 0, -12);
    }
    lay_level(track, w, h, level(kind));
    if !is_editing() {
        track.flag(LV_OBJ_FLAG_CLICKABLE).unflag(LV_OBJ_FLAG_GESTURE_BUBBLE);
        for code in [LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST] {
            track.on(code, slid, kind as usize);
        }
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
    toys::label(Kind::Coin, big(b, word(if side == 0 { c"앞" } else { c"뒤" }).as_ptr(), INK, (0, 0), (room, room)));
    pokes(Kind::Coin)
}
pub fn counter(b: Obj, w: i32, h: i32) -> Action {
    let t = theme();
    let number = big(b, Text::<8>::new().num(count(Kind::Counter) as i32, 1).as_ptr(), t.ink, (0, -14), (w - 32, h - 50));
    b.text(c"눌러서 셉니다", plain(), t.quiet).align(LV_ALIGN_BOTTOM_MID, 0, -14);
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
    c"작게 시작해도 시작입니다", c"오늘 할 일을 하나만 고릅니다", c"쉬는 것도 실력입니다", c"완벽보다 완성이 먼저입니다",
    c"어제보다 한 걸음이면 됩니다", c"물 한 잔 마실 시간입니다", c"서두르면 두 번 합니다", c"좋은 질문이 답의 절반입니다",
    c"느려도 멈추지 않으면 갑니다", c"모르면 지금 물어봅니다", c"창문을 열어 보십시오", c"웃으면 반은 풀립니다",
    c"한 판만 더는 믿지 않습니다", c"잘 잔 날이 잘 된 날입니다", c"고마운 사람에게 연락합니다", c"지금 이 순간이 제일 젊습니다",
];
pub fn fortune(b: Obj, w: i32, h: i32) -> Action {
    let (t, now) = (theme(), moment());
    let at = now.month as usize * 31 + now.day as usize + count(Kind::Fortune) as usize % 256;
    let words = word(LINES[at % LINES.len()]).as_ptr();
    let size = if h > 170 && w > 300 { 32 } else { 22 };
    let room = w - 48;
    let most = ((h - 56) / (size * 5 / 4)).clamp(1, 4);
    b.text(c"오늘의 한마디", plain(), t.quiet).align(LV_ALIGN_TOP_LEFT, 24, 14);
    let tall = most.min((unsafe { ui_text_width(words, bold(size)) } + room - 1) / room + 1);
    let line = news::lines(b, words, bold(size), t.ink, (24, 44), room, tall.min(most));
    arrives(line, Kind::Fortune, 44);
    pokes(Kind::Fortune)
}
