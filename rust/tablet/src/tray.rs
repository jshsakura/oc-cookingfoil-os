//! What can be put on the board: beside it, or over it on a glass that stands, every widget as it will look, with its
//! name on it, a page of them at a time. One is drawn across to where it shall be, or tapped, and then it goes where there is room.

use core::ffi::c_void;

use crate::c::*;
use crate::dash::{self, Dash, Kind};
use crate::frame::is_tall;
use crate::home::{self, Do};
use crate::lv::*;
use crate::{parts, stills, widgets};

const GAP: i32 = 12;
/// On a page of them.
const EACH: usize = 6;
/// At the foot: the page before, which one this is, and the one after.
const FOOT_H: i32 = 52;
const KEY_WIDE: i32 = 64;
const DOT: i32 = 8;
/// So far a finger goes before it is told whether it pushes the pictures along or takes one.
const FAR: i32 = 14;
/// The shelves are chosen among over the pictures.
const HEAD: i32 = 60;
const MOST: usize = {
    let (mut most, mut i) = (0, 0);
    while i < dash::SHELVES.len() {
        if dash::SHELVES[i].len() > most {
            most = dash::SHELVES[i].len();
        }
        i += 1;
    }
    most + dash::FOILS.len()
};

#[derive(Clone, Copy)]
struct Tile {
    kind: Kind,
    obj: Obj,
    has_picture: bool,
}
static TILES: Kept<[Option<Tile>; MOST]> = Kept::new([None; MOST]);
static GALLERY: Kept<Obj> = Kept::new(Obj::NONE);
/// The page that is seen, and how many there are.
static PAGE: Kept<i32> = Kept::new(0);
static PAGES: Kept<i32> = Kept::new(1);
static SHELF: Kept<usize> = Kept::new(0);
/// A page, wide and high, and a tile on it.
static LEAF: Kept<(i32, i32)> = Kept::new((1, 1));
static SIZE: Kept<(i32, i32)> = Kept::new((1, 1));
/// A key was pressed and its page is still on the way, from here: until they stand elsewhere the dots go by the key.
static AIM: Kept<Option<i32>> = Kept::new(None);
/// The dots with the keys either side of them.
static FOOT: Kept<Obj> = Kept::new(Obj::NONE);

#[derive(Clone, Copy)]
struct Grab {
    from: lv_point_t,
    ghost: Obj,
    was: Dash,
}
static GRAB: Kept<Option<Grab>> = Kept::new(None);

pub fn forget() {
    GALLERY.set(Obj::NONE);
    FOOT.set(Obj::NONE);
    AIM.set(None);
    TILES.set([None; MOST]);
    GRAB.set(None);
}

/// The size it is shown at: small ones as they are placed most, others as they come.
fn cells_of(kind: Kind) -> (u8, u8) {
    if matches!(kind, Kind::Week | Kind::Days | Kind::News | Kind::Graph | Kind::World) {
        return (4, 3); // small they leave out what they are for
    }
    let (w, h) = kind.least();
    if w <= 2 && h <= 3 { (2, 3) } else { kind.start() }
}

pub fn pick(shelf: usize) {
    SHELF.set(shelf.min(dash::SHELVES.len() - 1));
    PAGE.set(0);
}

