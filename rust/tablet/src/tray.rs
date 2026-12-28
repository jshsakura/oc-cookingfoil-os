//! What can be put on the board: beside it, or over it on a glass that stands, every widget as it will look, with its
//! name on it. One is drawn across to where it shall be, or tapped, and then it goes where there is room.

use core::ffi::c_void;

use crate::c::*;
use crate::dash::{self, Dash, Kind};
use crate::frame::is_tall;
use crate::home::{self, Do};
use crate::lv::*;
use crate::{stills, widgets};

const GAP: i32 = 12;
const TILE_H: i32 = 190;
/// So far a finger goes before it is told whether it pushes the pictures along or takes one.
const FAR: i32 = 14;
const MOST: usize = dash::FOILS.len() + dash::OFFERED.len();

#[derive(Clone, Copy)]
struct Tile {
    kind: Kind,
    obj: Obj,
    has_picture: bool,
}
static TILES: Kept<[Option<Tile>; MOST]> = Kept::new([None; MOST]);
static GALLERY: Kept<Obj> = Kept::new(Obj::NONE);
/// How far it was pushed.
static PUSHED: Kept<(i32, i32)> = Kept::new((0, 0));
static WIDE: Kept<i32> = Kept::new(0);

#[derive(Clone, Copy)]
struct Grab {
    from: lv_point_t,
    ghost: Obj,
    was: Dash,
}
static GRAB: Kept<Option<Grab>> = Kept::new(None);

pub fn forget() {
    let g = GALLERY.replace(Obj::NONE);
    if !g.is_none() {
        PUSHED.set(unsafe { (lv_obj_get_scroll_x(g.0), lv_obj_get_scroll_y(g.0)) });
    }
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

pub fn draw(d: &Dash, (x, y, w, h): (i32, i32, i32, i32)) {
    let t = theme();
    let g = Obj::root().plate(x, y, w, h, t.paper, CARD).flag(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE).unflag(LV_OBJ_FLAG_GESTURE_BUBBLE);
    unsafe {
        lv_obj_set_scroll_dir(g.0, if is_tall() { LV_DIR_HOR } else { LV_DIR_VER });
        lv_obj_set_scrollbar_mode(g.0, LV_SCROLLBAR_MODE_OFF);
    }
    GALLERY.set(g);
    let wide = if is_tall() { (w - 4 * GAP) / 3 } else { (w - 3 * GAP) / 2 };
    WIDE.set(wide);
    // Those that somebody put here come first: they are few, and what one looks for after fetching them.
    // Of those that nothing was picked for yet one is enough.
    let mut has_spare = false;
    let mut is_offered = |k: Kind| !d.has(k) && widgets::is_here(k) && (!crate::own::is_unset(k) || !core::mem::replace(&mut has_spare, true));
    let mut tiles = [None; MOST];
    let shown = dash::FOILS.iter().chain(&dash::OFFERED).copied().filter(|&k| is_offered(k));
    for (n, (tile, kind)) in tiles.iter_mut().zip(shown).enumerate() {
        let (across, down) = if is_tall() { (n as i32 / 2, n as i32 % 2) } else { (n as i32 % 2, n as i32 / 2) };
        let b = g.plate(GAP + across * (wide + GAP), GAP + down * (TILE_H + GAP), wide, TILE_H, t.card, CARD).flag(LV_OBJ_FLAG_CLICKABLE);
        b.unflag(LV_OBJ_FLAG_GESTURE_BUBBLE);
        let (image, name) = widgets::face(kind);
        b.icon(image, t.quiet).align(LV_ALIGN_CENTER, 0, -14);
        let sign = b.plate(8, TILE_H - 44, wide - 16, 36, 0, 12).opacity(185).unflag(LV_OBJ_FLAG_CLICKABLE);
        let line = sign.line(name.as_ptr(), bold(20), WHITE, 0, 0, wide - 36).align(LV_ALIGN_CENTER, 0, 0);
        unsafe { lv_obj_set_style_text_align(line.0, LV_TEXT_ALIGN_CENTER, 0) };
        if widgets::is_makers_name(kind, name) {
            line.words(name.as_ptr()); // past the dictionary
        }
        for code in [LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST, LV_EVENT_SHORT_CLICKED] {
            b.on(code, touched, n);
        }
        let mut now = Tile { kind, obj: b, has_picture: false };
        if stills::known(kind, picture_of(kind).1).is_some() {
            now.has_picture = show(&now);
        }
        *tile = Some(now);
    }
    TILES.set(tiles);
    unsafe {
        lv_obj_update_layout(g.0);
        let (x, y) = PUSHED.get();
        if is_tall() { lv_obj_scroll_to_x(g.0, x, false) } else { lv_obj_scroll_to_y(g.0, y.min(lv_obj_get_scroll_y(g.0) + lv_obj_get_scroll_bottom(g.0)).max(0), false) }
    }
}
/// How large the widget is drawn, and how large its picture is on the tile.
fn picture_of(kind: Kind) -> ((i32, i32), (i32, i32)) {
    let (w, h) = home::pixels(cells_of(kind));
    let wide = WIDE.get();
    let to = if w * TILE_H > h * wide { (wide, h * wide / w) } else { (w * TILE_H / h, TILE_H) };
    ((w, h), to)
}
fn show(t: &Tile) -> bool {
    let (full, to) = picture_of(t.kind);
    let Some(s) = stills::of(t.kind, full, to) else { return false };
    unsafe { lv_obj_delete(lv_obj_get_child(t.obj.0, 0)) }; // the mark that stood for it
    let o = s.on(t.obj).pos((WIDE.get() - to.0) / 2, (TILE_H - to.1) / 2);
    unsafe { lv_obj_move_to_index(o.0, 0) };
    true
}
/// One picture at a time, those that are seen first.
pub fn tick() {
    let g = GALLERY.get();
    if g.is_none() || GRAB.get().is_some_and(|g| !g.ghost.is_none()) {
        return;
    }
    let area = |o: Obj| {
        let mut a = lv_area_t { x1: 0, y1: 0, x2: 0, y2: 0 };
        unsafe { lv_obj_get_coords(o.0, &mut a) };
        a
    };
    let all = area(g);
    let tiles = unsafe { &mut *TILES.at() };
    for t in tiles.iter_mut().flatten().filter(|t| !t.has_picture) {
        let a = area(t.obj);
        if a.x2 >= all.x1 && a.x1 <= all.x2 && a.y2 >= all.y1 && a.y1 <= all.y2 {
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
    match stills::of(kind, full, to) {
        Some(s) => s.on(b).pos(-3, -3),
        None => b.icon(widgets::face(kind).0, theme().ink).center(),
    };
    b
}
