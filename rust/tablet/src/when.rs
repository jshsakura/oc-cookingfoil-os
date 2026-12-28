//! The page of the date and the time: what the device takes it to be and who said so, the ways to have it set, and
//! the wheels to turn it by hand. All of it is there at once; core/ui_app_set.c knows what each does.

use core::ffi::CStr;

use crate::c::*;
use crate::frame::{clock_words, is_tall, page_stage};
use crate::lv::*;
use crate::parts::{self, Look};
use crate::text::Text;
use crate::widgets;

const IN: i32 = 16;
const KEY_H: i32 = 56;

/// The words that change while one turns the wheels.
#[derive(Clone, Copy)]
struct Face { time: Obj, half: Obj, date: Obj }
const NONE: Face = Face { time: Obj::NONE, half: Obj::NONE, date: Obj::NONE };
static FACE: Kept<Face> = Kept::new(NONE);

pub fn forget() {
    FACE.set(NONE);
}
#[no_mangle]
extern "C" fn ui_tab_clock_face() {
    let (f, now) = (FACE.get(), moment());
    if f.time.is_none() {
        return;
    }
    f.time.words(clock_words(&now).as_ptr());
    f.half.words(word(if unsafe { !foil_settings.ampm } || !now.set { c"" } else if now.hour < 12 { c"AM" } else { c"PM" }).as_ptr());
    let year = Text::<16>::new().num(unsafe { ui_year() }, 4);
    let date = Text::<80>::new().form(word(c"The year %s"), year.bytes()).add(b"  ").add(widgets::day_words(&now).bytes());
    f.date.words(if now.set { date.as_ptr() } else { word(c"Not set yet").as_ptr() });
}

fn key(on: Obj, (x, y, w): (i32, i32, i32), icon: Fixed, words: &CStr, look: Look, action: i32) {
    let t = theme();
    let (ground, down, ink) = if look == Look::Main { (accent(), accent_down(), INK) } else { (t.line, t.paper, t.ink) };
    let k = on.plate(x, y, w, KEY_H, ground, KEY_ROUND).press(down, act(A_TOOL, action));
    let r = k.row(10);
    r.icon(icon, ink);
    r.text(words, bold(20), ink);
    r.center();
}

/// Who told the time, or how the asking goes.
fn told(c: &ui_clock_t) -> (Option<Fixed>, &'static CStr, u32) {
    let (t, good) = (theme(), theme().good);
    match c.said {
        UI_CLOCK_ASKING => (None, c"Asking the internet", t.ink),
        UI_CLOCK_BY_NET => (Some(fixed!(foil_icon_check)), c"Right by the internet", good),
        UI_CLOCK_NO_ANSWER => (Some(fixed!(foil_icon_info)), c"No answer. Try again", ALERT),
        UI_CLOCK_NO_NET => (Some(fixed!(foil_icon_wifi)), c"Connect to Wi-Fi first", ALERT),
        UI_CLOCK_PAIRING => (None, c"Tap this name in the phone's Bluetooth settings", t.ink),
        UI_CLOCK_CALLING => (None, c"Asking the phone the time", t.ink),
        UI_CLOCK_BY_PHONE => (Some(fixed!(foil_icon_check)), c"Right by the phone", good),
        UI_CLOCK_NO_PHONE => (Some(fixed!(foil_icon_info)), c"No time came from the phone", ALERT),
        UI_CLOCK_NO_BLUE => (Some(fixed!(foil_icon_blue)), c"No Bluetooth here", ALERT),
        _ if c.is_by_hand => (Some(fixed!(foil_icon_clock)), c"You set it by hand", t.quiet),
        _ if c.is_known => (Some(fixed!(foil_icon_net)), c"Kept right by itself", t.quiet),
        _ => (Some(fixed!(foil_icon_info)), c"Turn the wheels, or have it set", t.quiet),
    }
}

