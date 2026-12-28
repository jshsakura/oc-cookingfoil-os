//! What the tablet shows while nobody uses it: the time over its whole glass, in one of many ways. Most are a widget
//! of the home as large as it goes with the time beside it; the others are made here. A touch leads back.

use core::ffi::{c_char, CStr};

use crate::c::*;
use crate::dash::Kind;
use crate::frame::{clock_words, page_stage};
use crate::lv::*;
use crate::text::Text;
use crate::{airs, toys, widgets};

/// Black where there is nothing, so that it does not light a room at night.
static NIGHT: theme_t = theme_t { paper: 0, card: 0, ink: 0xf2f1ee, quiet: 0xa9a8a3, line: 0x222229, pill: 0xf2f1ee, pill_text: 0x121216, good: 0x5ccc94 };

#[derive(Clone, Copy)]
enum Way {
    Digits,
    Flip,
    Words,
    Sky,
    /// A picture on one side, and on the other the time, or only the day where the picture is a clock.
    Beside(Kind),
}
use Way::*;
/// Kept by number in the settings: new ones come at the end.
static WAYS: [(Way, &CStr); 12] = [
    (Digits, c"Large digits"),
    (Beside(Kind::Moni), c"Moni"),
    (Flip, c"Flip clock"),
    (Beside(Kind::Dial), c"Analogue clock"),
    (Sky, c"Weather clock"),
    (Words, c"In words"),
    (Beside(Kind::Planets), c"Planets"),
    (Beside(Kind::Scene), c"Scenery"),
    (Beside(Kind::Fish), c"Aquarium"),
    (Beside(Kind::Days), c"Calendar"),
    (Beside(Kind::Moon), c"Moon"),
    (Beside(Kind::Photo), c"Photo frame"),
];

/// What is on the glass: the picture, the words beside it, and when either is out of date.
#[derive(Clone, Copy)]
struct On {
    is_on: bool,
    kind: Option<Kind>,
    picture: Obj,
    at: (i32, i32, i32, i32),
    stamp: u32,
    minute: u32,
}
const OFF: On = On { is_on: false, kind: None, picture: Obj::NONE, at: (0, 0, 0, 0), stamp: 0, minute: 0 };
static ON: Kept<On> = Kept::new(OFF);

pub fn forget() {
    ON.set(OFF);
}
pub fn is_on() -> bool {
    ON.get().is_on
}
fn chosen() -> (Way, &'static CStr) {
    WAYS.get(unsafe { foil_settings.face } as usize).copied().unwrap_or(WAYS[0])
}
pub fn name() -> &'static CStr {
    chosen().1
}
#[no_mangle]
extern "C" fn ui_tab_lock_count() -> i32 {
    WAYS.len() as i32
}

fn minute(now: &ui_moment_t) -> u32 {
    now.hour as u32 * 60 + now.minute as u32 + ((now.day as u32) << 12) + ((unsafe { foil_weather_seen() } as u32) << 18)
}

/// The largest of a few sizes these words fit in: each size keeps its own drawn letters.
fn size_for(words: *const c_char, w: i32, h: i32) -> i32 {
    let at_50 = unsafe { ui_text_width(words, bold(50)) };
    [360, 300, 240, 190, 150, 120, 96, 72].into_iter().find(|&s| s * 6 / 5 <= h && at_50 * s / 50 <= w).unwrap_or(50)
}
/// Pale hours and minutes in the colour of the theme, their middle at (x, y).
fn time(on: Obj, (x, y): (i32, i32), (w, h): (i32, i32)) -> i32 {
    let (t, now) = (theme(), moment());
    let all = clock_words(&now);
    let bytes = all.bytes();
    let size = size_for(all.as_ptr(), w, h);
    let r = on.row(0);
    let cut = bytes.iter().position(|&b| b == b':').unwrap_or(bytes.len());
    let part = |from: &[u8], ink: u32| r.own_text(Text::<16>::new().add(from).as_ptr(), bold(size), ink);
    part(&bytes[..cut], t.ink);
    if cut < bytes.len() {
        let colon = part(b":", t.quiet);
        unsafe { lv_obj_set_style_translate_y(colon.0, -size / 14, 0) };
        part(&bytes[cut + 1..], accent());
    }
    r.align(LV_ALIGN_CENTER, x, y);
    size
}
/// The sky and how warm it is. Nothing while that is not known.
fn weather(on: Obj, (x, y): (i32, i32)) {
    let (t, Some(air)) = (theme(), airs::now()) else { return };
    let r = on.row(10);
    r.picture(Fixed(unsafe { ui_sky(air.sky as i32, true) }.cast()));
    r.text_at(airs::degrees(air.temp).as_ptr(), bold(28), t.ink);
    r.text_at(Text::<32>::new().add(airs::degrees(air.low).bytes()).add(b" / ").add(airs::degrees(air.high).bytes()).as_ptr(), plain(), t.quiet);
    r.align(LV_ALIGN_CENTER, x, y);
}
fn date(on: Obj, (x, y): (i32, i32), size: i32) {
    let now = moment();
    let words = if unsafe { foil_settings.ampm } {
        Text::<64>::new().add(word(if now.hour < 12 { c"AM" } else { c"PM" }).to_bytes()).add(b"  ").add(widgets::day_words(&now).bytes())
    } else {
        Text::new().add(widgets::day_words(&now).bytes())
    };
    let words = if now.set { words.as_ptr() } else { c"Set once connected".as_ptr() };
    on.text_at(words, bold(size), theme().quiet).align(LV_ALIGN_CENTER, x, y);
}

