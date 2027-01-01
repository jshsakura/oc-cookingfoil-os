//! The page of the weather: now, the hours of the day, the week, and the places to choose from.

use core::ffi::CStr;

use crate::airs::{degrees, now};
use crate::c::*;
use crate::frame::{is_tall, page_stage, BODY, EDGE, HEAD, TOP};
use crate::lv::*;
use crate::parts::{self, Look};
use crate::text::Text;

const GAP: i32 = 12;
/// Where the places begin on the card of the page.
const LEFT: i32 = EDGE + 14;
const NOW_W: i32 = 420;
const NOW_H: i32 = HEAD + 194;
/// The four facts, when they lie under it.
const FACTS_H: i32 = 164;
fn hours_y() -> i32 {
    TOP + NOW_H + GAP + if is_tall() { FACTS_H + GAP } else { 0 }
}
const HOURS_H: i32 = 136;
fn week_y() -> i32 {
    hours_y() + HOURS_H + GAP
}
static WEEKDAYS: [&CStr; 7] = [c"Sun", c"Mon", c"Tue", c"Wed", c"Thu", c"Fri", c"Sat"];

static CHOOSING: Kept<bool> = Kept::new(false);
/// 0 opens and shuts the list of places, the rest are the places.
fn key(n: i32) -> Action {
    act(A_TOOL, n)
}
/// Where the weather is told for.
pub fn place() -> &'static CStr {
    city(unsafe { foil_settings.city })
}
fn city(i: i32) -> &'static CStr {
    unsafe { foil_cities.get(i as usize).map_or(c"", |c| CStr::from_ptr(c.name)) }
}
fn sky_at(on: Obj, sky: foil_sky_t, small: bool) -> Obj {
    on.picture(Fixed(unsafe { ui_sky(sky as i32, small) }.cast()))
}

#[no_mangle]
extern "C" fn ui_tab_sky() {
    page_stage();
    let at = unsafe { foil_settings.city };
    if CHOOSING.get() {
        parts::page(c"Choose a city", None);
        return draw_places(at);
    }
    let Some(w) = now() else {
        let online = matches!(unsafe { foil_wifi_state() }, FOIL_WIFI_UP | FOIL_WIFI_JOINING);
        let (head, words) = if online {
            (c"Getting the weather", c"One moment")
        } else {
            (c"No weather yet", c"It appears once Wi-Fi is connected")
        };
        parts::page(city(at), None);
        draw_change(stage().page_w - EDGE);
        return parts::nothing(BODY + parts::LINE, fixed!(foil_icon_sky), head, words.as_ptr(), None);
    };
    draw_now(&w, at);
    draw_facts(&w);
    draw_hours(&w);
    draw_week(&w);
}

/// The key to another city, in the head of a card that ends at `right`.
fn draw_change(right: i32) {
    parts::on_card(|| {
        let row = Obj::root().row(8);
        parts::pill(row, Some(fixed!(foil_icon_globe)), c"Change city", Look::Plain, key(0));
        parts::corner(row, right, TOP);
    });
}

fn draw_now(w: &foil_weather_t, at: i32) {
    let t = theme();
    let wide = if is_tall() { stage().page_w - 2 * EDGE } else { NOW_W };
    let b = Obj::root().plate(EDGE, TOP, wide, NOW_H, t.card, CARD);
    parts::title(city(at), None, EDGE, TOP);
    draw_change(EDGE + wide);
    sky_at(b, w.sky, false).scale(SCALE_ONE * 5 / 4).align(LV_ALIGN_LEFT_MID, 34, 16);
    b.text_at(degrees(w.temp).as_ptr(), bold(92), t.ink).align(LV_ALIGN_LEFT_MID, 160, 10);
    let words = Text::<64>::new().add(unsafe { CStr::from_ptr(ui_word(ui_sky_words(w.sky as i32))) }.to_bytes());
    b.text_at(words.as_ptr(), bold(20), t.ink).align(LV_ALIGN_BOTTOM_LEFT, 28, -20);
    let reach = Text::<64>::new().add(word(c"Low").to_bytes()).add(b" ").num(w.low, 1).add("°   ".as_bytes()).add(word(c"High").to_bytes()).add(b" ").num(w.high, 1).add("°".as_bytes());
    b.text_at(reach.as_ptr(), plain(), t.quiet).align(LV_ALIGN_BOTTOM_RIGHT, -26, -20);
}

