//! Pieces that more than one page is made of.

use core::ffi::{c_char, CStr};

use crate::c::*;
use crate::frame::EDGE;
use crate::lv::*;
use crate::text::Text;

const KEY_TALL: i32 = 44;

/// The heading at the left of a page, and beside it how many there are.
pub fn title(words: &CStr, count: Option<i32>) {
    let row = Obj::root().row(12).pos(EDGE + 2, 18);
    row.text(words, bold(30), theme().ink);
    if let Some(n) = count {
        unsafe { ui_chip(row.0, Text::<16>::new().num(n, 1).as_ptr(), theme().line, theme().ink) };
    }
}

/// How a key stands out: the one main thing to do, the one that is chosen, or any other.
#[derive(Clone, Copy, PartialEq)]
pub enum Look { Main, Chosen, Plain, Raised }

/// A key as wide as its words, in a row of others.
pub fn pill(row: Obj, icon: Option<Fixed>, words: &CStr, look: Look, action: Action) {
    let t = theme();
    let (ground, down, ink) = match look {
        Look::Main => (BUTTER, BUTTER_DOWN, INK),
        Look::Chosen => (t.pill, t.pill, t.pill_text),
        Look::Plain => (t.card, t.line, t.ink),
        Look::Raised => (t.line, t.paper, t.ink),
    };
    let b = row.row(8).ground(ground).opacity(255);
    unsafe {
        lv_obj_set_height(b.0, KEY_TALL);
        lv_obj_set_style_pad_left(b.0, 18, 0);
        lv_obj_set_style_pad_right(b.0, 18, 0);
        lv_obj_set_style_radius(b.0, PILL, 0);
    }
    if let Some(icon) = icon {
        b.icon(icon, ink);
    }
    b.text(words, plain(), ink);
    b.press(down, action);
}

/// One of a few to choose from: all have a picture, and the one that is chosen says its name as well.
pub struct Segment {
    pub image: Fixed,
    pub name: &'static CStr,
    pub is_chosen: bool,
    /// The picture has colours of its own.
    pub is_picture: bool,
    pub action: Action,
}
pub fn segments(row: Obj, all: impl Iterator<Item = Segment>) {
    const TALL: i32 = 56;
    const PICTURE: i32 = 36;
    let t = theme();
    let group = row.row(4).ground(t.card).opacity(255);
    unsafe {
        lv_obj_set_height(group.0, TALL);
        lv_obj_set_style_pad_left(group.0, 4, 0);
        lv_obj_set_style_pad_right(group.0, 4, 0);
        lv_obj_set_style_radius(group.0, PILL, 0);
    }
    for s in all {
        let (ground, ink) = if s.is_chosen { (t.pill, t.pill_text) } else { (t.card, t.quiet) };
        let wide = unsafe { ui_text_width(word(s.name).as_ptr(), bold(18)) };
        let named = if s.is_chosen { wide + 14 } else { 0 };
        let k = group.plate(0, 0, 60 + named, TALL - 8, ground, PILL);
        if s.is_picture {
            let i = k.picture(s.image);
            let own = unsafe { lv_image_get_src_width(i.0) };
            i.scale(SCALE_ONE * PICTURE as u32 / own.max(1) as u32);
            i.align(LV_ALIGN_LEFT_MID, 30 - own / 2, 0);
        } else {
            k.icon_small(s.image, ink, 30, 0);
        }
        if s.is_chosen {
            k.text(s.name, bold(18), ink).align(LV_ALIGN_LEFT_MID, 54, 0);
        }
        k.press(if s.is_chosen { t.pill } else { t.line }, s.action);
    }
}

/// A round key with only a picture. Without an action it is there and quiet, so nothing beside it moves.
pub fn round(row: Obj, icon: Fixed, action: Option<Action>) {
    let t = theme();
    let k = row.plate(0, 0, KEY_TALL, KEY_TALL, t.card, PILL);
    k.icon_small(icon, if action.is_some() { t.ink } else { t.line }, KEY_TALL / 2, 0);
    if let Some(action) = action {
        k.press(t.line, action);
    }
}

/// The page before, where one is, and the page after.
pub fn turner(row: Obj, page: i32, pages: i32, to: impl Fn(i32) -> Action) {
    if pages < 2 {
        return;
    }
    let key = |n: i32| (0..pages).contains(&n).then(|| to(n));
    round(row, fixed!(foil_icon_back), key(page - 1));
    row.text_at(Text::<16>::new().num(page + 1, 1).add(b" / ").num(pages, 1).as_ptr(), plain(), theme().quiet);
    round(row, fixed!(foil_icon_next), key(page + 1));
}

/// A large empty card that says why, and what can be done about it.
pub fn nothing(top: i32, icon: Fixed, head: &CStr, words: *const c_char, key: Option<(Fixed, &CStr, Action)>) {
    let t = theme();
    let wide = stage().page_w - EDGE * 2;
    let b = Obj::root().plate(EDGE, top, wide, stage().page_h - top - 16, t.card, CARD);
    b.badge(icon, 72).align(LV_ALIGN_CENTER, 0, -92);
    b.text(head, bold(26), t.ink).align(LV_ALIGN_CENTER, 0, -26);
    b.text_at(words, plain(), t.quiet).align(LV_ALIGN_CENTER, 0, 10);
    if let Some((icon, words, action)) = key {
        let row = b.row(0);
        pill(row, Some(icon), words, Look::Main, action);
        row.align(LV_ALIGN_CENTER, 0, 72);
    }
}