/// What stands beside a picture.
fn beside(b: Obj, w: i32, h: i32, is_clock: bool) {
    let (t, now) = (theme(), moment());
    if is_clock {
        // The time is in the picture: here is the day.
        let day = Text::<8>::new().num(now.day as i32, 1);
        let words = if now.set { day.as_ptr() } else { c"--".as_ptr() };
        b.own_text(words, bold(size_for(words, w, h * 2 / 3)), t.ink).align(LV_ALIGN_CENTER, 0, -34);
        date(b, (0, h / 2 - 84), 25);
        return weather(b, (0, h / 2 - 34));
    }
    let up = if h > 300 { 46 } else { 30 };
    let size = time(b, (0, -up), (w, h * 2 / 3));
    let foot = size / 2 + 26 - up;
    date(b, (0, foot), 25);
    weather(b, (0, foot + 46));
}

const HOURS: [&str; 12] = ["열두", "한", "두", "세", "네", "다섯", "여섯", "일곱", "여덟", "아홉", "열", "열한"];
const DIGITS: [&str; 10] = ["", "일", "이", "삼", "사", "오", "육", "칠", "팔", "구"];
const NAMES: [&str; 20] = ["twelve", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten", "eleven", "twelve", "thirteen", "fourteen",
    "fifteen", "sixteen", "seventeen", "eighteen", "nineteen"];
const TENS: [&str; 6] = ["", "", "twenty", "thirty", "forty", "fifty"];
/// The time as it is said: which part of the day, the hour, the minute.
fn spoken(now: &ui_moment_t) -> [Text<48>; 3] {
    let (hour, minute) = (now.hour as usize % 24, now.minute as usize % 60);
    let new = Text::<48>::new;
    if unsafe { foil_settings.lang } != 0 {
        let minutes = match minute {
            0 => new().add(b"o'clock"),
            1..=9 => new().add(b"oh ").add(NAMES[minute].as_bytes()),
            10..=19 => new().add(NAMES[minute].as_bytes()),
            _ if minute % 10 == 0 => new().add(TENS[minute / 10].as_bytes()),
            _ => new().add(TENS[minute / 10].as_bytes()).add(b"-").add(NAMES[minute % 10].as_bytes()),
        };
        let part = ["at night", "in the morning", "in the afternoon", "in the evening"][match hour { 0..=5 => 0, 6..=11 => 1, 12..=17 => 2, _ => 3 }];
        return [new().add(NAMES[hour % 12].as_bytes()), minutes, new().add(part.as_bytes())];
    }
    let tens = if minute / 10 > 1 { DIGITS[minute / 10] } else { "" };
    let minutes = if minute == 0 { new().add("정각".as_bytes()) } else {
        new().add(tens.as_bytes()).add(if minute >= 10 { "십".as_bytes() } else { b"" }).add(DIGITS[minute % 10].as_bytes()).add(" 분".as_bytes())
    };
    let part = match hour { 0..=5 => "새벽", 6..=11 => "아침", 12..=17 => "낮", 18..=20 => "저녁", _ => "밤" };
    [new().add(HOURS[hour % 12].as_bytes()).add(" 시".as_bytes()), minutes, new().add(part.as_bytes())]
}
fn words(b: Obj, w: i32, h: i32) {
    let (t, now) = (theme(), moment());
    if !now.set {
        return date(b, (0, 0), 25);
    }
    let [hour, minutes, part] = spoken(&now);
    let size = size_for(hour.as_ptr(), w - 80, h / 3).min(size_for(minutes.as_ptr(), w - 80, h / 3));
    b.own_text(part.as_ptr(), bold(32), t.quiet).align(LV_ALIGN_CENTER, 0, -size - 40);
    b.own_text(hour.as_ptr(), bold(size), t.ink).align(LV_ALIGN_CENTER, 0, -size * 6 / 10);
    b.own_text(minutes.as_ptr(), bold(size), accent()).align(LV_ALIGN_CENTER, 0, size * 6 / 10);
    date(b, (0, size + 52), 25);
}

