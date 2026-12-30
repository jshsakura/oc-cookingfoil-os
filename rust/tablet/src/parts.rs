//! Pieces that more than one page is made of.

use core::ffi::{c_char, CStr};

use crate::c::*;
use crate::frame::{BODY, EDGE, HEAD, TOP};
use crate::lv::*;
use crate::text::Text;

const KEY_TALL: i32 = 44;

/// From the edge of a card to the words and to the keys in its head.
pub const HEAD_IN: i32 = 22;
pub const KEYS_IN: i32 = (HEAD - KEY_TALL) / 2;

/// A page that is one card: what it is called at the left of its head. From here on the colours are those of
/// things on a card.
pub fn page(words: &CStr, count: Option<i32>) {
    unsafe { ui_page_card() };
    title(words, count, EDGE, TOP);
}
/// What stands under that head.
pub fn body() -> Obj {
    let page = stage();
    Obj::root().plate(EDGE, BODY, page.page_w - 2 * EDGE, page.page_h - BODY - TOP, theme().paper, CARD)
}
/// The keys at the right of the head of a card that ends at `right` and begins at `top`.
pub fn corner(keys: Obj, right: i32, top: i32) {
    keys.align(LV_ALIGN_TOP_RIGHT, right - KEYS_IN - stage().page_w, top + KEYS_IN);
}
/// Draws with the colours of things on a card, for a page of several.
pub fn on_card(draw: impl FnOnce()) {
    let was = stage();
    unsafe { ui_on_card() };
    draw();
    set_stage(was);
}

/// What a card at (x, y) is, and how many there are in it.
pub fn title(words: &CStr, count: Option<i32>, x: i32, y: i32) {
    let back = if x == EDGE && unsafe { ui_head_back() } { UI_HEAD_BACK as i32 } else { 0 };
    let row = Obj::root().row(12).pos(x + HEAD_IN + back, y);
    unsafe { lv_obj_set_height(row.0, HEAD) };
    row.text(words, bold(26), theme().ink);
    if let Some(n) = count {
        unsafe { ui_chip(row.0, Text::<16>::new().num(n, 1).as_ptr(), theme().line, theme().ink) };
    }
}

/// How a key stands out: the one main thing to do, the one that is chosen, one that takes something away, or any other.
#[derive(Clone, Copy, PartialEq)]
pub enum Look { Main, Chosen, Plain, Raised, Danger }

/// A key as wide as its words, in a row of others.
pub fn pill(row: Obj, icon: Option<Fixed>, words: &CStr, look: Look, action: Action) {
    let (b, ink) = pill_plate(row, look);
    if let Some(icon) = icon {
        b.icon(icon, ink);
    }
    b.text(words, plain(), ink);
    b.press(pill_down(look), action);
}
/// In the place of a key that was pressed, until what it asked for is there.
pub fn busy_pill(row: Obj, words: &CStr) {
    let (b, ink) = pill_plate(row, Look::Raised);
    unsafe { ui_spin(b.icon(fixed!(foil_icon_again), ink).0) };
    b.text(words, plain(), ink);
}
/// The same with a stranger's words on it, which are shown as they are.
pub fn own_pill(row: Obj, words: &CStr, look: Look, action: Action) {
    let (b, ink) = pill_plate(row, look);
    b.own_text(words.as_ptr(), plain(), ink);
    b.press(pill_down(look), action);
}
fn pill_down(look: Look) -> u32 {
    match look {
        Look::Main => accent_down(),
        Look::Chosen => theme().pill,
        Look::Plain | Look::Danger => theme().line,
        Look::Raised => theme().paper,
    }
}
fn pill_colors(look: Look) -> (u32, u32) {
    let t = theme();
    match look {
        Look::Main => (accent(), INK),
        Look::Chosen => (t.pill, t.pill_text),
        Look::Plain => (t.card, t.ink),
        Look::Raised => (t.line, t.ink),
        Look::Danger => (t.card, ALERT),
    }
}

/// One of the keys of a page. Without words it is as wide as it is high.
pub struct Key {
    pub icon: Option<Fixed>,
    pub words: Option<&'static CStr>,
    pub look: Look,
    /// How much of the row it gets next to the others.
    pub share: i32,
    pub action: Action,
}
pub const WIDE_TALL: i32 = 52;
/// The keys of a page side by side, from one end of the row to the other.
pub fn wide_keys(x: i32, y: i32, wide: i32, keys: &[Key]) {
    const GAP: i32 = 12;
    let squares = keys.iter().filter(|k| k.words.is_none()).count() as i32;
    let shares: i32 = keys.iter().filter(|k| k.words.is_some()).map(|k| k.share).sum::<i32>().max(1);
    let room = wide - GAP * (keys.len() as i32 - 1) - squares * WIDE_TALL;
    let mut at = x;
    for (i, k) in keys.iter().enumerate() {
        let w = if i + 1 == keys.len() { x + wide - at } else if k.words.is_some() { room * k.share / shares } else { WIDE_TALL };
        let (ground, ink) = pill_colors(k.look);
        let b = Obj::root().plate(at, y, w, WIDE_TALL, ground, KEY_ROUND).press(pill_down(k.look), k.action);
        let inner = b.row(8).unflag(LV_OBJ_FLAG_CLICKABLE);
        if let Some(icon) = k.icon {
            inner.icon(icon, ink);
        }
        if let Some(words) = k.words {
            inner.text(words, plain(), ink);
        }
        inner.center();
        at += w + GAP;
    }
}

