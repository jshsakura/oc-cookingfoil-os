//! The home of Home Assistant (core/ha.h): a page of tiles for every room, the page on which a phone tells where it is,
//! and what of it lies on the home. Bars are pulled; everything else is pressed.

use core::ffi::{c_char, c_void, CStr};

use crate::c::*;
use crate::frame::{is_tall, page_stage, BODY, EDGE, TOP};
use crate::home::{holds, holds_still, is_editing, Do};
use crate::lv::*;
use crate::parts::{self, Look};
use crate::shelve::Shelf;
use crate::text::Text;
use crate::dash::Kind;
use crate::faces;

type Thing = foil_ha_thing_t;

const GAP: i32 = 14;
const TABS: i32 = 52;
const ROW: i32 = 158;
/// From the edge of a tile to what is on it.
const IN: i32 = 18;
const BAR: i32 = 46;
const HEATS: u32 = 0xff8a5c;
const COOLS: u32 = 0x5cb4ff;
/// A token is not made in a moment: so long the page for the phone stays open.
const ASKS_MS: u32 = 10 * 60_000;
/// The phone still has to hear that it worked.
const TOLD_MS: u32 = 2500;
/// What is pulled follows the finger, but is not told of every dot it goes.
const TELL_MS: u32 = 350;

// Keys of the app.
const K_LINK: i32 = 0;
const K_AGAIN: i32 = 1;
const K_FORGET: i32 = 2;
const K_ROOM: i32 = 100;
const K_THING: i32 = 200;
const K_LESS: i32 = 400;
const K_MORE: i32 = 600;
fn key(n: i32) -> Action {
    act(A_TOOL, n)
}

#[derive(Clone, Copy, PartialEq)]
enum View { Rooms, Link, Ask }
static VIEW: Kept<View> = Kept::new(View::Rooms);
static ROOM: Kept<i32> = Kept::new(0);
/// How far the tiles are pushed up, and what they lie on.
static PUSHED: Kept<i32> = Kept::new(0);
static BOARD: Kept<Obj> = Kept::new(Obj::NONE);
/// What the page was drawn from.
static SEEN: Kept<(i32, foil_ha_state_t, foil_wifi_state_t)> = Kept::new((-1, 0, 0));
static LAID: Kept<u32> = Kept::new(0);
/// The one to be asked twice was pressed once.
static ARMED: Kept<bool> = Kept::new(false);

/* ---------------------------------------------------------------- what there is */

fn count() -> i32 {
    unsafe { foil_ha_count() }
}
fn thing(i: i32) -> Option<&'static Thing> {
    // It stays where it is; what it says changes only in foil_ha_tick(), on this thread.
    unsafe { foil_ha_thing(i).as_ref() }
}
fn all() -> impl Iterator<Item = (i32, &'static Thing)> {
    (0..count()).filter_map(|i| thing(i).map(|t| (i, t)))
}
fn said(words: &[c_char]) -> &CStr {
    unsafe { CStr::from_ptr(words.as_ptr()) } // ha.c ends all of them
}
fn room_name(r: i32) -> &'static CStr {
    let own = unsafe { CStr::from_ptr(foil_ha_room(r)) };
    if !own.is_empty() {
        own
    } else if unsafe { foil_ha_rooms() } > 1 {
        word(c"Elsewhere")
    } else {
        word(c"Home Assistant")
    }
}
fn tenths(v: f32) -> i32 {
    let v = v * 10.0;
    (if v < 0.0 { v - 0.5 } else { v + 0.5 }) as i32
}
fn degrees(tenths: i32) -> Text<16> {
    let t = Text::new().add(if tenths < 0 { b"-" } else { b"" }).num(tenths.abs() / 10, 1);
    (if tenths % 10 == 0 { t } else { t.add(b".").num(tenths.abs() % 10, 1) }).add("°".as_bytes())
}
fn image_of(t: &Thing) -> Fixed {
    match t.kind {
        FOIL_HA_LIGHT => fixed!(foil_icon_lamp),
        FOIL_HA_CLIMATE => fixed!(foil_icon_cool),
        FOIL_HA_COVER => fixed!(foil_icon_blind),
        FOIL_HA_FAN => fixed!(foil_icon_fan),
        FOIL_HA_MEDIA => fixed!(foil_icon_tv),
        FOIL_HA_LOCK => fixed!(foil_icon_lock),
        FOIL_HA_VACUUM => fixed!(foil_icon_robot),
        FOIL_HA_SCENE => fixed!(foil_icon_scene),
        FOIL_HA_SENSOR => match said(&t.type_).to_bytes() {
            b"temperature" => fixed!(foil_icon_warm),
            b"humidity" => fixed!(foil_icon_drop),
            b"power" => fixed!(foil_icon_bolt),
            _ => fixed!(foil_icon_wind),
        },
        FOIL_HA_CONTACT => match said(&t.type_).to_bytes() {
            b"moisture" => fixed!(foil_icon_drop),
            b"door" | b"window" | b"opening" | b"garage_door" => fixed!(foil_icon_open),
            _ => fixed!(foil_icon_info),
        },
        _ => fixed!(foil_icon_plug),
    }
}
/// Is it a block of the accent while it is on? What is merely open or warm is not.
fn is_lit(t: &Thing) -> bool {
    t.there && t.on && matches!(t.kind, FOIL_HA_LIGHT | FOIL_HA_SWITCH | FOIL_HA_FAN | FOIL_HA_MEDIA | FOIL_HA_VACUUM)
}
fn air_tone(t: &Thing) -> u32 {
    if said(&t.state).to_bytes() == b"cool" { COOLS } else { HEATS }
}
/// Under the degrees, which are written in the ink of the theme.
fn air_fill(t: &Thing) -> u32 {
    if theme().ink & 255 > 128 { shade(air_tone(t), 62) } else { air_tone(t) }
}
/// How it is, in words. `level` as it is under the finger.
fn how(t: &Thing, level: i32) -> Text<64> {
    let say = |w: &'static CStr| Text::new().add(word(w).to_bytes());
    let part = |form: &'static CStr| Text::new().form(word(form), Text::<8>::new().num(level, 1).bytes());
    if !t.there {
        return say(c"Does not answer");
    }
    let state = said(&t.state).to_bytes();
    match t.kind {
        FOIL_HA_LIGHT if t.has_level && level > 0 => part(c"On, brightness %d%%"),
        FOIL_HA_FAN if t.has_level && level > 0 => part(c"On, speed %d%%"),
        FOIL_HA_LIGHT | FOIL_HA_FAN | FOIL_HA_SWITCH => say(if t.on { c"On now" } else { c"Off" }),
        FOIL_HA_COVER if t.has_level && level > 0 && level < 100 => part(c"%d%% open"),
        FOIL_HA_COVER => say(if t.on { c"Stands open" } else { c"Shut" }),
        FOIL_HA_MEDIA => say(if t.on { c"Playing" } else if state == b"paused" { c"Paused" } else { c"At rest" }),
        FOIL_HA_LOCK => say(if t.on { c"Unlocked" } else { c"Locked" }),
        FOIL_HA_VACUUM => say(if t.on { c"Cleaning" } else { c"At rest" }),
        FOIL_HA_CLIMATE => {
            let does = say(match state {
                b"heat" => c"Heating",
                b"cool" => c"Cooling",
                b"dry" => c"Drying",
                b"fan_only" => c"Fan only",
                _ if t.on => c"By itself",
                _ => c"Off",
            });
            if t.now.is_nan() { does } else { does.add(b", ").form(word(c"now %s"), degrees(tenths(t.now)).bytes()) }
        }
        FOIL_HA_CONTACT => say(match (said(&t.type_).to_bytes(), t.on) {
            (b"door" | b"window" | b"opening" | b"garage_door", true) => c"Stands open",
            (b"door" | b"window" | b"opening" | b"garage_door", false) => c"Shut",
            (b"moisture", true) => c"Wet",
            (b"moisture", false) => c"Dry",
            (b"smoke" | b"gas", true) => c"Alarm!",
            (b"smoke" | b"gas", false) => c"All clear",
            (_, true) => c"Somebody is there",
            (_, false) => c"Nobody is there",
        }),
        _ => Text::new(),
    }
}
/// The number of a sensor with one digit after the point, and what it is counted in.
fn reading(t: &Thing) -> Text<32> {
    let state = said(&t.state).to_bytes();
    if !t.there || state == b"unknown" {
        return Text::new().add(b"--");
    }
    let end = state.iter().position(|&c| c == b'.').map_or(state.len(), |at| if state.get(at + 1).is_none_or(|&d| d == b'0') { at } else { at + 2 });
    let number = Text::new().add(state.get(..end).unwrap_or(state));
    match said(&t.unit).to_bytes() {
        unit if unit.starts_with("°".as_bytes()) => number.add("°".as_bytes()),
        b"%" => number.add(b"%"),
        unit => number.add(b" ").add(unit),
    }
}
/// How warm and how damp a room is, and what stands open there.
fn tidings(room: i32) -> Text<96> {
    let (mut air, mut warm, mut damp, mut open) = (f32::NAN, None, None, 0);
    for (_, t) in all().filter(|(_, t)| t.room == room && t.there) {
        match (t.kind, said(&t.type_).to_bytes()) {
            (FOIL_HA_CLIMATE, _) if air.is_nan() => air = t.now,
            (FOIL_HA_SENSOR, b"temperature") if warm.is_none() => warm = Some(reading(t)),
            (FOIL_HA_SENSOR, b"humidity") if damp.is_none() => damp = Some(reading(t)),
            (FOIL_HA_CONTACT, b"door" | b"window" | b"opening" | b"garage_door") => open += t.on as i32,
            _ => {}
        }
    }
    let mut out = Text::<96>::new();
    let mut add = |part: &[u8]| {
        if !out.bytes().is_empty() {
            out = out.add(b", ");
        }
        out = out.add(part);
    };
    match warm {
        Some(w) => add(w.bytes()),
        None if !air.is_nan() => add(degrees(tenths(air)).bytes()),
        None => {}
    }
    if let Some(d) = damp {
        add(Text::<48>::new().add(word(c"Humidity").to_bytes()).add(b" ").add(d.bytes()).bytes());
    }
    if open > 0 {
        add(Text::<48>::new().form(word(c"%d open"), Text::<8>::new().num(open, 1).bytes()).bytes());
    }
    out
}