pub fn draw(d: &Dash, (x, y, w, h): (i32, i32, i32, i32)) {
    let t = theme();
    let named = [
        (fixed!(foil_icon_star), c"Picks"), (fixed!(foil_icon_clock), c"Clocks"), (fixed!(foil_icon_sky), c"Facts"),
        (fixed!(foil_icon_games), c"Games"), (fixed!(foil_icon_bolt), c"Device"), (fixed!(foil_icon_dice), c"Extras"),
    ];
    let shelf = SHELF.get();
    parts::strip(x, y, w, named.into_iter().enumerate().map(|(i, (image, name))| {
        parts::Segment { image, name, is_chosen: i == shelf, is_picture: false, action: Do::Shelf.action(i as i32) }
    }));
    let (y, h) = (y + HEAD, h - HEAD);
    let (across, down) = if is_tall() { (3, 2) } else { (2, 3) };
    let leaf = (w, h - FOOT_H);
    let (wide, high) = ((w - (across + 1) * GAP) / across, (leaf.1 - down * GAP) / down);
    LEAF.set(leaf);
    SIZE.set((wide, high));
    let g = Obj::root().plate(x, y, leaf.0, leaf.1, t.paper, CARD).flag(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_SCROLL_ONE).unflag(LV_OBJ_FLAG_GESTURE_BUBBLE);
    unsafe {
        lv_obj_set_scroll_dir(g.0, if is_tall() { LV_DIR_HOR } else { LV_DIR_VER });
        if is_tall() { lv_obj_set_scroll_snap_x(g.0, LV_SCROLL_SNAP_START) } else { lv_obj_set_scroll_snap_y(g.0, LV_SCROLL_SNAP_START) }
        lv_obj_set_scrollbar_mode(g.0, LV_SCROLLBAR_MODE_OFF);
    }
    GALLERY.set(g);
    let mut leaf_now = Obj::NONE;
    // Those that somebody put here come first: they are few, and what one looks for after fetching them.
    // Of those that nothing was picked for yet one is enough.
    let mut has_spare = false;
    let mut is_offered = |k: Kind| !d.has(k) && widgets::is_here(k) && (!crate::own::is_unset(k) || !core::mem::replace(&mut has_spare, true));
    let (mut tiles, mut pages) = ([None; MOST], 0);
    let shown = dash::FOILS.iter().filter(|_| shelf == 0).chain(dash::SHELVES[shelf]).copied().filter(|&k| is_offered(k));
    for (n, (tile, kind)) in tiles.iter_mut().zip(shown).enumerate() {
        if n % EACH == 0 {
            let (x, y) = if is_tall() { (pages * leaf.0, 0) } else { (0, pages * leaf.1) };
            leaf_now = g.plate(x, y, leaf.0, leaf.1, t.paper, 0).opacity(0).flag(LV_OBJ_FLAG_SNAPPABLE).unflag(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
            pages += 1;
        }
        let at = (n % EACH) as i32;
        let b = leaf_now.plate(GAP + at % across * (wide + GAP), GAP + at / across * (high + GAP), wide, high, t.card, CARD).flag(LV_OBJ_FLAG_CLICKABLE);
        b.unflag(LV_OBJ_FLAG_GESTURE_BUBBLE);
        let (image, name) = widgets::face(kind);
        b.icon(image, t.quiet).align(LV_ALIGN_CENTER, 0, -14);
        let sign = b.plate(8, high - 42, wide - 16, 34, 0, 12).opacity(185).unflag(LV_OBJ_FLAG_CLICKABLE);
        let line = sign.line(name.as_ptr(), bold(20), WHITE, 0, 0, wide - 36).align(LV_ALIGN_CENTER, 0, 0);
        unsafe { lv_obj_set_style_text_align(line.0, LV_TEXT_ALIGN_CENTER, 0) };
        if widgets::is_makers_name(kind, name) {
            line.words(name.as_ptr()); // past the dictionary
        }
        for code in [LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST, LV_EVENT_SHORT_CLICKED] {
            b.on(code, touched, n);
        }
        let mut now = Tile { kind, obj: b, has_picture: false };
        if stills::known(kind, picture_of(kind).1) {
            now.has_picture = show(&now);
        }
        *tile = Some(now);
    }
    TILES.set(tiles);
    PAGES.set(pages.max(1));
    PAGE.set(PAGE.get().clamp(0, PAGES.get() - 1));
    unsafe { lv_obj_update_layout(g.0) };
    scroll_to(PAGE.get(), false);
    draw_foot(x, y + leaf.1, w);
}
fn scroll_to(page: i32, is_slow: bool) {
    let (g, (w, h)) = (GALLERY.get(), LEAF.get());
    unsafe { if is_tall() { lv_obj_scroll_to_x(g.0, page * w, is_slow) } else { lv_obj_scroll_to_y(g.0, page * h, is_slow) } }
}
fn pushed() -> i32 {
    let g = GALLERY.get();
    unsafe { if is_tall() { lv_obj_get_scroll_x(g.0) } else { lv_obj_get_scroll_y(g.0) } }
}
/// Pages that lie under each other are turned by keys that point up and down.
fn draw_foot(x: i32, y: i32, w: i32) {
    let pages = PAGES.get();
    if pages < 2 {
        return;
    }
    let foot = Obj::root().plate(x, y, w, FOOT_H, theme().paper, 0).opacity(0).unflag(LV_OBJ_FLAG_CLICKABLE);
    for (n, image) in [fixed!(foil_icon_back), fixed!(foil_icon_next)].into_iter().enumerate() {
        let k = foot.plate(if n == 0 { GAP } else { w - GAP - KEY_WIDE }, 6, KEY_WIDE, FOOT_H - 8, theme().card, KEY_ROUND);
        k.flag(LV_OBJ_FLAG_CLICKABLE).on(LV_EVENT_CLICKED, turned, n);
        let i = k.icon_small(image, theme().ink, KEY_WIDE / 2, 0);
        if !is_tall() {
            unsafe { lv_image_set_rotation(i.0, 900) };
        }
    }
    let dots = foot.row(DOT);
    for _ in 0..pages {
        dots.plate(0, 0, DOT, DOT, theme().line, PILL);
    }
    dots.center();
    FOOT.set(foot);
    mark_page();
}
/// The dot of the page that is seen, long and in colour, and a quiet key where there is no further page.
fn mark_page() {
    let (foot, t, page) = (FOOT.get(), theme(), PAGE.get());
    let child = |of: Obj, i: i32| Obj(unsafe { lv_obj_get_child(of.0, i) });
    if foot.is_none() {
        return;
    }
    for (i, can) in [page > 0, page + 1 < PAGES.get()].into_iter().enumerate() {
        child(child(foot, i as i32), 0).tint(if can { t.ink } else { t.line }, t.ink);
    }
    for i in 0..PAGES.get() {
        let dot = child(child(foot, 2), i).ground(if i == page { accent() } else { t.line });
        unsafe { lv_obj_set_width(dot.0, if i == page { 3 * DOT } else { DOT }) };
    }
}
unsafe extern "C" fn turned(e: *mut c_void) {
    let to = PAGE.get() + if lv_event_get_user_data(e) as usize == 0 { -1 } else { 1 };
    if (0..PAGES.get()).contains(&to) {
        foil_chime(CHIME_TAP);
        PAGE.set(to);
        AIM.set(Some(pushed()));
        mark_page();
        scroll_to(to, true);
    }
}
/// How large the widget is drawn, and how large its picture is on the tile.
fn picture_of(kind: Kind) -> ((i32, i32), (i32, i32)) {
    let (w, h) = home::pixels(cells_of(kind));
    let (wide, high) = SIZE.get();
    let to = if w * high > h * wide { (wide, h * wide / w) } else { (w * high / h, high) };
    ((w, h), to)
}
fn show(t: &Tile) -> bool {
    let (full, to) = picture_of(t.kind);
    if !stills::make(t.kind, full, to) {
        return false;
    }
    unsafe { lv_obj_delete(lv_obj_get_child(t.obj.0, 0)) }; // the mark that stood for it
    let o = stills::on(t.obj, t.kind, to).pos((SIZE.get().0 - to.0) / 2, (SIZE.get().1 - to.1) / 2);
    unsafe { lv_obj_move_to_index(o.0, 0) };
    true
}
/// One picture at a time, those that are seen first, and then those of the page after, so it is there when it is turned to.
pub fn tick() {
    let g = GALLERY.get();
    if g.is_none() || GRAB.get().is_some_and(|g| !g.ghost.is_none()) {
        return;
    }
    let (far, leaf) = (pushed(), if is_tall() { LEAF.get().0 } else { LEAF.get().1 });
    let near = ((far + leaf / 2) / leaf).clamp(0, PAGES.get() - 1);
    let is_still = far % leaf == 0;
    if let Some(from) = AIM.get() {
        if near == PAGE.get() || (is_still && far != from) {
            AIM.set(None);
        }
    } else if near != PAGE.get() {
        PAGE.set(near);
        mark_page();
    }
    let tiles = unsafe { &mut *TILES.at() };
    for page in [far / leaf, far / leaf + 1] {
        if page != far / leaf && is_still && GRAB.get().is_some() {
            return; // nothing that is not seen yet is drawn under a finger
        }
        let first = (page.max(0) as usize * EACH).min(MOST);
        for t in tiles[first..(first + EACH).min(MOST)].iter_mut().flatten().filter(|t| !t.has_picture) {
            show(t);
            t.has_picture = true; // or there is no room for one, and it keeps its mark
            return;
        }
    }
}

unsafe extern "C" fn touched(e: *mut c_void) {
    let n = lv_event_get_user_data(e) as usize;
    let Some(tile) = TILES.get().get(n).copied().flatten() else { return };
    let mut at = lv_point_t { x: 0, y: 0 };
    lv_indev_get_point(lv_indev_active(), &mut at);
    match lv_event_get_code(e) {
        LV_EVENT_PRESSED => GRAB.set(Some(Grab { from: at, ghost: Obj::NONE, was: home::arranged() })),
        LV_EVENT_PRESSING => {
            let Some(mut g) = GRAB.get() else { return };
            if g.ghost.is_none() {
                let (x, y) = (at.x - g.from.x, at.y - g.from.y);
                let (over, along) = if is_tall() { (y, x) } else { (x, y) };
                if along.abs() > FAR && along.abs() >= over {
                    return GRAB.set(None); // it pushes them along
                }
                if over < FAR {
                    return;
                }
                GALLERY.get().unflag(LV_OBJ_FLAG_SCROLLABLE);
                foil_chime(CHIME_LIFT);
                g.ghost = ghost(tile.kind);
                GRAB.set(Some(g));
            }
            let (w, h) = (lv_obj_get_width(g.ghost.0), lv_obj_get_height(g.ghost.0));
            g.ghost.pos(at.x - stage().page_x - w / 2, at.y - h / 2);
            home::hover(tile.kind, &g.was, at);
        }
        LV_EVENT_SHORT_CLICKED => {
            if GRAB.replace(None).is_some_and(|g| g.ghost.is_none()) {
                home::ui_tab_sound(Do::Add as i32);
                home::put_in(tile.kind);
            }
        }
        _ => {
            let Some(g) = GRAB.get().filter(|g| !g.ghost.is_none()) else { return };
            GRAB.set(None);
            lv_obj_delete(g.ghost.0);
            GALLERY.get().flag(LV_OBJ_FLAG_SCROLLABLE);
            home::land(tile.kind);
        }
    }
}
/// What goes along under the finger: the same picture.
fn ghost(kind: Kind) -> Obj {
    let (full, to) = picture_of(kind);
    let b = Obj::root().plate(0, 0, to.0, to.1, theme().line, CARD).unflag(LV_OBJ_FLAG_CLICKABLE).outline(accent(), 3);
    if stills::make(kind, full, to) {
        stills::on(b, kind, to).pos(-3, -3);
    } else {
        b.icon(widgets::face(kind).0, theme().ink).center();
    }
    b
}
