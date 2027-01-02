//! The page of the game pad: what is known of it, and those nearby while they are looked for.

use core::ffi::CStr;

use crate::c::*;
use crate::frame::{page_stage, BODY, EDGE, TOP};
use crate::lv::*;
use crate::parts::{self, Look};
use crate::text::Text;

const MARK: i32 = 96;
const ROW: i32 = 64;
const GAP: i32 = 10;

fn key(n: u32) -> Action {
    act(A_BLUE, n as i32)
}

const CELL: i32 = 84;

/// What each key of a game is on this pad. The one that was pressed waits for its key.
fn keys_page() {
    parts::page(c"Pad buttons", None);
    let (t, b) = (theme(), parts::body());
    let waits = unsafe { ui_pad_waits() };
    let words = if waits >= 0 { c"Press the key on the pad. Touch it again for the pad's own" } else { c"Choose a button, then press the key on the pad" };
    let wide = unsafe { stage().page_w } - 4 * EDGE;
    let l = b.text(words, plain(), t.quiet);
    unsafe { lv_obj_set_width(l.0, wide) };
    l.pos(EDGE, 0);
    let across = if wide > 700 { 4 } else { 2 };
    let w = (wide - GAP * (across - 1)) / across;
    for n in 0.. {
        let name = unsafe { ui_pad_key(n) };
        if name.is_null() {
            break;
        }
        let is_waiting = n == waits;
        let (back, ink, quiet) = if is_waiting { (accent(), INK, INK) } else { (t.card, t.ink, t.quiet) };
        let cell = b.plate(EDGE + n % across * (w + GAP), 44 + n / across * (CELL + GAP), w, CELL, back, CARD);
        cell.press(if is_waiting { accent_down() } else { t.line }, key(UI_PAD_KEY + n as u32));
        cell.text_at(name, bold(20), ink).pos(18, 14);
        let now = unsafe { ui_pad_key_now(n) };
        let (below, is_own) = match unsafe { *now } {
            _ if is_waiting => (c"Press a key".as_ptr(), false),
            0 => (c"As it came".as_ptr(), false),
            _ => (now, true),
        };
        cell.text_at(below, plain(), if is_own { accent() } else { quiet }).pos(18, 46);
    }
}