/// A number that changes when what was put in does (FNV).
#[derive(Clone, Copy)]
struct Sum(u32);
impl Sum {
    const NEW: Sum = Sum(0x811c_9dc5);
    fn add(self, bytes: &[u8]) -> Sum {
        Sum(bytes.iter().fold(self.0 ^ bytes.len() as u32, |s, &b| (s ^ b as u32).wrapping_mul(0x0100_0193)))
    }
    fn num(self, v: u32) -> Sum {
        self.add(&v.to_le_bytes())
    }
    /// All that is seen of it.
    fn thing(self, t: &Thing) -> Sum {
        self.add(said(&t.name).to_bytes()).add(said(&t.state).to_bytes()).num(t.on as u32 | (t.there as u32) << 1 | (t.has_level as u32) << 2 | (t.level as u32) << 8)
            .num(t.want.to_bits()).num(t.now.to_bits())
    }
}

/* ---------------------------------------------------------------- what is pulled */

#[derive(Clone, Copy)]
struct Pull {
    i: i32,
    /// Where the finger came down, and the warmth it was then.
    from: (i32, i32),
    value: i32,
    told_at: u32,
}
static PULL: Kept<Option<Pull>> = Kept::new(None);

/// White with a breath of this colour: how full a bar is on a ground of it.
fn pale(rgb: u32) -> u32 {
    let part = |by: u32| (255 * 5 + (rgb >> by & 255)) / 6 << by;
    part(16) | part(8) | part(0)
}
fn fill_bar(bar: Obj, percent: i32) {
    let (w, h) = unsafe { (lv_obj_get_width(bar.0), lv_obj_get_height(bar.0)) };
    let fill = Obj(unsafe { lv_obj_get_child(bar.0, 0) });
    fill.opacity(if percent > 0 { 255 } else { 0 });
    unsafe { lv_obj_set_size(fill.0, (w * percent.clamp(0, 100) / 100).max(32.min(w)), h) };
}
/// A bar for the finger. What it is a bar of is found again by its number, which stays as long as the tile does.
fn bar(on: Obj, (x, y, w, h): (i32, i32, i32, i32), i: i32, percent: i32, track: u32, fill: u32) -> Obj {
    let b = on.plate(x, y, w, h, track, 16);
    b.plate(0, 0, w, h, fill, 16).unflag(LV_OBJ_FLAG_CLICKABLE);
    unsafe { lv_obj_update_layout(b.0) };
    fill_bar(b, percent);
    if !is_editing() {
        b.flag(LV_OBJ_FLAG_CLICKABLE).unflag(LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_SCROLL_CHAIN);
        unsafe { lv_obj_set_ext_click_area(b.0, 6) };
        for code in [LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST] {
            b.on(code, pulled, i as usize);
        }
        if is_home() {
            holds_still(b);
        }
    }
    b
}
/// On the home a finger that rests on one of these arranges it.
fn is_home() -> bool {
    unsafe { ui_now() == S_MENU }
}
/// From the coldest to the warmest it can be set to.
fn share(t: &Thing, value: i32) -> i32 {
    let (least, most) = (tenths(t.least), tenths(t.most));
    (value - least) * 100 / (most - least).max(1)
}
unsafe extern "C" fn pulled(e: *mut c_void) {
    let (b, i) = (Obj(lv_event_get_target(e)), lv_event_get_user_data(e) as usize as i32);
    let Some(t) = thing(i).filter(|t| t.there) else { return };
    let (mut at, mut area) = (lv_point_t { x: 0, y: 0 }, lv_area_t { x1: 0, y1: 0, x2: 0, y2: 0 });
    lv_indev_get_point(lv_indev_active(), &mut at);
    lv_obj_get_coords(b.0, &mut area);
    let code = lv_event_get_code(e);
    let wide = (area.x2 - area.x1).max(1);
    let is_air = t.kind == FOIL_HA_CLIMATE;
    if is_air && t.want.is_nan() {
        return;
    }
    if code == LV_EVENT_PRESSED {
        let now = if is_air { tenths(t.want) } else { -1 };
        PULL.set(Some(Pull { i, from: (at.x, now), value: now, told_at: lv_tick_get() }));
    }
    let Some(mut p) = PULL.get().filter(|p| p.i == i) else { return };
    let value = if is_air {
        // It goes on from what it was: a finger that only rests there changes nothing.
        let step = tenths(t.step).max(1);
        let to = p.from.1 + (at.x - p.from.0) * (tenths(t.most) - tenths(t.least)) / wide;
        ((to + step / 2) / step * step).clamp(tenths(t.least), tenths(t.most))
    } else {
        ((at.x - area.x1) * 100 / wide).clamp(0, 100)
    };
    let is_over = code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST;
    if value != p.value {
        p.value = value;
        fill_bar(b, if is_air { share(t, value) } else { value });
        if is_air {
            Obj(lv_obj_get_child(b.0, 1)).words(degrees(value).as_ptr());
        } else {
            // The line that says how it is comes right after the name.
            Obj(lv_obj_get_child(lv_obj_get_parent(b.0), 1)).words(how(t, value).as_ptr());
        }
    }
    let has_moved = !is_air || value != p.from.1;
    if has_moved && (is_over || lv_tick_get().wrapping_sub(p.told_at) > TELL_MS) {
        p.told_at = lv_tick_get();
        if is_air { foil_ha_warmth(i, value as f32 / 10.0) } else { foil_ha_level(i, value) }
    }
    PULL.set(if is_over { None } else { Some(p) });
}