/// # Safety
/// `c` holds while it is drawn. Only from the interface's thread.
#[no_mangle]
unsafe extern "C" fn ui_tab_clock(c: &ui_clock_t) {
    page_stage();
    parts::page(c"Date and time", None);
    let b = parts::body();
    lv_obj_update_layout(b.0);
    let (w, h) = (lv_obj_get_width(b.0), lv_obj_get_height(b.0));
    let ((lw, lh), (rx, ry, rw, rh)) = if is_tall() {
        let lh = 432;
        ((w - 2 * IN, lh), (IN, lh + IN, w - 2 * IN, (h - lh - 2 * IN).min(420)))
    } else {
        let lw = (w - 3 * IN) * 45 / 100;
        ((lw, h - IN), (lw + 2 * IN, 0, w - 3 * IN - lw, h - IN))
    };
    let t = theme();

    let now = b.plate(IN, 0, lw, lh, t.card, CARD).unflag(LV_OBJ_FLAG_CLICKABLE);
    let keys_y = lh - 3 * (KEY_H + 10) - 6;
    let line = now.row(12);
    let half = line.own_text(c"".as_ptr(), bold(28), accent());
    let time = line.own_text(c"--:--".as_ptr(), bold(96), t.ink);
    line.align(LV_ALIGN_TOP_MID, 0, (keys_y - 200) / 4);
    let date = now.own_text(c"".as_ptr(), bold(25), t.ink).align(LV_ALIGN_TOP_MID, 0, keys_y - 98);
    FACE.set(Face { time, half, date });
    ui_tab_clock_face();
    let (icon, words, ink) = told(c);
    let is_busy = icon.is_none();
    let say = now.row(8);
    match icon {
        Some(icon) => { say.icon(icon, ink); }
        None => ui_spin(say.icon(fixed!(foil_icon_again), accent()).0),
    }
    say.text(words, plain(), ink);
    say.align(LV_ALIGN_TOP_MID, 0, keys_y - 50);

    let wide = lw - 2 * IN;
    let at = |i: i32| (IN, keys_y + i * (KEY_H + 10), wide);
    if is_busy {
        if c.said == UI_CLOCK_PAIRING {
            now.own_text(c.phone_finds, bold(28), accent()).align(LV_ALIGN_TOP_MID, 0, keys_y + 26);
        }
        key(now, at(2), fixed!(foil_icon_stop), c"Cancel", Look::Raised, UI_CLOCK_STOP as i32);
    } else {
        key(now, at(0), fixed!(foil_icon_net), c"Set from the internet", Look::Main, UI_CLOCK_NET as i32);
        if c.has_phone {
            let (x, y, _) = at(1);
            key(now, (x, y, wide - KEY_H - 10), fixed!(foil_icon_blue), c"Set from the phone", Look::Raised, UI_CLOCK_PHONE as i32);
            let k = now.plate(x + wide - KEY_H, y, KEY_H, KEY_H, t.line, KEY_ROUND).press(t.paper, act(A_TOOL, UI_CLOCK_FORGET as i32));
            k.icon(fixed!(foil_icon_trash), t.quiet).center();
        } else {
            key(now, at(1), fixed!(foil_icon_blue), c"Set from a phone by Bluetooth", Look::Raised, UI_CLOCK_PHONE as i32);
        }
        key(now, at(2), fixed!(foil_icon_clock), if foil_settings.ampm { c"Show 24 hours" } else { c"Show AM and PM" }, Look::Raised, UI_CLOCK_HOURS as i32);
    }

    let hand = b.plate(rx, ry, rw, rh, t.card, CARD).unflag(LV_OBJ_FLAG_CLICKABLE);
    hand.text(c"Set by hand", bold(22), t.ink).pos(20, 18);
    const PARTS: [(&CStr, i32); 5] = [(c"Year", 5), (c"Month", 4), (c"Day", 4), (c"Hour", 5), (c"Minute", 4)];
    let (head, foot) = (92, 14);
    let (tall, each) = (rh - head - foot, (rw - 2 * IN) / 22);
    // What is chosen lies on a band through all of them.
    hand.plate(IN, head + tall / 2 - 28, rw - 2 * IN, 56, t.line, KEY_ROUND).unflag(LV_OBJ_FLAG_CLICKABLE);
    let mut x = (rw - 22 * each) / 2;
    for (i, (name, share)) in (0..).zip(PARTS) {
        let wide = share * each;
        let l = hand.text(name, plain(), t.quiet).pos(x, 58);
        lv_obj_set_width(l.0, wide);
        lv_obj_set_style_text_align(l.0, LV_TEXT_ALIGN_CENTER, 0);
        ui_clock_wheel(hand.0, i, x, head, wide, tall);
        x += wide;
    }
}