/// # Safety
/// Only from the interface's thread; the names stay until it asks for them again.
#[no_mangle]
unsafe extern "C" fn ui_tab_pad() {
    page_stage();
    if ui_pad_on_keys() {
        return keys_page();
    }
    parts::page(c"Bluetooth", None);
    let (t, b) = (theme(), parts::body());
    let state = port_pad_state();
    let known = port_pad_name();
    let has_known = *known != 0;
    let is_on = state == PORT_PAD_ON;

    // Nothing is listed under it but while it looks for pads: then it stands nearer the middle.
    let down = if state == PORT_PAD_SEARCHING { 0 } else { 34 };
    let mark = b.plate(0, 0, MARK, MARK, if is_on { accent() } else { t.card }, PILL).align(LV_ALIGN_TOP_MID, 0, 28 + down);
    mark.icon(fixed!(foil_icon_games), if is_on { INK } else { t.quiet }).center();
    let head = match state {
        PORT_PAD_OFF => c"Bluetooth is off",
        PORT_PAD_BROKEN => c"Bluetooth did not start",
        PORT_PAD_SEARCHING => c"Looking for game pads",
        PORT_PAD_JOINING => c"Connecting",
        PORT_PAD_FAILED => c"It did not connect",
        PORT_PAD_ON => c"Connected",
        _ if has_known => c"Not connected",
        _ => c"No game pad yet",
    };
    b.text(head, bold(30), t.ink).align(LV_ALIGN_TOP_MID, 0, 142 + down);
    let shows_name = has_known && matches!(state, PORT_PAD_ON | PORT_PAD_JOINING | PORT_PAD_FAILED | PORT_PAD_WAITING);
    if shows_name {
        let line = b.row(12);
        line.own_text(known, bold(20), t.ink);
        let percent = port_pad_battery();
        if is_on && percent >= 0 {
            ui_chip(line.0, Text::<8>::new().num(percent, 1).add(b"%").as_ptr(), t.card, t.ink);
        }
        line.align(LV_ALIGN_TOP_MID, 0, 188 + down);
    }
    let words = match state {
        PORT_PAD_OFF => c"Turn it on to use a wireless game pad",
        PORT_PAD_BROKEN => c"Turn it off and on again",
        PORT_PAD_SEARCHING | PORT_PAD_FAILED => c"Hold the pair button of the pad until its light blinks fast",
        PORT_PAD_JOINING => c"Keep the pad close",
        PORT_PAD_ON => c"The arrows move, the lower button presses, the right one goes back",
        _ if has_known => c"Press the button that turns the pad on",
        _ => c"For pads with Bluetooth LE, such as those of Xbox Series.\nPlayStation and Switch pads speak another Bluetooth",
    };
    let l = b.text(words, plain(), t.quiet);
    lv_obj_set_width(l.0, stage().page_w - 2 * EDGE - 60);
    lv_obj_set_style_text_align(l.0, LV_TEXT_ALIGN_CENTER, 0);
    l.align(LV_ALIGN_TOP_MID, 0, down + if shows_name { 222 } else { 190 });

    let keys = b.row(12);
    // Upright there is no room for four beside each other.
    let below = if is_on && stage().page_w < 780 { b.row(12) } else { keys };
    if !matches!(state, PORT_PAD_OFF | PORT_PAD_BROKEN) {
        let (icon, name) = match state {
            PORT_PAD_SEARCHING => (fixed!(foil_icon_stop), c"Stop"),
            _ if has_known => (fixed!(foil_icon_search), c"Find another"),
            _ => (fixed!(foil_icon_search), c"Find a pad"),
        };
        if state != PORT_PAD_JOINING {
            let look = if has_known || state == PORT_PAD_SEARCHING { Look::Plain } else { Look::Main };
            parts::pill(keys, Some(icon), name, look, key(UI_PAD_SEARCH));
        }
        if is_on {
            parts::pill(keys, Some(fixed!(foil_icon_pad)), c"Pad buttons", Look::Plain, key(UI_PAD_KEYS));
        }
        if has_known && state != PORT_PAD_SEARCHING {
            parts::pill(below, Some(fixed!(foil_icon_trash)), c"Forget", Look::Plain, key(UI_PAD_FORGET));
        }
    }
    let is_off = state == PORT_PAD_OFF;
    let power: &CStr = if is_off { c"Turn Bluetooth on" } else { c"Turn Bluetooth off" };
    parts::pill(below, Some(fixed!(foil_icon_blue)), power, if is_off { Look::Main } else { Look::Plain }, key(UI_PAD_POWER));
    if below.0 != keys.0 {
        below.align(LV_ALIGN_TOP_MID, 0, 344 + down);
    }
    keys.align(LV_ALIGN_TOP_MID, 0, down + if below.0 != keys.0 { 288 } else { 276 });

    if state != PORT_PAD_SEARCHING {
        return;
    }
    // Those nearby, one under the other; more than fit are scrolled to.
    let (wide, top) = (stage().page_w - 2 * EDGE, 344);
    let room = stage().page_h - BODY - TOP - top;
    let list = b.plate(0, top, wide, room, t.paper, 0).flag(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_scroll_dir(list.0, LV_DIR_VER);
    let across = (wide - 40).min(560);
    for i in 0.. {
        let name = port_pad_found(i);
        if name.is_null() {
            break;
        }
        let row = list.plate((wide - across) / 2, i * (ROW + GAP), across, ROW, t.card, CARD);
        row.press(t.line, key(UI_PAD_PICK + i as u32));
        row.icon_duo_small(fixed!(foil_icon_games), 28, ROW / 2, 0);
        let l = row.own_text(name, bold(20), t.ink);
        lv_label_set_long_mode(l.0, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_size(l.0, across - 130, lv_font_get_line_height(bold(20)));
        l.align(LV_ALIGN_LEFT_MID, 66, 0);
        row.icon(fixed!(foil_icon_next), t.quiet).align(LV_ALIGN_RIGHT_MID, -18, 0);
    }
}