/// Two cards with a seam, as in a station.
fn flip(b: Obj, w: i32, h: i32) {
    const GAP: i32 = 20;
    let (t, now) = (theme(), moment());
    let is_tall = h > w;
    let foot = 104;
    let (cw, ch) = if is_tall { (w - 2 * GAP - 20, (h - foot - 3 * GAP) / 2) } else { ((w - 3 * GAP) / 2, h - foot - GAP) };
    for (i, v) in (0..).zip([now.hour, now.minute]) {
        let (x, y) = if is_tall { ((w - cw) / 2, GAP + i * (ch + GAP)) } else { (GAP + i * (cw + GAP), GAP) };
        let c = b.plate(x, y, cw, ch, t.line, 36).unflag(LV_OBJ_FLAG_CLICKABLE);
        let words = if now.set { Text::<8>::new().num(if i == 0 && unsafe { foil_settings.ampm } { (v as i32 + 11) % 12 + 1 } else { v as i32 }, 2) } else { Text::new().add(b"--") };
        let size = size_for(c"00".as_ptr(), cw - 40, ch);
        c.own_text(words.as_ptr(), bold(size), if i == 0 { t.ink } else { accent() }).align(LV_ALIGN_CENTER, 0, 0);
        c.plate(0, ch / 2 - 2, cw, 5, 0, 0).unflag(LV_OBJ_FLAG_CLICKABLE);
    }
    date(b, (0, h / 2 - 74), 25);
    weather(b, (0, h / 2 - 34));
}

/// The time, and what the day will be like.
fn sky(b: Obj, w: i32, h: i32) {
    let t = theme();
    let Some(air) = airs::now() else {
        let size = time(b, (0, -20), (w - 60, h - 150));
        return date(b, (0, size / 2 + 24), 25);
    };
    let is_tall = h > w;
    let (tx, ty, room) = if is_tall { (0, -h / 4, w - 60) } else { (-w / 5, -h / 5, w * 55 / 100) };
    let size = time(b, (tx, ty), (room, h * 2 / 5));
    date(b, (tx, ty + size / 2 + 26), 25);
    let r = b.row(18);
    r.picture(Fixed(unsafe { ui_sky(air.sky as i32, false) }.cast()));
    r.text_at(airs::degrees(air.temp).as_ptr(), bold(96), t.ink);
    let (x, y) = if is_tall { (0, 20) } else { (w * 3 / 10, ty - 10) };
    r.align(LV_ALIGN_CENTER, x, y);
    let reach = Text::<32>::new().add(airs::degrees(air.low).bytes()).add(b" / ").add(airs::degrees(air.high).bytes());
    b.text_at(reach.as_ptr(), bold(25), t.quiet).align(LV_ALIGN_CENTER, x, y + 76);
    let tall = h / 4;
    crate::cards::trend(b, (50, h - tall - 40), w - 100, tall, &air);
}

fn plate(x: i32, y: i32, w: i32, h: i32) -> Obj {
    Obj::root().plate(x, y, w, h, 0, 0).unflag(LV_OBJ_FLAG_CLICKABLE)
}
/// The picture, alone: it is changed more often than the rest.
fn draw_picture(on: &mut On) {
    let (Some(kind), (x, y, w, h)) = (on.kind, on.at) else { return };
    let b = Obj::root().plate(x, y, w, h, theme().card, CARD).unflag(LV_OBJ_FLAG_CLICKABLE);
    on.stamp = widgets::stamp(kind, &moment());
    widgets::fill(b, kind, w, h);
    on.picture = b;
    unsafe { lv_obj_move_to_index(b.0, 0) };
}