/* ---------------------------------------------------------------- the tiles */

/// A thing, or the scenes of the room, which share a tile.
const SCENES: i32 = -1;
#[derive(Clone, Copy)]
struct Tile {
    what: i32,
    at: (i32, i32, i32, i32),
    obj: Obj,
    stamp: u32,
}
const MOST: usize = 96;
static TILES: Afar<([Option<Tile>; MOST], usize)> = Afar::new();
fn tiles() -> Option<&'static mut ([Option<Tile>; MOST], usize)> {
    // One thread, and nobody holds on to it.
    TILES.at(([None; MOST], 0)).map(|t| unsafe { &mut *t })
}

fn is_wide(t: &Thing) -> bool {
    t.kind == FOIL_HA_CLIMATE || (t.has_level && matches!(t.kind, FOIL_HA_LIGHT | FOIL_HA_COVER | FOIL_HA_FAN))
}
fn scenes(room: Option<i32>) -> impl Iterator<Item = (i32, &'static Thing)> {
    all().filter(move |(_, t)| t.kind == FOIL_HA_SCENE && room.is_none_or(|r| r == t.room))
}
const SCENE_KEY: i32 = 54;
const SCENES_ACROSS: i32 = 3;
fn scenes_high(n: i32) -> i32 {
    let rows = (n + SCENES_ACROSS - 1) / SCENES_ACROSS;
    let tall = 72 + rows * (SCENE_KEY + 12) - 12 + IN;
    (tall + GAP + ROW + GAP - 1) / (ROW + GAP)
}

/// Which tiles there are and how large: when this changes the page is laid out anew.
fn layout(room: i32) -> u32 {
    let sum = (0..unsafe { foil_ha_rooms() }).fold(Sum::NEW, |s, r| s.add(room_name(r).to_bytes()));
    all().filter(|(_, t)| t.room == room).fold(sum, |s, (i, t)| s.num(i as u32).add(said(&t.id).to_bytes()).num(is_wide(t) as u32)).0
}
fn stamp_of(what: i32, room: i32) -> u32 {
    if what == SCENES {
        return scenes(Some(room)).fold(Sum::NEW, |s, (_, t)| s.thing(t)).0;
    }
    thing(what).map_or(0, |t| Sum::NEW.thing(t).0)
}

/// What a room shows, the wide ones first: so the rows close.
fn in_order(room: i32) -> impl Iterator<Item = (i32, &'static Thing)> {
    let of = move |wide: bool| all().filter(move |(_, t)| t.room == room && t.kind != FOIL_HA_SCENE && is_wide(t) == wide);
    of(true).chain(of(false))
}
fn draw_tile(on: Obj, what: i32, (x, y, w, h): (i32, i32, i32, i32), room: i32, key: fn(i32) -> Action) -> Obj {
    let t = theme();
    if what == SCENES {
        let b = on.plate(x, y, w, h, t.card, CARD);
        b.text(c"Scenes", bold(20), t.ink).pos(IN, IN);
        let wide = (w - 2 * IN - (SCENES_ACROSS - 1) * 12) / SCENES_ACROSS;
        let n = scenes(Some(room)).count() as i32;
        // A row that is not full is as wide as the others.
        let wide = if n < SCENES_ACROSS { (w - 2 * IN - (n - 1) * 12) / n.max(1) } else { wide };
        let rows = (n + SCENES_ACROSS - 1) / SCENES_ACROSS;
        let top = h - IN - rows * (SCENE_KEY + 12) + 12;
        for (k, (i, s)) in (0..).zip(scenes(Some(room))) {
            let at = (IN + k % SCENES_ACROSS * (wide + 12), top + k / SCENES_ACROSS * (SCENE_KEY + 12), wide, SCENE_KEY);
            scene_key(b, s, at, key(K_THING + i));
        }
        return b;
    }
    let Some(it) = thing(what) else { return on.plate(x, y, w, h, t.card, CARD) };
    let lit = is_lit(it);
    let (ground, ink, quiet) = if lit { (accent(), INK, shade(accent(), 34)) } else { (t.card, if it.there { t.ink } else { t.quiet }, t.quiet) };
    let b = on.plate(x, y, w, h, ground, CARD);
    let is_told = matches!(it.kind, FOIL_HA_SENSOR | FOIL_HA_CONTACT);
    if it.there && !is_told && !is_editing() {
        b.press(if lit { accent_down() } else { t.line }, key(K_THING + what));
    }
    let name = said(&it.name).as_ptr();
    let inside = w - 2 * IN;
    if is_wide(it) {
        b.own_line(name, bold(20), ink, IN, IN - 2, inside - 56);
        b.own_line(how(it, it.level).as_ptr(), plain(), quiet, IN, IN + 26, inside - 56);
        let tone = if lit || !it.on || !it.there { ink } else if it.kind == FOIL_HA_CLIMATE { air_tone(it) } else { accent() };
        b.icon(image_of(it), tone).align(LV_ALIGN_TOP_RIGHT, -IN - 2, IN + 4);
        let y = h - IN - BAR;
        if !it.there {
            return b;
        }
        if it.kind == FOIL_HA_CLIMATE {
            air_bar(b, it, what, (IN, y - 4, inside, BAR + 6), key);
        } else if lit {
            bar(b, (IN, y, inside, BAR), what, it.level, accent_down(), pale(accent()));
        } else {
            bar(b, (IN, y, inside, BAR), what, it.level, t.line, accent());
        }
        return b;
    }
    let tone = if it.there && it.on && !lit { if it.kind == FOIL_HA_LOCK { ALERT } else { accent() } } else { ink };
    let icon = b.icon(image_of(it), tone);
    let side = unsafe { lv_image_get_src_width(icon.0).max(lv_image_get_src_height(icon.0)) };
    icon.pos(IN + (34 - side) / 2, IN + (34 - side) / 2);
    if it.kind == FOIL_HA_SENSOR {
        let value = reading(it);
        let size = faces::fit(value.as_ptr(), inside - 44, 44).min(32);
        b.own_text(value.as_ptr(), bold(size), t.ink).align(LV_ALIGN_TOP_RIGHT, -IN, IN + (34 - size * 5 / 4) / 2);
        b.own_line(name, bold(20), ink, IN, h - IN - 26, inside);
        return b;
    }
    b.own_line(name, bold(20), ink, IN, h - IN - 52, inside);
    b.own_line(how(it, it.level).as_ptr(), plain(), quiet, IN, h - IN - 25, inside);
    b
}
/// Less, the warmth that is asked for on a bar to pull, more.
fn air_bar(b: Obj, it: &Thing, i: i32, (x, y, w, h): (i32, i32, i32, i32), to: fn(i32) -> Action) {
    let t = theme();
    if it.want.is_nan() {
        return;
    }
    for (n, (icon, from)) in (0..).zip([(fixed!(foil_icon_low), K_LESS), (fixed!(foil_icon_up), K_MORE)]) {
        let k = b.plate(x + n * (w - h), y, h, h, t.line, 16);
        k.icon(icon, t.ink).center();
        if !is_editing() {
            k.press(t.paper, to(from + i));
        }
    }
    let want = tenths(it.want);
    let r = bar(b, (x + h + 10, y, w - 2 * (h + 10), h), i, share(it, want), t.line, if it.on { air_fill(it) } else { t.line });
    r.own_text(degrees(want).as_ptr(), bold(32), t.ink).center();
}
fn scene_key(b: Obj, s: &Thing, (x, y, w, h): (i32, i32, i32, i32), action: Action) -> Obj {
    let t = theme();
    let k = b.plate(x, y, w, h, t.line, KEY_ROUND + 2);
    if s.there && !is_editing() {
        k.press(t.paper, action);
    }
    let ink = if s.there { t.ink } else { t.quiet };
    let name = said(&s.name).as_ptr();
    // The picture and the name together in the middle, the picture only where there is room for both.
    let long = unsafe { ui_text_width(name, bold(18)) } + 2;
    let picture = if w >= 120 { 34 } else { 0 };
    let room = long.min(w - 20 - picture);
    let from = (w - picture - room) / 2;
    if picture > 0 {
        k.icon_small(image_of(s), ink, from + 12, 0);
    }
    k.own_line(name, bold(18), ink, from + picture, 0, room).align(LV_ALIGN_LEFT_MID, from + picture, 0);
    k
}