/// Four things to know, two by two.
fn draw_facts(w: &foil_weather_t) {
    let t = theme();
    let (x, y, high) = if is_tall() { (EDGE, TOP + NOW_H + GAP, FACTS_H) } else { (EDGE + NOW_W + GAP, TOP, NOW_H) };
    let wide = (stage().page_w - EDGE - x - GAP) / 2;
    let tall = (high - GAP) / 2;
    let clock = |m: i32| Text::<16>::new().num(m / 60, 1).add(b":").num(m % 60, 2);
    let number = |v: i32, unit: &str| Text::<16>::new().num(v, 1).add(unit.as_bytes());
    // The sun is up: what comes next is that it sets.
    let is_day = { let m = moment(); let at = m.hour as i32 * 60 + m.minute as i32; m.set && at >= w.sunrise && at < w.sunset };
    let sun = if w.sunset == 0 { Text::new().add(b"-") } else { clock(if is_day { w.sunset } else { w.sunrise }) };
    let facts: [(Fixed, u32, &CStr, Text<16>); 4] = [
        (fixed!(foil_icon_rain), 0x3f9be0, c"Chance of rain", number(w.rain, "%")),
        (fixed!(foil_icon_drop), 0x35a877, c"Humidity", number(w.humidity, "%")),
        (fixed!(foil_icon_wind), 0x8d95a5, c"Wind", number(w.wind, " km/h")),
        (fixed!(foil_icon_sun), GOLD, if is_day { c"Sunset" } else { c"Sunrise" }, sun),
    ];
    for (i, (icon, color, name, value)) in (0..).zip(facts) {
        let b = Obj::root().plate(x + i % 2 * (wide + GAP), y + i / 2 * (tall + GAP), wide, tall, t.card, CARD);
        b.icon_small(icon, color, 34, 0);
        b.text(name, plain(), t.quiet).align(LV_ALIGN_LEFT_MID, 62, -17);
        b.text_at(value.as_ptr(), bold(26), t.ink).align(LV_ALIGN_LEFT_MID, 62, 14);
    }
}

/// A strip that is pushed sideways: from now on, hour by hour.
fn draw_hours(w: &foil_weather_t) {
    const STEP: i32 = 74;
    let t = theme();
    let wide = stage().page_w - 2 * EDGE;
    let b = Obj::root().plate(EDGE, hours_y(), wide, HOURS_H, t.card, CARD);
    // Its own drags are not a way back.
    b.flag(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE).unflag(LV_OBJ_FLAG_GESTURE_BUBBLE);
    unsafe {
        lv_obj_set_scroll_dir(b.0, LV_DIR_HOR);
        lv_obj_set_scrollbar_mode(b.0, LV_SCROLLBAR_MODE_OFF);
    }
    let few = w.next.map(|n| foil_weather_hour_t { hour: n.hour, temp: n.temp, rain: 0, sky: n.sky });
    let hours = if w.hours > 0 { &w.hour[..w.hours as usize] } else { &few[..] };
    for (i, h) in (0..).zip(hours) {
        let col = b.plate(12 + i * STEP, 0, STEP, HOURS_H, t.card, 0).opacity(0).unflag(LV_OBJ_FLAG_CLICKABLE);
        let when = Text::<24>::new().form(word(c"%d:00"), Text::<16>::new().num(h.hour, 1).bytes());
        let when = if i == 0 && w.hours > 0 { Text::new().add(word(c"Now").to_bytes()) } else { when };
        col.text_at(when.as_ptr(), plain(), if i == 0 { t.ink } else { t.quiet }).align(LV_ALIGN_TOP_MID, 0, 12);
        sky_at(col, h.sky, true).align(LV_ALIGN_TOP_MID, 0, 40);
        col.text_at(degrees(h.temp).as_ptr(), bold(20), t.ink).align(LV_ALIGN_TOP_MID, 2, 76);
        if h.rain > 0 {
            col.text_at(Text::<8>::new().num(h.rain, 1).add(b"%").as_ptr(), bold(15), 0x3f9be0).align(LV_ALIGN_TOP_MID, 0, 106);
        }
    }
}