const BAR: i32 = 88;
#[no_mangle]
extern "C" fn ui_tab_lock(is_choosing: bool, touched: Action) {
    page_stage();
    set_stage(ui_t { T: &NIGHT, ..stage() });
    let (w, all) = screen_size();
    let h = if is_choosing { all - BAR } else { all };
    let mut on = On { is_on: true, minute: minute(&moment()), ..OFF };
    ON.set(on);
    match chosen().0 {
        Digits => {
            let b = plate(0, 0, w, h);
            let size = time(b, (0, -20), (w - 60, h - 150));
            date(b, (0, -size / 2 - 40), 32);
            weather(b, (0, size / 2 + 24));
        }
        Words => words(plate(0, 0, w, h), w, h),
        Flip => flip(plate(0, 0, w, h), w, h),
        Sky => sky(plate(0, 0, w, h), w, h),
        Beside(kind) => {
            const IN: i32 = 28;
            let is_clock = kind == Kind::Dial;
            on.kind = Some(kind);
            if w > h {
                let side = h - 2 * IN;
                on.at = (IN, IN, side, side);
                let left = side + 2 * IN;
                beside(plate(left, 0, w - left - IN, h), w - left - IN, h, is_clock);
            } else {
                let side = (w - 2 * IN).min(h * 11 / 20);
                on.at = ((w - side) / 2, IN, side, side);
                let top = side + IN;
                beside(plate(IN, top, w - 2 * IN, h - top), w - 2 * IN, h - top, is_clock);
            }
        }
    }
    draw_picture(&mut on);
    ON.set(on);
    // Nothing under it is for a finger.
    let over = Obj::root().plate(0, 0, w, h, 0, 0).opacity(0).flag(LV_OBJ_FLAG_CLICKABLE);
    if is_choosing {
        draw_bar(w, h);
    } else {
        over.on(LV_EVENT_CLICKED, touched_by, touched.0 as usize);
    }
}
unsafe extern "C" fn touched_by(e: *mut core::ffi::c_void) {
    ui_on_action(e);
}

/// While one is chosen: the one before and after, its name, when it comes, and done.
fn draw_bar(w: i32, y: i32) {
    use crate::parts::{pill, round, Look};
    let bar = Obj::root().plate(0, y, w, BAR, theme().line, 0);
    let left = bar.row(10);
    round(left, fixed!(foil_icon_back), Some(act(A_FACE, -1)));
    round(left, fixed!(foil_icon_next), Some(act(A_FACE, 1)));
    left.text(name(), bold(22), theme().ink);
    left.align(LV_ALIGN_LEFT_MID, 22, 0);
    let right = bar.row(10);
    let after = unsafe { foil_settings.dark };
    let words = if after == 0 { Text::<48>::new().add(word(c"Never").to_bytes()) } else {
        Text::<48>::new().form(word(c"After %d min"), Text::<8>::new().num(after, 1).bytes())
    };
    pill(right, Some(fixed!(foil_icon_watch)), unsafe { CStr::from_ptr(words.as_ptr()) }, Look::Raised, act(A_REST, 1));
    pill(right, Some(fixed!(foil_icon_check)), c"Done", Look::Main, go(S_SET));
    right.align(LV_ALIGN_RIGHT_MID, -22, 0);
}

/// Called all the time while it is on the glass.
#[no_mangle]
extern "C" fn ui_tab_lock_tick() {
    let mut on = ON.get();
    if !on.is_on || unsafe { port_revealing() } {
        return;
    }
    let now = moment();
    if on.minute != minute(&now) {
        return again();
    }
    if let Some(kind) = on.kind {
        if kind == Kind::Photo {
            crate::own::photo_wanted();
        }
        if on.stamp != widgets::stamp(kind, &now) {
            unsafe { lv_obj_delete(on.picture.0) };
            toys::drop(kind);
            draw_picture(&mut on);
            ON.set(on);
        }
    }
    toys::tick();
}