/* ---------------------------------------------------------------- the page of a room */

fn draw_rooms() {
    let state = unsafe { foil_ha_state() };
    let rooms = unsafe { foil_ha_rooms() };
    if count() == 0 {
        parts::page(c"Home Assistant", None);
        let (head, words, again) = match state {
            FOIL_HA_REFUSED => (c"The token was refused", c"Make a new one and send it from a phone", true),
            FOIL_HA_AWAY => (c"No answer yet", c"It keeps trying by itself", false),
            FOIL_HA_READY => (c"Nothing is there to show", c"Lights and switches appear once Home Assistant has them", false),
            _ => (c"Connecting", c"One moment"  , false),
        };
        return parts::nothing(BODY + parts::LINE, fixed!(foil_icon_house), head, word(words).as_ptr(), again.then_some((fixed!(foil_icon_again), c"Connect again", key(K_AGAIN))));
    }
    let room = ROOM.get().clamp(0, rooms - 1);
    ROOM.set(room);
    let (t, page) = (theme(), stage());

    // At the right only what is wrong; the rooms have what is left.
    let mut right = page.page_w - EDGE;
    let trouble = match state {
        FOIL_HA_AWAY => Some(c"Connecting again"),
        FOIL_HA_REFUSED => Some(c"The token was refused"),
        _ => None,
    };
    if let Some(words) = trouble {
        let mark = Obj::root().plate(right - TABS, TOP, TABS, TABS, t.card, CARD).press(t.line, key(K_LINK));
        right -= TABS + 10;
        if state == FOIL_HA_AWAY {
            unsafe { ui_spin(mark.icon(fixed!(foil_icon_again), t.quiet).center().0) };
        } else {
            mark.icon(fixed!(foil_icon_link), ALERT).center();
        }
        if !is_tall() {
            let wide = unsafe { ui_text_width(word(words).as_ptr(), plain()) } + 4;
            Obj::root().text(words, plain(), t.quiet).pos(right - wide, TOP + 13);
            right -= wide + 14;
        }
    }
    draw_tabs(room, rooms, right - EDGE);

    let top = TOP + TABS + GAP;
    let board = Obj::root().plate(0, top, page.page_w, page.page_h - top, t.paper, 0).opacity(0).flag(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    unsafe {
        lv_obj_set_scroll_dir(board.0, LV_DIR_VER);
        lv_obj_set_scrollbar_mode(board.0, LV_SCROLLBAR_MODE_OFF);
        lv_obj_set_style_pad_bottom(board.0, TOP, 0);
    }
    BOARD.set(board);
    let Some((all_tiles, used)) = tiles() else { return };
    *used = 0;
    let across = if is_tall() { 2 } else { 4 };
    let wide = (page.page_w - 2 * EDGE - (across - 1) * GAP) / across;
    let mut shelf = Shelf::new(across as usize);
    let mut put = |what: i32, (w, h): (i32, i32)| {
        let Some((x, y)) = shelf.place(w as usize, h as usize) else { return };
        let Some(to) = all_tiles.get_mut(*used) else { return };
        let at = (EDGE + x as i32 * (wide + GAP), y as i32 * (ROW + GAP), w * wide + (w - 1) * GAP, h * ROW + (h - 1) * GAP);
        *to = Some(Tile { what, at, obj: draw_tile(board, what, at, room, key), stamp: stamp_of(what, room) });
        *used += 1;
    };
    for (i, it) in in_order(room) {
        put(i, (1 + is_wide(it) as i32, 1));
    }
    let n = scenes(Some(room)).count() as i32;
    if n > 0 {
        put(SCENES, (2, scenes_high(n)));
    }
    LAID.set(layout(room));
    unsafe {
        lv_obj_update_layout(board.0);
        lv_obj_scroll_to_y(board.0, PUSHED.get(), false);
    }
}

/// A key for every room, pushed sideways when there are many.
fn draw_tabs(room: i32, rooms: i32, wide: i32) {
    const SPACE: i32 = 10;
    let t = theme();
    let strip = Obj::root().plate(EDGE, TOP, wide, TABS, t.paper, 0).opacity(0).flag(LV_OBJ_FLAG_SCROLLABLE);
    unsafe {
        lv_obj_set_scroll_dir(strip.0, LV_DIR_HOR);
        lv_obj_set_scrollbar_mode(strip.0, LV_SCROLLBAR_MODE_OFF);
    }
    let (mut x, mut middle) = (0, 0);
    for r in 0..rooms {
        let name = room_name(r).as_ptr();
        let w = (unsafe { ui_text_width(name, bold(20)) } + 48).max(76);
        let (ground, ink) = if r == room { (accent(), INK) } else { (t.card, t.quiet) };
        let k = strip.plate(x, 0, w, TABS, ground, PILL).press(if r == room { accent_down() } else { t.line }, key(K_ROOM + r));
        k.own_text(name, bold(20), ink).center();
        if r == room {
            middle = x + w / 2;
        }
        x += w + SPACE;
    }
    if x - SPACE > wide {
        strip.unflag(LV_OBJ_FLAG_GESTURE_BUBBLE);
        unsafe {
            lv_obj_update_layout(strip.0);
            lv_obj_scroll_to_x(strip.0, (middle - wide / 2).clamp(0, x - SPACE - wide), false);
        }
    }
}

/* ---------------------------------------------------------------- how it is reached */

/// The page for the phone was opened, when, and when it worked.
#[derive(Clone, Copy)]
struct Asked {
    is_open: bool,
    since: u32,
    done_at: Option<u32>,
    looked: u32,
}
static ASKED: Kept<Asked> = Kept::new(Asked { is_open: false, since: 0, done_at: None, looked: 0 });

/// Is it one of the places of the menu? How it is connected belongs to the settings.
pub fn is_place() -> bool {
    VIEW.get() == View::Rooms && unsafe { foil_ha_has_token() }
}
/// What the settings say about it, and what opens there.
pub fn link_words() -> &'static CStr {
    match unsafe { foil_ha_state() } {
        FOIL_HA_UNSET => c"Not connected",
        FOIL_HA_REFUSED => c"The token was refused",
        FOIL_HA_AWAY => c"Connecting again",
        _ => c"Connected",
    }
}
pub fn to_link() -> Action {
    Do::House.action(W_LINK)
}
/// It was opened from the settings: a step back leads there.
static FROM_SET: Kept<bool> = Kept::new(false);