/// The week, every day with its reach drawn against that of the whole week.
fn draw_week(w: &foil_weather_t) {
    let t = theme();
    let wide = stage().page_w - 2 * EDGE;
    let tall = stage().page_h - week_y() - TOP;
    let b = Obj::root().plate(EDGE, week_y(), wide, tall, t.card, CARD);
    if w.days == 0 {
        b.text(c"This week appears the next time it is fetched", plain(), t.quiet).center();
        return;
    }
    if is_tall() {
        // A line for every day.
        let step = (tall - 20) / FOIL_DAYS as i32;
        for (i, d) in (0..).zip(&w.day[..w.days as usize]) {
            let row = b.plate(20, 10 + i * step, wide - 40, step, t.card, 0).opacity(0).unflag(LV_OBJ_FLAG_CLICKABLE);
            let name = if i == 0 { c"Today" } else { WEEKDAYS[d.weekday.rem_euclid(7) as usize] };
            row.text(name, bold(18), if i == 0 { t.ink } else { t.quiet }).align(LV_ALIGN_LEFT_MID, 8, 0);
            sky_at(row, d.sky, true).align(LV_ALIGN_LEFT_MID, 110, 0);
            row.text_at(Text::<8>::new().num(d.rain, 1).add(b"%").as_ptr(), bold(18), if d.rain >= 30 { 0x3f9be0 } else { t.quiet }).align(LV_ALIGN_LEFT_MID, 220, 0);
            row.text_at(degrees(d.low).as_ptr(), plain(), t.quiet).align(LV_ALIGN_RIGHT_MID, -90, 0);
            row.text_at(degrees(d.high).as_ptr(), bold(20), t.ink).align(LV_ALIGN_RIGHT_MID, -8, 0);
        }
        return;
    }
    let step = (wide - 20) / FOIL_DAYS as i32;
    for (i, d) in (0..).zip(&w.day[..w.days as usize]) {
        let col = b.plate(10 + i * step, 0, step, tall, t.card, 0).opacity(0).unflag(LV_OBJ_FLAG_CLICKABLE);
        let name = if i == 0 { c"Today" } else { WEEKDAYS[d.weekday.rem_euclid(7) as usize] };
        col.text(name, bold(18), if i == 0 { t.ink } else { t.quiet }).align(LV_ALIGN_TOP_MID, 0, 12);
        sky_at(col, d.sky, true).align(LV_ALIGN_TOP_MID, 0, 40);
        let reach = col.row(8);
        reach.text_at(degrees(d.low).as_ptr(), plain(), t.quiet);
        reach.text_at(degrees(d.high).as_ptr(), bold(20), t.ink);
        reach.align(LV_ALIGN_TOP_MID, 0, 74);
        let rain = Text::<8>::new().num(d.rain, 1).add(b"%");
        col.text_at(rain.as_ptr(), bold(15), if d.rain >= 30 { 0x3f9be0 } else { t.quiet }).align(LV_ALIGN_TOP_MID, 0, 104);
    }
    b.text_at(c"Open-Meteo".as_ptr(), bold(12), t.quiet).align(LV_ALIGN_BOTTOM_RIGHT, -14, -4);
}

fn draw_places(at: i32) {
    let across = if is_tall() { 3 } else { 4 };
    let rows = (FOIL_CITIES as i32 + across - 1) / across;
    let tall = (stage().page_h - BODY - TOP - 14 + GAP) / rows - GAP;
    let t = theme();
    let wide = (stage().page_w - 2 * LEFT - (across - 1) * GAP) / across;
    for i in 0..FOIL_CITIES as i32 {
        let is_on = i == at;
        let (ground, ink) = if is_on { (accent(), INK) } else { (t.card, t.ink) };
        let b = Obj::root().plate(LEFT + i % across * (wide + GAP), BODY + i / across * (tall + GAP), wide, tall, ground, CARD);
        b.press(if is_on { accent_down() } else { t.line }, key(i + 1));
        b.text(city(i), bold(24), ink).center();
    }
}

#[no_mangle]
extern "C" fn ui_tab_sky_key(n: i32) {
    if n > 0 {
        unsafe {
            if foil_settings.city != n - 1 {
                foil_settings.city = n - 1;
                foil_settings_save();
                foil_weather_drop();
            }
        }
    }
    CHOOSING.set(n == 0 && !CHOOSING.get());
    turn();
}

/// From the places back to the weather.
#[no_mangle]
extern "C" fn ui_tab_sky_back() -> bool {
    if !CHOOSING.replace(false) {
        return false;
    }
    turn();
    true
}