fn pill_plate(row: Obj, look: Look) -> (Obj, u32) {
    let (ground, ink) = pill_colors(look);
    let b = row.row(8).ground(ground).opacity(255);
    unsafe {
        lv_obj_set_height(b.0, KEY_TALL);
        lv_obj_set_style_pad_left(b.0, 18, 0);
        lv_obj_set_style_pad_right(b.0, 18, 0);
        lv_obj_set_style_radius(b.0, KEY_ROUND, 0);
    }
    (b, ink)
}

const TALL: i32 = 52;

/// One of a few to choose from: all have a picture, and the one that is chosen says its name as well.
pub struct Segment {
    pub image: Fixed,
    pub name: &'static CStr,
    pub is_chosen: bool,
    /// The picture has colours of its own.
    pub is_picture: bool,
    pub action: Action,
}
pub fn segments(row: Obj, all: impl Iterator<Item = Segment>) -> Obj {
    const PICTURE: i32 = 36;
    let t = theme();
    let group = row.row(4).ground(t.card).opacity(255);
    unsafe {
        lv_obj_set_height(group.0, TALL);
        lv_obj_set_style_pad_left(group.0, 4, 0);
        lv_obj_set_style_pad_right(group.0, 4, 0);
        lv_obj_set_style_radius(group.0, CARD, 0);
    }
    for s in all {
        let (ground, ink) = if s.is_chosen { (t.pill, t.pill_text) } else { (t.card, t.quiet) };
        let wide = unsafe { ui_text_width(word(s.name).as_ptr(), bold(18)) };
        let named = if s.is_chosen { wide + 14 } else { 0 };
        let k = group.plate(0, 0, 60 + named, TALL - 8, ground, KEY_ROUND);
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
    group
}

const NOWHERE: lv_area_t = lv_area_t { x1: 0, y1: 0, x2: 0, y2: 0 };
/// The same with more of them than there may be room for: then it is pushed sideways, and opens with the
/// chosen one in its middle. How wide it came out.
pub fn strip(x: i32, y: i32, room: i32, all: impl Iterator<Item = Segment>) -> i32 {
    let strip = Obj::root().plate(x, y, room, TALL, theme().card, CARD).flag(LV_OBJ_FLAG_SCROLLABLE);
    let mut chosen = None;
    let group = segments(strip, all.enumerate().map(|(i, s)| {
        if s.is_chosen {
            chosen = Some(i as i32);
        }
        s
    }));
    // Its own ground has square ends where it is cut off; the strip's are round.
    group.opacity(0);
    unsafe {
        lv_obj_set_scroll_dir(strip.0, LV_DIR_HOR);
        lv_obj_set_scrollbar_mode(strip.0, LV_SCROLLBAR_MODE_OFF);
        lv_obj_update_layout(strip.0);
        let whole = lv_obj_get_width(group.0);
        if whole <= room {
            lv_obj_set_width(strip.0, whole);
            return whole;
        }
        if let Some(at) = chosen {
            let (mut k, mut all) = (NOWHERE, NOWHERE);
            lv_obj_get_coords(lv_obj_get_child(group.0, at), &mut k);
            lv_obj_get_coords(group.0, &mut all);
            let middle = (k.x1 + k.x2) / 2 - all.x1;
            lv_obj_scroll_to_x(strip.0, (middle - room / 2).clamp(0, whole - room), false);
        }
    }
    room
}

/// The ways of using one app, at the head of its page. Its own key stands left of them.
/// # Safety
/// `images` and `names` hold `count` of each, and the names live as long as the system.
#[no_mangle]
unsafe extern "C" fn ui_tab_modes(images: *const *const lv_image_dsc_t, names: *const *const c_char, count: i32, on: i32, first_key: i32) -> *mut lv_obj_t {
    let page = stage();
    set_stage(ui_t { stage: BASE, x: 0, y: 0, ..page });
    let row = Obj::root().row(0);
    segments(row, (0..count).map(|i| {
        let (image, name) = (*images.add(i as usize), CStr::from_ptr(*names.add(i as usize)));
        Segment { image: Fixed(image.cast()), name, is_chosen: i == on, is_picture: false, action: act(A_TOOL, first_key + i) }
    }));
    row.align(LV_ALIGN_TOP_RIGHT, -(EDGE + 6), TOP + 6);
    set_stage(page);
    row.0
}

/// A square key with only a picture. Without an action it is there and quiet, so nothing beside it moves.
pub fn round(row: Obj, icon: Fixed, action: Option<Action>) {
    let t = theme();
    let k = row.plate(0, 0, KEY_TALL, KEY_TALL, t.card, KEY_ROUND);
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

/// Nothing on the card of the page from `top` down: why, and what can be done about it.
pub fn nothing(top: i32, icon: Fixed, head: &CStr, words: *const c_char, key: Option<(Fixed, &CStr, Action)>) {
    let t = theme();
    let wide = stage().page_w - EDGE * 2;
    let b = Obj::root().plate(EDGE, top, wide, stage().page_h - top - TOP, t.paper, CARD);
    b.plate(0, 0, 72, 72, t.card, 22).align(LV_ALIGN_CENTER, 0, -92).icon_duo(icon).center();
    b.text(head, bold(26), t.ink).align(LV_ALIGN_CENTER, 0, -26);
    let words = b.text_at(words, plain(), t.quiet);
    unsafe { lv_obj_set_style_text_align(words.0, LV_TEXT_ALIGN_CENTER, 0) };
    words.align(LV_ALIGN_TOP_MID, 0, (stage().page_h - top - TOP) / 2);
    if let Some((icon, words, action)) = key {
        let row = b.row(0);
        pill(row, Some(icon), words, Look::Main, action);
        row.align(LV_ALIGN_CENTER, 0, 94);
    }
}