fn ask() {
    VIEW.set(View::Ask);
    ASKED.set(Asked { is_open: false, since: unsafe { lv_tick_get() }, done_at: None, looked: 0 });
}
fn alert(state: foil_ha_state_t) -> Option<&'static CStr> {
    match state {
        FOIL_HA_REFUSED => Some(c"The token was refused"),
        FOIL_HA_AWAY => Some(c"Nobody answers there"),
        _ => None,
    }
}

fn draw_ask() {
    parts::page(c"Home Assistant", None);
    let is_open = unsafe { foil_share_ask() };
    let was = ASKED.get();
    ASKED.set(Asked { is_open, ..was });
    if !is_open {
        let wifi = unsafe { foil_wifi_state() };
        let comes = matches!(wifi, FOIL_WIFI_JOINING | FOIL_WIFI_ASLEEP | FOIL_WIFI_UP);
        let (head, words) = if comes { (c"Connecting", c"One moment") } else { (c"Needs Wi-Fi", c"A phone on the same Wi-Fi sends the address") };
        return parts::nothing(BODY + parts::LINE, fixed!(foil_icon_house), head, word(words).as_ptr(), (!comes).then_some((fixed!(foil_icon_wifi), c"Wi-Fi", go(S_WIFI))));
    }
    if was.done_at.is_some() {
        return parts::nothing(BODY + parts::LINE, fixed!(foil_icon_check), c"Connected", word(c"The rooms are on their way").as_ptr(), None);
    }
    let (t, b, tall) = (theme(), parts::body(), is_tall());
    let (w, h) = (stage().page_w - 2 * EDGE, stage().page_h - BODY - TOP);
    const SIDE: i32 = 260;
    const EDGES: i32 = 20;
    // The code on white, whatever the theme: a phone has to read it.
    let whole = SIDE + 2 * EDGES;
    let (cx, cy) = if tall { ((w - whole) / 2, 20) } else { (40, (h - whole - 44) / 2) };
    let code = b.plate(cx, cy, whole, whole, WHITE, CARD);
    let to = unsafe { foil_share_address() };
    Obj(unsafe { ui_code(code.0, to, SIDE) }).center();
    let line = b.own_text(to, plain(), t.quiet);
    unsafe {
        lv_obj_set_width(line.0, whole + 60);
        lv_obj_set_style_text_align(line.0, LV_TEXT_ALIGN_CENTER, 0);
    }
    line.pos(cx - 30, cy + whole + 12);
    let (x, mut y) = if tall { (40, cy + whole + 80) } else { (cx + whole + 56, cy) };
    let room = w - x - 30;
    for (n, words) in (1..).zip([
        c"Scan the code with a phone on the same Wi-Fi",
        c"In Home Assistant open your profile, then Security, and make a long-lived access token",
        c"Paste the token on the page the phone opened",
    ]) {
        let dot = b.plate(x, y, 34, 34, accent(), PILL);
        dot.text_at(Text::<4>::new().num(n, 1).as_ptr(), bold(18), INK).center();
        let l = b.text(words, plain(), t.ink).pos(x + 50, y + 4);
        unsafe {
            lv_obj_set_width(l.0, room - 50);
            lv_obj_update_layout(l.0);
            y += lv_obj_get_height(l.0).max(34) + 26;
        }
    }
    let state = if unsafe { foil_ha_has_token() } { unsafe { foil_ha_state() } } else { FOIL_HA_UNSET };
    let row = b.row(10).pos(x, y + 6);
    if let Some(words) = alert(state) {
        row.icon(fixed!(foil_icon_info), ALERT);
        row.text(words, bold(20), ALERT);
    } else {
        unsafe { ui_spin(row.icon(fixed!(foil_icon_again), t.quiet).0) };
        row.text(if state == FOIL_HA_WAITING { c"Connecting" } else { c"Waiting for the phone" }, plain(), t.quiet);
    }
}

fn draw_link() {
    parts::page(c"Home Assistant", None);
    let state = unsafe { foil_ha_state() };
    let (t, b) = (theme(), parts::body());
    b.plate(0, 0, 84, 84, t.card, 24).align(LV_ALIGN_CENTER, 0, -128).icon_duo(fixed!(foil_icon_house)).center();
    let head = match state {
        FOIL_HA_READY => c"Connected",
        FOIL_HA_REFUSED => c"The token was refused",
        _ => c"Connecting again",
    };
    b.text(head, bold(26), if state == FOIL_HA_REFUSED { ALERT } else { t.ink }).align(LV_ALIGN_CENTER, 0, -56);
    b.own_text(unsafe { foil_ha_address() }, plain(), t.quiet).align(LV_ALIGN_CENTER, 0, -20);
    let row = b.row(12);
    parts::pill(row, Some(fixed!(foil_icon_again)), c"Connect again", Look::Main, key(K_AGAIN));
    parts::pill(row, Some(fixed!(foil_icon_trash)), if ARMED.get() { c"Press again to disconnect" } else { c"Disconnect" }, if ARMED.get() { Look::Chosen } else { Look::Raised }, key(K_FORGET));
    row.align(LV_ALIGN_CENTER, 0, 48);
}

/// What the phone sent, and what came of it.
fn hear() {
    let mut asked = ASKED.get();
    let now = unsafe { lv_tick_get() };
    if let Some(at) = asked.done_at {
        if now.wrapping_sub(at) >= TOLD_MS {
            unsafe { foil_share_close() };
            VIEW.set(View::Rooms);
            FROM_SET.set(false);
            ROOM.set(0);
            turn();
        }
        return;
    }
    if asked.is_open && now.wrapping_sub(asked.since) >= ASKS_MS {
        unsafe { foil_share_close() };
        VIEW.set(View::Rooms);
        return unsafe { ui_go(S_MENU) };
    }
    if !asked.is_open {
        if now.wrapping_sub(asked.looked) > 400 {
            ASKED.set(Asked { looked: now, ..asked });
            if unsafe { foil_share_ask() } {
                again();
            }
        }
        return;
    }
    let mut address: [c_char; FOIL_SHARE_ADDRESS as usize] = [0; FOIL_SHARE_ADDRESS as usize];
    let mut token: [c_char; FOIL_SHARE_TOKEN as usize] = [0; FOIL_SHARE_TOKEN as usize];
    unsafe {
        if foil_share_told(address.as_mut_ptr(), token.as_mut_ptr()) {
            let is_good = foil_ha_set_address(address.as_ptr()) && foil_ha_set_token(token.as_ptr());
            for at in token.iter_mut() {
                core::ptr::write_volatile(at, 0);
            }
            asked.since = now;
            ASKED.set(asked);
            foil_share_reply(if is_good { b'w' } else { b'x' } as c_char);
            return again();
        }
        if !foil_ha_has_token() || SEEN.get().1 == foil_ha_state() {
            return;
        }
        match foil_ha_state() {
            FOIL_HA_REFUSED => foil_share_reply(b'n' as c_char),
            FOIL_HA_AWAY => foil_share_reply(b'a' as c_char),
            FOIL_HA_READY => {
                foil_share_reply(b'y' as c_char);
                ASKED.set(Asked { done_at: Some(now), ..asked });
                foil_chime(CHIME_DONE);
            }
            _ => {}
        }
    }
}

/* ---------------------------------------------------------------- the app */

fn look() -> (i32, foil_ha_state_t, foil_wifi_state_t) {
    unsafe { (foil_ha_seen(), foil_ha_state(), foil_wifi_state()) }
}
/// Nothing that was drawn is there any more.
pub fn forget() {
    BOARD.set(Obj::NONE);
    PULL.set(None);
    if let Some((_, used)) = tiles_there() {
        *used = 0;
    }
}
/// Without making room for them.
fn tiles_there() -> Option<&'static mut ([Option<Tile>; MOST], usize)> {
    if LAID.get() == 0 { None } else { tiles() }
}

#[no_mangle]
extern "C" fn ui_tab_house() {
    page_stage();
    SEEN.set(look());
    if VIEW.get() != View::Ask && !unsafe { foil_ha_has_token() } {
        ask();
    }
    match VIEW.get() {
        View::Ask => draw_ask(),
        View::Link => draw_link(),
        View::Rooms => draw_rooms(),
    }
}

fn warmer(i: i32, by: f32) {
    if let Some(t) = thing(i).filter(|t| !t.want.is_nan()) {
        unsafe { foil_ha_warmth(i, t.want + by * t.step) };
    }
}
/// The tiles show by themselves what came of a press: nothing else is drawn anew for it.
#[no_mangle]
extern "C" fn ui_tab_house_key(n: i32) {
    let was_armed = ARMED.replace(false);
    match n {
        K_LINK => {
            VIEW.set(View::Link);
            turn();
        }
        K_AGAIN => {
            ask();
            turn();
        }
        K_FORGET if was_armed => {
            unsafe { foil_ha_forget() };
            ask();
            turn();
        }
        K_FORGET => {
            ARMED.set(true);
            again();
        }
        _ if n >= K_MORE => warmer(n - K_MORE, 1.0),
        _ if n >= K_LESS => warmer(n - K_LESS, -1.0),
        _ if n >= K_THING => unsafe { foil_ha_press(n - K_THING) },
        _ => to_room(n - K_ROOM),
    }
}
fn to_room(r: i32) {
    if r != ROOM.get() && r >= 0 && r < unsafe { foil_ha_rooms() } {
        ROOM.set(r);
        PUSHED.set(0);
        again();
    }
}
/// A drag to the side goes on to the next room. False when there is none there.
#[no_mangle]
extern "C" fn ui_tab_house_swipe(by: i32) -> bool {
    let to = ROOM.get() + by;
    if VIEW.get() != View::Rooms || count() == 0 || to < 0 {
        return false;
    }
    to_room(to);
    true
}

#[no_mangle]
extern "C" fn ui_tab_house_tick(showing: bool) {
    static WAS: Kept<bool> = Kept::new(false);
    if !showing {
        if WAS.replace(false) {
            if VIEW.get() == View::Ask {
                unsafe { foil_share_close() };
            }
            VIEW.set(View::Rooms);
            FROM_SET.set(false);
            ARMED.set(false);
        }
        return;
    }
    WAS.set(true);
    wanted();
    unsafe { foil_ha_tick() };
    if VIEW.get() == View::Ask {
        hear();
        if VIEW.get() != View::Ask {
            return;
        }
    }
    let (was, now) = (SEEN.get(), look());
    let is_pressed = unsafe { lv_indev_get_state(lv_indev_get_next(core::ptr::null_mut())) == LV_INDEV_STATE_PRESSED };
    let board = BOARD.get();
    if !board.is_none() {
        PUSHED.set(unsafe { lv_obj_get_scroll_y(board.0) });
    }
    if was == now || is_pressed {
        return; // nothing is taken away under a finger
    }
    if VIEW.get() != View::Rooms {
        // The address and the code stay; only how it goes is told.
        if (was.1, was.2) != (now.1, now.2) {
            again();
        }
        return SEEN.set(now);
    }
    if was.1 != now.1 || board.is_none() || layout(ROOM.get()) != LAID.get() {
        return again();
    }
    SEEN.set(now);
    let Some((all_tiles, used)) = tiles_there() else { return };
    let kept = stage();
    page_stage();
    for tile in all_tiles.iter_mut().take(*used).flatten() {
        let stamp = stamp_of(tile.what, ROOM.get());
        if stamp == tile.stamp {
            continue;
        }
        unsafe {
            let place = lv_obj_get_index(tile.obj.0);
            lv_obj_delete(tile.obj.0);
            tile.obj = draw_tile(board, tile.what, tile.at, ROOM.get(), key);
            lv_obj_move_to_index(tile.obj.0, place);
        }
        tile.stamp = stamp;
    }
    set_stage(kept);
}

/// How it is connected, wherever that was asked for.
#[no_mangle]
extern "C" fn ui_tab_house_link() {
    widget_key(W_LINK);
}

#[no_mangle]
extern "C" fn ui_tab_house_back() -> bool {
    if VIEW.get() == View::Ask {
        unsafe { foil_share_close() };
    }
    ARMED.set(false);
    let was = VIEW.replace(View::Rooms);
    if FROM_SET.replace(false) || was == View::Rooms || !unsafe { foil_ha_has_token() } {
        return false;
    }
    turn();
    true
}
/// The page for the phone is open: the glass stays lit.
#[no_mangle]
extern "C" fn ui_tab_house_asks() -> bool {
    VIEW.get() == View::Ask && ASKED.get().is_open && unsafe { lv_tick_get() }.wrapping_sub(ASKED.get().since) < ASKS_MS
}

/* ---------------------------------------------------------------- on the home */

/// It is on the glass: it is kept fresh, and the network with it.
fn wanted() {
    unsafe {
        if foil_ha_has_token() {
            foil_ha_want();
            if foil_wifi_state() == FOIL_WIFI_ASLEEP {
                foil_net_use();
            }
        }
    }
}

/// The room and the lamp that lie on the home, by the names they have there.
#[derive(Clone, Copy)]
struct Picked {
    room: Text<48>,
    lamp: Text<72>,
}
static PICKED: Kept<Option<Picked>> = Kept::new(None);
fn file() -> Text<200> {
    Text::new().add(unsafe { CStr::from_ptr(ui_home_dir()) }.to_bytes()).add(b"/config/house.conf")
}
fn picked() -> Picked {
    if let Some(p) = PICKED.get() {
        return p;
    }
    let mut p = Picked { room: Text::new(), lamp: Text::new() };
    let mut n = 0;
    unsafe {
        let text = foil_read_file(file().as_ptr(), 200, &mut n);
        if !text.is_null() {
            let mut lines = core::slice::from_raw_parts(text.cast::<u8>(), n).split(|&c| c == b'\n');
            p = Picked { room: Text::new().add(lines.next().unwrap_or(&[])), lamp: Text::new().add(lines.next().unwrap_or(&[])) };
            foil_big_free(text.cast());
        }
    }
    PICKED.set(Some(p));
    p
}
fn pick(p: Picked) {
    PICKED.set(Some(p));
    let text = Text::<200>::new().add(p.room.bytes()).add(b"\n").add(p.lamp.bytes()).add(b"\n");
    unsafe { foil_write_file(file().as_ptr(), text.as_ptr().cast(), text.bytes().len()) };
}
fn room_here() -> i32 {
    let p = picked();
    (0..unsafe { foil_ha_rooms() }).find(|&r| kept_name(r).bytes() == p.room.bytes()).unwrap_or(0)
}
/// What is in no room is a room without a name; until one is picked nothing is kept at all.
fn kept_name(r: i32) -> Text<48> {
    let name = unsafe { CStr::from_ptr(foil_ha_room(r)) }.to_bytes();
    Text::new().add(if name.is_empty() { b"-" } else { name })
}
fn lamp_here() -> Option<(i32, &'static Thing)> {
    let p = picked();
    let lamps = || all().filter(|(_, t)| t.kind == FOIL_HA_LIGHT);
    lamps().find(|(_, t)| said(&t.id).to_bytes() == p.lamp.bytes()).or_else(|| lamps().next())
}
pub fn is_lamp_lit() -> bool {
    lamp_here().is_some_and(|(_, t)| is_lit(t))
}
/// What of a room one presses on the home.
fn handy(room: i32) -> impl Iterator<Item = (i32, &'static Thing)> {
    all().filter(move |(_, t)| t.room == room && !matches!(t.kind, FOIL_HA_SCENE | FOIL_HA_SENSOR | FOIL_HA_CONTACT))
}

/// Changes only when what these three show does. Asked for all the time, so it is counted once for every answer.
pub fn widget_stamp(kind: Kind) -> u32 {
    static COUNTED: Kept<(i32, [u32; 3])> = Kept::new((-1, [0; 3]));
    wanted();
    let seen = unsafe { foil_ha_seen() };
    if COUNTED.get().0 != seen {
        let is_away = matches!(unsafe { foil_ha_state() }, FOIL_HA_AWAY | FOIL_HA_REFUSED) as u32;
        let first = Sum::NEW.num(unsafe { foil_ha_has_token() } as u32 | is_away << 1 | (count() as u32) << 2);
        let room = room_here();
        let house = handy(room).fold(first.add(room_name(room).to_bytes()).add(tidings(room).bytes()), |s, (i, t)| s.num(i as u32).thing(t));
        let lamp = lamp_here().map_or(first, |(i, t)| first.num(i as u32).thing(t));
        let scenes = scenes(None).fold(first, |s, (i, t)| s.num(i as u32).thing(t));
        COUNTED.set((seen, [house.0, lamp.0, scenes.0]));
    }
    COUNTED.get().1[match kind { Kind::House => 0, Kind::Lamp => 1, _ => 2 }] ^ PICKS.get()
}
/// Goes up when another room or lamp is picked.
static PICKS: Kept<u32> = Kept::new(0);

const W_OPEN: i32 = 0;
const W_NEXT_ROOM: i32 = 1;
const W_NEXT_LAMP: i32 = 2;
const W_LINK: i32 = 3;
/// And from here on the keys of the page itself.
const W_KEY: i32 = 10;
fn home_key(n: i32) -> Action {
    Do::House.action(W_KEY + n)
}
pub fn open() {
    unsafe { ui_app_show(&raw const ui_app_house) }
}
pub fn widget_key(n: i32) {
    match n {
        W_OPEN => {
            ROOM.set(room_here());
            PUSHED.set(0);
            open();
        }
        W_NEXT_ROOM => {
            let to = (room_here() + 1) % unsafe { foil_ha_rooms() }.max(1);
            pick(Picked { room: kept_name(to), ..picked() });
            PICKS.set(PICKS.get() + 1);
        }
        W_NEXT_LAMP => {
            let now = lamp_here().map_or(-1, |(i, _)| i);
            let lamps = || all().filter(|(_, t)| t.kind == FOIL_HA_LIGHT);
            if let Some((_, t)) = lamps().find(|&(i, _)| i > now).or_else(|| lamps().next()) {
                pick(Picked { lamp: Text::new().add(said(&t.id).to_bytes()), ..picked() });
                PICKS.set(PICKS.get() + 1);
            }
        }
        W_LINK => {
            VIEW.set(View::Link);
            FROM_SET.set(true);
            open();
        }
        _ => ui_tab_house_key(n - W_KEY),
    }
}

/// What a widget says while there is nothing of the home yet. True when that was all.
fn is_bare(b: Obj, image: Fixed) -> bool {
    if count() > 0 {
        return false;
    }
    let t = theme();
    let words = if !unsafe { foil_ha_has_token() } { c"Connect Home Assistant\nin the settings" } else { alert(unsafe { foil_ha_state() }).unwrap_or(c"Connecting") };
    let l = b.text(words, plain(), t.quiet);
    let tall = unsafe {
        lv_obj_set_style_text_align(l.0, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_update_layout(b.0);
        lv_obj_set_width(l.0, lv_obj_get_width(b.0) - 24);
        lv_obj_update_layout(l.0);
        lv_obj_get_height(l.0)
    };
    l.align(LV_ALIGN_CENTER, 0, 19);
    b.icon(image, t.ink).align(LV_ALIGN_CENTER, 0, -(tall + 8) / 2);
    true
}
/// The key at the corner to the next of several.
fn next_key(b: Obj, w: i32, action: Action) {
    let t = theme();
    let k = b.plate(w - 52, 10, 42, 42, t.line, KEY_ROUND);
    k.icon_small(fixed!(foil_icon_next), t.ink, 21, 0);
    if !is_editing() {
        k.press(t.paper, action);
    }
}

pub fn room_widget(b: Obj, w: i32, h: i32) -> Action {
    const SPACE: i32 = 10;
    const HEAD: i32 = 74;
    let action = Do::House.action(W_OPEN);
    if is_bare(b, fixed!(foil_icon_house)) {
        return action;
    }
    let (t, room) = (theme(), room_here());
    let has_next = unsafe { foil_ha_rooms() } > 1;
    b.own_line(room_name(room).as_ptr(), bold(22), t.ink, IN, 12, w - 2 * IN - if has_next { 44 } else { 0 });
    let trouble = alert(unsafe { foil_ha_state() });
    let words = if trouble.is_some() { Text::new().add(word(c"Connecting again").to_bytes()) } else { tidings(room) };
    b.own_line(words.as_ptr(), plain(), t.quiet, IN, 41, w - 2 * IN - if has_next { 44 } else { 0 });
    if has_next {
        next_key(b, w, Do::House.action(W_NEXT_ROOM));
    }
    let n = handy(room).count() as i32;
    let (wide, high) = (w - 28, h - HEAD - 14);
    if n == 0 || high < 50 {
        return action;
    }
    if wide >= 380 && high >= 300 {
        large_room(b, room, (14, HEAD, wide, high));
        return action;
    }
    // As many as fit, in keys that are as nearly square as they get.
    let n = n.min(((wide + SPACE) / 94) * ((high + SPACE) / 80).max(1)).max(1);
    let size = |across: i32| {
        let down = (n + across - 1) / across;
        ((wide - (across - 1) * SPACE) / across, (high - (down - 1) * SPACE) / down)
    };
    let across = (1..=n).filter(|&a| size(a).0 >= 84).min_by_key(|&a| { let (w, h) = size(a); (w - h).abs() }).unwrap_or(1);
    let (kw, kh) = size(across);
    for (at, (i, it)) in (0..n).zip(handy(room)) {
        let is_air = it.kind == FOIL_HA_CLIMATE;
        let lit = is_lit(it);
        let ink = if lit { INK } else if it.there { t.ink } else { t.quiet };
        let k = b.plate(14 + at % across * (kw + SPACE), HEAD + at / across * (kh + SPACE), kw, kh, if lit { accent() } else { t.line }, 16);
        let tone = if !lit && it.on && it.there { if is_air { air_tone(it) } else { accent() } } else { ink };
        k.icon(image_of(it), tone).align(LV_ALIGN_CENTER, 0, if kh > 70 { -15 } else { 0 });
        if kh > 70 {
            let l = if is_air && it.there && !it.want.is_nan() {
                k.own_line(degrees(tenths(it.want)).as_ptr(), bold(20), ink, 0, 0, kw - 12)
            } else {
                k.own_line(said(&it.name).as_ptr(), plain(), ink, 0, 0, kw - 12)
            };
            unsafe { lv_obj_set_style_text_align(l.0, LV_TEXT_ALIGN_CENTER, 0) };
            l.align(LV_ALIGN_CENTER, 0, 24);
        }
        if it.there && !is_editing() {
            // The climate is more than on and off: it opens.
            k.press(if lit { accent_down() } else { t.paper }, if is_air { action } else { home_key(K_THING + i) });
            holds(k);
        }
    }
    action
}

/// With room for it the widget is the page of the room itself, on two columns.
fn large_room(b: Obj, room: i32, (x0, y0, wide, high): (i32, i32, i32, i32)) {
    const SPACE: i32 = 10;
    const LEAST: i32 = 138;
    let was = stage();
    let t = theme();
    // Its tiles lie on a card, and so they are a step away from its colour.
    static ON_CARD: Kept<theme_t> = Kept::new(theme_t { paper: 0, card: 0, ink: 0, quiet: 0, line: 0, pill: 0, pill_text: 0, good: 0 });
    let is_dark = t.card & 255 < 128;
    ON_CARD.set(theme_t { card: t.line, line: if is_dark { t.line + 0x161616 } else { shade(t.line, 88) }, paper: t.card, ..*t });
    set_stage(ui_t { T: ON_CARD.at().cast_const(), ..was });
    let rows = (high + SPACE) / (LEAST + SPACE);
    let mut shelf = Shelf::new(2);
    let mut some = [None; 12];
    let mut used = 0;
    // What only tells something is said under the name already.
    for (i, it) in in_order(room).filter(|(_, t)| !matches!(t.kind, FOIL_HA_SENSOR | FOIL_HA_CONTACT)) {
        let across = 1 + is_wide(it) as usize;
        let Some(place) = shelf.place(across, 1).filter(|p| (p.1 as i32) < rows) else { break };
        if let Some(to) = some.get_mut(used) {
            *to = Some((i, place, across as i32));
            used += 1;
        }
    }
    // Fewer rows are higher, but not without end.
    let down = some.iter().flatten().map(|s| s.1 .1 as i32 + 1).max().unwrap_or(1);
    let (kw, kh) = ((wide - SPACE) / 2, ((high - (down - 1) * SPACE) / down).min(ROW));
    for &(i, (x, y), across) in some.iter().flatten() {
        let at = (x0 + x as i32 * (kw + SPACE), y0 + y as i32 * (kh + SPACE), across * kw + (across - 1) * SPACE, kh);
        let k = draw_tile(b, i, at, room, home_key);
        if !is_editing() {
            holds(k);
        }
    }
    set_stage(was);
}

/// It stands on the accent while the lamp is lit (widgets.rs, block).
pub fn lamp_widget(b: Obj, w: i32, h: i32) -> Action {
    if is_bare(b, fixed!(foil_icon_lamp)) {
        return Do::House.action(W_OPEN);
    }
    let t = theme();
    let Some((i, it)) = lamp_here() else {
        b.icon(fixed!(foil_icon_lamp), t.quiet).align(LV_ALIGN_CENTER, 0, -18);
        b.text(c"There is no lamp", plain(), t.quiet).align(LV_ALIGN_CENTER, 0, 26);
        return Do::House.action(W_OPEN);
    };
    let has_next = all().filter(|(_, t)| t.kind == FOIL_HA_LIGHT).nth(1).is_some();
    let room = w - 2 * IN - if has_next { 44 } else { 0 };
    // The name, and right after it how it is: a finger on the bar writes there.
    b.own_line(said(&it.name).as_ptr(), bold(22), t.ink, IN, 12, room);
    b.own_line(how(it, it.level).as_ptr(), plain(), t.quiet, IN, 41, room);
    if has_next {
        next_key(b, w, Do::House.action(W_NEXT_LAMP));
    }
    let left = h - 74 - 16;
    let tall = if it.has_level && it.there { left.clamp(40, 60) } else { 0 };
    if tall > 0 {
        let (track, fill) = if is_lit(it) { (accent_down(), pale(accent())) } else { (t.line, accent()) };
        bar(b, (16, h - 16 - tall, w - 32, tall), i, it.level, track, fill);
    }
    if left - tall >= 34 {
        b.icon(fixed!(foil_icon_lamp), t.ink).align(LV_ALIGN_TOP_LEFT, IN, 74 + (left - tall - 34) / 2);
    }
    home_key(K_THING + i)
}

pub fn scenes_widget(b: Obj, w: i32, h: i32) -> Action {
    const SPACE: i32 = 10;
    let action = Do::House.action(W_OPEN);
    if is_bare(b, fixed!(foil_icon_scene)) {
        return action;
    }
    let n = scenes(None).count() as i32;
    if n == 0 {
        b.icon(fixed!(foil_icon_scene), theme().quiet).align(LV_ALIGN_CENTER, 0, -18);
        b.text(c"There are no scenes", plain(), theme().quiet).align(LV_ALIGN_CENTER, 0, 26);
        return action;
    }
    let (wide, high) = (w - 28, h - 28);
    let across = ((wide + SPACE) / 136).max(1);
    let down = ((high + SPACE) / 58).max(1);
    let n = n.min(across * down);
    let across = across.min(n);
    let down = (n + across - 1) / across;
    let (kw, kh) = ((wide - (across - 1) * SPACE) / across, (high - (down - 1) * SPACE) / down);
    for (at, (i, s)) in (0..n).zip(scenes(None)) {
        let k = scene_key(b, s, (14 + at % across * (kw + SPACE), 14 + at / across * (kh + SPACE), kw, kh), home_key(K_THING + i));
        if !is_editing() {
            holds(k);
        }
    }
    action
}
