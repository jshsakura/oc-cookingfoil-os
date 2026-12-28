//! The home. On the left the dock, beside it the stage with one large widget, on the right half the board:
//! widgets where the person put them, pushed up and down, and over its foot the bar one asks at. On a glass that
//! stands the large one heads the board and is pushed along with it.

use core::ffi::{c_void, CStr};
use core::sync::atomic::{AtomicUsize, Ordering};

use crate::c::*;
use crate::dash::{self, Dash, Item, Kind, MAX};
use crate::lean::{self, Picture};
use crate::lv::*;
use crate::frame::{is_tall, EDGE};
use crate::text::Text;
use crate::parts::{self, Look};
use crate::{banner, bits, cards, game, games, juke, news, music, store, toys, widgets};

pub const GAP: i32 = 12;
const TOP: i32 = 14;
const RIGHT: i32 = 14;
/// Between two widgets, and how high a cell of the board is with that.
const SEAM: i32 = 14;
const CELL_H: i32 = 73;
/// The dock at the side: left and wide.
const DOCK: (i32, i32) = (12, 86);
/// Where the one large widget stands, and the board beside it, or under both on a glass that stands.
struct Plan {
    /// Left, top, wide, high.
    stage: (i32, i32, i32, i32),
    /// Left, top, wide.
    board: (i32, i32, i32),
    /// How wide a cell of the board is.
    cell: i32,
    /// How far down the board its cells begin: under the large one where that lies on it.
    down: i32,
}
fn plan() -> Plan {
    let page = stage();
    if is_tall() {
        let wide = page.page_w - 2 * TOP;
        const STAGE_H: i32 = 424;
        Plan { stage: (TOP, TOP, wide, STAGE_H), board: (TOP, 0, wide), cell: (wide + SEAM) / dash::COLS as i32, down: STAGE_H + TOP }
    } else {
        Plan { stage: (112, TOP, 442, page.page_h - 2 * TOP), board: (568, 0, 442), cell: 114, down: 0 }
    }
}
/// The board has room beside it, for the keys at the corners of its widgets.
const MARGIN: i32 = 8;
/// The bar one asks at, and the ground it lies on.
const ASK_H: i32 = 56;
const ASK_ROOM: i32 = 78;
const SHELF_H: i32 = 96;
/// At the foot of the frame round the board while it is arranged: what can be done.
const KEYS_H: i32 = 84;

/// Where a widget is on the board: left, top, wide, high.
fn place_of(it: &Item) -> (i32, i32, i32, i32) {
    let (x, y, w, h) = (it.x as i32, it.y as i32, it.w as i32, it.h as i32);
    let Plan { cell, down, .. } = plan();
    (MARGIN + x * cell, down + TOP + y * CELL_H, w * cell - SEAM, h * CELL_H - SEAM)
}
/// The nearest number of cells in so many pixels.
fn cells(px: i32, cell: i32) -> i32 {
    (px + cell / 2).div_euclid(cell)
}
/// The part of the glass on which the board is seen: from which row to which.
pub fn view() -> (i32, i32) {
    let h = stage().page_h;
    (plan().board.1, if is_editing() { h / 2 + (h / 2 - KEYS_H - TOP) * SCALE_ONE as i32 / LEANT } else if can_ask() { h - ASK_ROOM } else { h })
}
/// Is there an assistant to ask? The hub has it, so a device that belongs to one can.
pub fn can_ask() -> bool {
    !matches!(unsafe { foil_hub_state() }, FOIL_HUB_NONE | FOIL_HUB_WAITING | FOIL_HUB_DENIED)
}
const KEY: i32 = 28;
/// The corner a widget is drawn larger and smaller by.
const GRIP: i32 = 34;

/// What an A_DASH press asks for; what it is about is added in steps of STEP.
#[derive(Clone, Copy)]
pub enum Do { Done, Tray, Reset, Open, Drop, Poke, Add, Page, StorePage, StoreSystem, StoreOrder, StoreSearch, Music, Row, Story, Tick, Front, Still, Arrange, Grid, Leaf, Bring, Sleep, Face, Ask, Stage, Nod }
const STEP: i32 = 32;
impl Do {
    pub const fn action(self, about: i32) -> Action {
        act(A_DASH, self as i32 + about * STEP)
    }
}

#[derive(Clone, Copy, PartialEq)]
enum Mode { Still, Editing, Tray }

/// A widget on the glass, and what it was drawn from.
#[derive(Clone, Copy)]
struct Shown {
    obj: Obj,
    grip: Obj,
    stamp: u32,
    size: (i32, i32),
}
const NOT_SHOWN: Shown = Shown { obj: Obj::NONE, grip: Obj::NONE, stamp: 0, size: (0, 0) };

static DASH: Kept<Dash> = Kept::new(Dash::EMPTY);
static MODE: Kept<Mode> = Kept::new(Mode::Still);
static FULL: Kept<bool> = Kept::new(false);
/// What is in the hand while arranging, and how all of them stood when it was taken up.
#[derive(Clone, Copy)]
struct Hand {
    i: usize,
    was: Dash,
    is_grip: bool,
}
static HAND: Kept<Option<Hand>> = Kept::new(None);
static SHOWN: Kept<[Shown; MAX]> = Kept::new([NOT_SHOWN; MAX]);
/// The one on the stage, the board itself, and how far that is pushed up.
static ON_STAGE: Kept<Shown> = Kept::new(NOT_SHOWN);
static BOARD_AT: Kept<Obj> = Kept::new(Obj::NONE);
static PUSHED: Kept<i32> = Kept::new(0);
static COULD_ASK: Kept<bool> = Kept::new(false);
/// Which corner of the widget that is being drawn has the key to the stage.
static KEYED: Kept<bool> = Kept::new(false);
/// What stands at the right of its head makes way by so much.
pub fn key_at_right() -> i32 {
    if KEYED.get() { 34 } else { 0 }
}

pub fn is_editing() -> bool {
    MODE.get() != Mode::Still
}
/// While arranging, the board and the stage lie a little deeper: they draw together as one, in SCALE_ONEths.
const LEANT: i32 = SCALE_ONE as i32 * 86 / 100;
const LEAN_MS: f32 = 300.0;
/// How large they are drawn now, and from where and since when they are on their way.
#[derive(Clone, Copy)]
struct Lean {
    at: i32,
    from: i32,
    to: i32,
    since: u32,
}
const UPRIGHT: Lean = Lean { at: SCALE_ONE as i32, from: SCALE_ONE as i32, to: SCALE_ONE as i32, since: 0 };
static LEAN: Kept<Lean> = Kept::new(UPRIGHT);
/// What the finger went that was too little for a pixel of the board.
static REST: Kept<(i32, i32)> = Kept::new((0, 0));

fn is_leaning() -> bool {
    LEAN.get().at != SCALE_ONE as i32
}
/// How far along it is so many ms after it set off: a little past the end, and back.
fn along(ms: u32) -> f32 {
    let t = (ms as f32 / LEAN_MS).min(1.0) - 1.0;
    1.0 + t * t * (2.4 * t + 1.4)
}

/// The stage and the board draw together each about its own middle, so that both keep their place.
/// Left and wide of what a sweep takes along, and the middle: of the stage, and of the board.
fn areas() -> [Option<(i32, i32, i32)>; 2] {
    let (plan, across) = (plan(), screen_size().0);
    if is_tall() {
        return [None, Some((0, across, plan.board.0 + plan.board.2 / 2))];
    }
    let edge = (plan.stage.0 + plan.stage.2 + plan.board.0) / 2;
    let left = plan.stage.0 - MARGIN;
    [Some((left, edge - left, plan.stage.0 + plan.stage.2 / 2)), Some((edge, across - edge, plan.board.0 + plan.board.2 / 2))]
}

/// One picture of the sweep: both cores take its rows by turns.
struct Sweep<'a> {
    picture: Picture<'a>,
    scale: i32,
    to: *mut u16,
    across: usize,
    next: AtomicUsize,
}
extern "C" fn sweep_rows(sweep: *mut c_void) {
    const ROWS: usize = 24;
    let s = unsafe { &*sweep.cast::<Sweep>() };
    loop {
        let from = s.next.fetch_add(ROWS, Ordering::Relaxed);
        if from >= s.picture.h {
            return;
        }
        for y in from..(from + ROWS).min(s.picture.h) {
            // No two cores ever have the same row.
            s.picture.row(y, s.scale, unsafe { core::slice::from_raw_parts_mut(s.to.add(y * s.across), s.picture.w) });
        }
    }
}
/// What is on the glass beside the dock comes to another size there. False where the glass cannot be written.
fn sweep(to: i32) -> bool {
    let (across, h) = (screen_size().0, stage().page_h);
    let px = unsafe { foil_big_alloc(2 * (across * h) as usize) }.cast::<u16>();
    if px.is_null() {
        return false;
    }
    let (began, mut is_shown) = (unsafe { lv_tick_get() }, false);
    loop {
        // The glass stands on its head: its last pixel comes first, and so is the picture taken.
        let glass = unsafe { port_glass_hold(across - 1, h - 1) };
        if glass.is_null() {
            break;
        }
        let gone = unsafe { lv_tick_get() }.wrapping_sub(began);
        let scale = lean::ONE + ((to - lean::ONE) as f32 * along(gone)) as i32;
        let mut taken = 0;
        for (left, wide, middle) in areas().into_iter().flatten() {
            let (w, all) = (wide as usize, (wide * h) as usize);
            let (from, on_glass) = unsafe { (px.add(taken), glass.add((across - left - wide) as usize)) };
            taken += all;
            if !is_shown {
                for y in 0..h as usize {
                    unsafe { core::ptr::copy_nonoverlapping(on_glass.add(y * across as usize), from.add(y * w), w) };
                }
            }
            let picture = Picture {
                px: unsafe { core::slice::from_raw_parts(from, all) },
                w,
                h: h as usize,
                middle: (left + wide - 1 - middle, h - 1 - h / 2),
                paper: paint::vinyl::plain(theme().paper),
            };
            let work = Sweep { picture, scale, to: on_glass, across: across as usize, next: AtomicUsize::new(0) };
            unsafe { port_both(Some(sweep_rows), (&raw const work).cast_mut().cast()) };
        }
        is_shown = true;
        unsafe { port_glass_free(0, h) };
        if gone >= LEAN_MS as u32 {
            break;
        }
    }
    unsafe { foil_big_free(px.cast()) };
    is_shown
}
/// The arranging begins or ends.
fn set_mode(to: Mode) {
    let was = is_editing();
    MODE.set(to);
    if was == is_editing() {
        return;
    }
    let (one, size) = (SCALE_ONE as i32, if was { SCALE_ONE as i32 } else { LEANT });
    // With no board to see it is of that size when it comes.
    if BOARD_AT.get().is_none() || sweep(if was { one * one / LEANT } else { LEANT }) {
        LEAN.set(Lean { at: size, from: size, to: size, since: 0 });
        lean_all();
    }
}
/// Where the glass cannot be written LVGL draws it on the way too: a PC is quick enough.
fn lean() {
    let (mut l, now) = (LEAN.get(), unsafe { lv_tick_get() });
    let to = if is_editing() { LEANT } else { SCALE_ONE as i32 };
    if l.to != to {
        l = Lean { from: l.at, to, since: now, ..l };
    } else if l.at == l.to {
        return;
    }
    let gone = now.wrapping_sub(l.since);
    l.at = l.from + ((l.to - l.from) as f32 * along(gone)) as i32;
    if gone >= LEAN_MS as u32 {
        l.at = l.to;
    }
    LEAN.set(l);
    lean_all();
}
fn lean_all() {
    let (at, plan, y) = (LEAN.get().at, plan(), stage().page_h / 2);
    let board = (BOARD_AT.get(), plan.board.0 - MARGIN, plan.board.1);
    let big = if is_tall() { Obj::NONE } else { ON_STAGE.get().obj };
    let middles = areas().map(|a| a.map_or(0, |a| a.2));
    for ((o, left, top), x) in [(big, plan.stage.0, plan.stage.1), board].into_iter().zip(middles) {
        if !o.is_none() {
            unsafe {
                lv_obj_set_style_transform_pivot_x(o.0, x - left, 0);
                lv_obj_set_style_transform_pivot_y(o.0, y - top, 0);
                lv_obj_set_style_transform_scale_x(o.0, at, 0);
                lv_obj_set_style_transform_scale_y(o.0, at, 0);
            }
        }
    }
}
pub fn is_full() -> bool {
    FULL.get()
}
/// The screen is about to change: nothing on it may be touched any more.
pub fn forget() {
    if !BOARD_AT.get().is_none() {
        PUSHED.set(unsafe { lv_obj_get_scroll_y(BOARD_AT.get().0) });
    }
    BOARD_AT.set(Obj::NONE);
    ON_STAGE.set(NOT_SHOWN);
    (DIM.set(Obj::NONE), GHOST.set(Obj::NONE));
    SHOWN.set([NOT_SHOWN; MAX]);
    HAND.set(None);
    banner::forget();
    toys::forget();
    cards::forget();
}
/// What a widget lies on.
pub fn ground() -> u32 {
    GROUND.get()
}
static GROUND: Kept<u32> = Kept::new(0);

fn path() -> Text<200> {
    Text::new().add(unsafe { CStr::from_ptr(ui_home_dir()) }.to_bytes()).add(b"/config/dash.conf")
}

fn keep(d: Dash) {
    DASH.set(d);
    let (text, n) = d.write();
    unsafe { foil_write_file(path().as_ptr(), text.as_ptr().cast(), n) };
}

#[no_mangle]
extern "C" fn ui_tab_start() {
    read();
}

/// What was kept, or the first arrangement when there is nothing.
fn read() {
    let mut n = 0;
    let text = unsafe { foil_read_file(path().as_ptr(), 2 * dash::TEXT_MAX, &mut n) };
    if text.is_null() {
        return DASH.set(Dash::first());
    }
    DASH.set(Dash::read(unsafe { core::slice::from_raw_parts(text, n) }).unwrap_or(Dash::first()));
    unsafe { foil_big_free(text.cast()) };
}

unsafe extern "C" fn hold(_: *mut c_void) {
    if is_editing() || cards::was_leafed() {
        return;
    }
    // The page is drawn anew once the finger is gone; until then the sound and lean() tell that it was heard.
    foil_chime(CHIME_LIFT);
    // The finger that opened this must not also press what is under it.
    lv_indev_wait_release(lv_indev_active());
    set_mode(Mode::Editing);
    FULL.set(false);
    again();
}
/// A finger held here starts the arranging.
pub fn holds(o: Obj) {
    o.on(LV_EVENT_LONG_PRESSED, hold, 0);
}

/// Where the finger came down on one that is played with, and when.
static CAME: Kept<(i32, i32, u32)> = Kept::new((0, 0, 0));
const STILL_MS: u32 = 700;
/// On what is played with a finger that moves plays; one that rests on its place means the arranging here too.
pub fn holds_still(o: Obj) {
    for code in [LV_EVENT_PRESSED, LV_EVENT_LONG_PRESSED_REPEAT] {
        o.on(code, rest, 0);
    }
}
unsafe extern "C" fn rest(e: *mut c_void) {
    let mut at = lv_point_t { x: 0, y: 0 };
    lv_indev_get_point(lv_indev_active(), &mut at);
    if lv_event_get_code(e) == LV_EVENT_PRESSED {
        return CAME.set((at.x, at.y, lv_tick_get()));
    }
    let (x, y, since) = CAME.get();
    if (at.x - x).abs() + (at.y - y).abs() > 16 {
        CAME.set((-1000, -1000, since)); // it has moved: it plays until it is lifted
    } else if lv_tick_get().wrapping_sub(since) >= STILL_MS {
        bits::unslide();
        hold(e);
    }
}

/// One is taken up: it lies on the others, and they make way for it while it moves.
fn take(i: usize, is_grip: bool) {
    unsafe { foil_chime(CHIME_LIFT) };
    REST.set((0, 0));
    HAND.set(Some(Hand { i, was: DASH.get(), is_grip }));
    if let Some(at) = SHOWN.get().get(i) {
        unsafe {
            lv_obj_move_to_index(at.obj.0, -1);
            lv_obj_move_to_index(at.grip.0, -1);
        }
    }
}
/// It is put down: it goes to its place, and the others close up from below.
fn put_down() {
    let Some(hand) = HAND.replace(None) else { return };
    if withdraw() {
        let mut d = hand.was;
        let is_taken = d.to_stage(hand.i);
        unsafe { foil_chime(if is_taken { CHIME_ADD } else { CHIME_DROP }) };
        keep(d);
        return again();
    }
    unsafe { foil_chime(CHIME_DROP) };
    if hand.is_grip {
        // It was drawn out to where the finger was, which need not be the size it has now.
        let mut shown = SHOWN.get();
        shown[hand.i].size = (0, 0);
        SHOWN.set(shown);
    }
    let mut d = DASH.get();
    d.rise();
    keep(d);
    redraw_changed(None);
}
/// Those whose size is another now are drawn anew; the others only glide (see glide()).
fn redraw_changed(held: Option<usize>) {
    let (d, mut shown) = (DASH.get(), SHOWN.get());
    for (i, (it, at)) in d.items().iter().zip(&mut shown).enumerate() {
        let (x, y, w, h) = place_of(it);
        if Some(i) == held || at.obj.is_none() || at.size == (w, h) {
            continue;
        }
        unsafe {
            lv_obj_delete(at.obj.0);
            lv_obj_delete(at.grip.0);
        }
        toys::drop(it.kind);
        *at = draw_widget(i, it);
        at.obj.pos(x, y);
        at.grip.pos(x + w - GRIP, y + h - GRIP);
    }
    SHOWN.set(shown);
    if let Some(at) = held.and_then(|i| shown.get(i)) {
        unsafe {
            lv_obj_move_to_index(at.obj.0, -1);
            lv_obj_move_to_index(at.grip.0, -1);
        }
    }
}
/// The others go to where they belong, a part of the way every time, and every grip stays at its corner.
fn glide() {
    let hand = HAND.get();
    for (i, (it, at)) in DASH.get().items().iter().zip(&SHOWN.get()).enumerate() {
        if at.obj.is_none() || hand.is_some_and(|h| h.i == i) {
            continue;
        }
        let (x, y) = unsafe { (lv_obj_get_x_aligned(at.obj.0), lv_obj_get_y_aligned(at.obj.0)) };
        let (to_x, to_y, w, h) = place_of(it);
        if (x, y) != (to_x, to_y) {
            let nearer = |a: i32, b: i32| if (b - a).abs() < 4 { b } else { a + (b - a) * 3 / 10 };
            let (x, y) = (nearer(x, to_x), nearer(y, to_y));
            at.obj.pos(x, y);
            at.grip.pos(x + w - GRIP, y + h - GRIP);
        }
    }
}

unsafe extern "C" fn drag(e: *mut c_void) {
    let i = lv_event_get_user_data(e) as usize;
    let is_grip = lv_event_get_target(e) == SHOWN.get().get(i).map_or(core::ptr::null_mut(), |at| at.grip.0);
    match lv_event_get_code(e) {
        LV_EVENT_PRESSED => take(i, is_grip),
        LV_EVENT_PRESSING => carry(),
        _ => put_down(),
    }
}
/// Near the top or the foot of what is seen the board is pushed along. By how much it went.
fn push_along() -> i32 {
    let (board, mut at) = (BOARD_AT.get(), lv_point_t { x: 0, y: 0 });
    let middle = stage().page_h / 2;
    let on_glass = |y: i32| middle + (y - middle) * LEANT / SCALE_ONE as i32;
    let (top, foot) = (on_glass(view().0), on_glass(view().1));
    unsafe {
        lv_indev_get_point(lv_indev_active(), &mut at);
        let was = lv_obj_get_scroll_y(board.0);
        let by = if at.y < top + 50 { -9 } else if at.y > foot - 50 { 9 } else { 0 };
        let most = was + lv_obj_get_scroll_bottom(board.0).max(0);
        let to = (was + by).clamp(0, most.max(was));
        if to != was {
            lv_obj_scroll_to_y(board.0, to, false);
        }
        to - was
    }
}
/// The one in the hand follows the finger, by its middle or by its corner.
fn carry() {
    let Some(hand) = HAND.get() else { return };
    let Some(at) = SHOWN.get().get(hand.i).copied() else { return };
    let mut by = lv_point_t { x: 0, y: 0 };
    let mut finger = by;
    unsafe {
        lv_indev_get_vect(lv_indev_active(), &mut by);
        lv_indev_get_point(lv_indev_active(), &mut finger);
    }
    let is_over = !hand.is_grip && is_over_stage(finger);
    if is_over {
        offer(hand.i, finger);
    } else {
        withdraw();
    }
    // The board is drawn smaller than it is, so the finger goes further on it than on the glass.
    let (one, at_now, rest) = (SCALE_ONE as i32, LEAN.get().at, REST.get());
    let far = (by.x * one + rest.0, by.y * one + rest.1);
    (by.x, by.y) = (far.0 / at_now, far.1 / at_now);
    REST.set((far.0 % at_now, far.1 % at_now));
    if !is_over {
        by.y += push_along();
    }
    if by.x == 0 && by.y == 0 {
        return;
    }
    let place = |o: Obj| unsafe { (lv_obj_get_x_aligned(o.0), lv_obj_get_y_aligned(o.0)) };
    let (gx, gy) = place(at.grip);
    let (gx, gy) = (gx + by.x, gy + by.y);
    let mut next = hand.was;
    if hand.is_grip {
        let (x, y) = place(at.obj);
        let (w, h) = ((gx + GRIP - x).max(60), (gy + GRIP - y).max(50));
        unsafe { lv_obj_set_size(at.obj.0, w, h) };
        at.grip.pos(x + w - GRIP, y + h - GRIP);
        next.resize(hand.i, cells(w + SEAM, plan().cell), cells(h + SEAM, CELL_H));
    } else {
        let (x, y) = place(at.obj);
        at.obj.pos(x + by.x, y + by.y);
        at.grip.pos(gx, gy);
        next.shift(hand.i, cells(x + by.x - MARGIN, plan().cell), cells(y + by.y - TOP - plan().down, CELL_H));
    }
    if is_over {
        next = hand.was; // nobody makes way for what leaves
    }
    if next != DASH.get() {
        DASH.set(next);
        redraw_changed(Some(hand.i));
    }
}

fn corner_key(b: Obj, corner: lv_align_t, icon: Fixed, color: u32, ink: u32, action: Action) {
    let x = if corner == LV_ALIGN_TOP_LEFT { 5 } else { -5 };
    let y = if corner == LV_ALIGN_BOTTOM_RIGHT { -5 } else { 5 };
    let k = b.plate(0, 0, KEY, KEY, color, PILL).align(corner, x, y);
    unsafe { lv_obj_set_ext_click_area(k.0, 10) };
    k.press(shade(color, 80), action);
    k.icon(icon, ink).scale(SCALE_ONE * 9 / 16).center();
}

/// The key that gives a widget the stage.
fn stage_key(b: Obj, kind: Kind, i: usize) {
    let t = theme();
    let (corner, x) = if kind == Kind::Music { (LV_ALIGN_TOP_LEFT, 8) } else { (LV_ALIGN_TOP_RIGHT, -8) };
    let k = b.plate(0, 0, 32, 32, t.line, PILL).align(corner, x, 8);
    unsafe { lv_obj_set_ext_click_area(k.0, 18) };
    k.press(t.quiet, Do::Stage.action(i as i32));
    k.icon(fixed!(foil_icon_large), t.ink).center();
}

/// `i` is its place among the others.
fn draw_widget(i: usize, it: &Item) -> Shown {
    let (x, y, w, h) = place_of(it);
    let (b, stamp) = fill_widget(BOARD_AT.get(), it.kind, (x, y, w, h), Some(i));
    if !is_editing() {
        return Shown { obj: b, stamp, size: (w, h), ..NOT_SHOWN };
    }
    b.flag(LV_OBJ_FLAG_CLICKABLE).unflag(LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_SCROLL_CHAIN).outline(accent(), 3);
    for code in [LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST] {
        b.on(code, drag, i);
    }
    corner_key(b, LV_ALIGN_TOP_LEFT, fixed!(foil_icon_stop), INK, WHITE, Do::Drop.action(i as i32));
    Shown { obj: b, grip: draw_grip(i, (x + w - GRIP, y + h - GRIP)), stamp, size: (w, h) }
}
/// What lies over the stage while arranging, and the small card that goes with a finger over it: the widget itself
/// ends with the board.
static DIM: Kept<Obj> = Kept::new(Obj::NONE);
static GHOST: Kept<Obj> = Kept::new(Obj::NONE);
const GHOST_SIZE: (i32, i32) = (230, 72);

/// Is the finger over the stage?
fn is_over_stage(at: lv_point_t) -> bool {
    if DIM.get().is_none() {
        return false;
    }
    let mut a = lv_area_t { x1: 0, y1: 0, x2: 0, y2: 0 };
    unsafe { lv_obj_get_coords(DIM.get().0, &mut a) };
    let (x, y) = (areas()[is_tall() as usize].map_or(0, |a| a.2), stage().page_h / 2);
    // Back from where it is seen to where LVGL has it.
    let (px, py) = (x + (at.x - x) * SCALE_ONE as i32 / LEANT, y + (at.y - y) * SCALE_ONE as i32 / LEANT);
    (a.x1..=a.x2).contains(&px) && (a.y1..=a.y2).contains(&py)
}
/// The stage shows that it would take what is in the hand, and what that is goes along under the finger.
fn offer(i: usize, at: lv_point_t) {
    if GHOST.get().is_none() {
        let Some(&it) = DASH.get().items().get(i) else { return };
        let (image, name) = widgets::face(it.kind);
        let g = Obj::root().plate(0, 0, GHOST_SIZE.0, GHOST_SIZE.1, theme().card, CARD).outline(accent(), 3);
        g.unflag(LV_OBJ_FLAG_CLICKABLE);
        g.icon_small(image, accent(), 40, 0);
        let line = g.line(name.as_ptr(), bold(20), theme().ink, 0, 0, GHOST_SIZE.0 - 84).align(LV_ALIGN_LEFT_MID, 68, 0);
        if widgets::is_makers_name(it.kind, name) {
            line.words(name.as_ptr());
        }
        if is_tall() {
            g.flag(LV_OBJ_FLAG_HIDDEN); // there the stage lies on the board, and the widget itself is seen
        }
        GHOST.set(g);
        DIM.get().opacity(20).outline(accent(), 5);
        unsafe { foil_chime(CHIME_TAP) };
    }
    GHOST.get().pos(at.x - GHOST_SIZE.0 / 2, at.y - GHOST_SIZE.1 / 2);
}
/// The finger went away again. True when it was there.
fn withdraw() -> bool {
    let ghost = GHOST.replace(Obj::NONE);
    if ghost.is_none() {
        return false;
    }
    unsafe { lv_obj_delete(ghost.0) };
    if !DIM.get().is_none() {
        DIM.get().opacity(105).outline(accent(), 0);
    }
    true
}

/// The one that has the stage.
pub fn draw_stage() {
    let kind = DASH.get().stage;
    let at = plan().stage;
    let (b, stamp) = if is_tall() {
        fill_widget(BOARD_AT.get(), kind, (MARGIN, at.1, at.2, at.3), None)
    } else {
        fill_widget(Obj::root(), kind, at, None)
    };
    if is_editing() {
        // It is not arranged here, so it steps back.
        let dim = b.plate(0, 0, at.2, at.3, 0, CARD).opacity(105).unflag(LV_OBJ_FLAG_CLICKABLE);
        let sign = dim.plate(0, 0, 330, 60, theme().line, 18).align(LV_ALIGN_BOTTOM_MID, 0, -26).unflag(LV_OBJ_FLAG_CLICKABLE);
        let row = sign.row(12);
        row.icon(fixed!(foil_icon_large), accent());
        row.text(c"Drop one here to make it large", plain(), theme().ink);
        unsafe {
            lv_obj_update_layout(row.0);
            lv_obj_set_width(sign.0, lv_obj_get_width(row.0) + 44);
        }
        row.center();
        DIM.set(dim);
    }
    ON_STAGE.set(Shown { obj: b, stamp, size: (at.2, at.3), ..NOT_SHOWN });
}
/// A card and what is on it. `at` is its place on the board, none is the stage.
fn fill_widget(on: Obj, kind: Kind, (x, y, w, h): (i32, i32, i32, i32), at: Option<usize>) -> (Obj, u32) {
    GROUND.set(theme().paper);
    let b = on.plate(x, y, w, h, theme().card, CARD);
    let stamp = widgets::stamp(kind, &moment());
    let was = stage();
    if let Some(block) = widgets::block(kind) {
        // On a block of colour everything is ink, whatever the theme.
        set_stage(ui_t { T: block, ..was });
        b.ground(theme().card);
    }
    let key = at.filter(|_| kind.is_large() && !is_editing());
    KEYED.set(key.is_some() && kind != Kind::Music);
    let action = widgets::fill(b, kind, w, h);
    KEYED.set(false);
    // A clock that does not know the time is there to be told.
    let is_clock = matches!(kind, Kind::Clock | Kind::Flip | Kind::Ring | Kind::Binary | Kind::Dial);
    let action = if is_clock && !moment().set { act(A_CLOCK, 0) } else { action };
    let down = theme().line;
    if !is_editing() {
        if kind == Kind::Resume && unsafe { foil_game_count } > 0 {
            // It takes the finger itself.
        } else if toys::is_played(kind) || (kind == Kind::Weather && crate::airs::now().is_some()) {
            toys::plays(b, action);
        } else if !widgets::is_slider(kind, w, h) {
            b.press(if kind == Kind::Moni { theme().line } else { down }, action);
            holds(b);
        }
    }
    if let Some(i) = key {
        stage_key(b, kind, i);
    }
    set_stage(was);
    (b, stamp)
}

fn draw_grip(i: usize, (x, y): (i32, i32)) -> Obj {
    let g = BOARD_AT.get().plate(x, y, GRIP, GRIP, accent(), PILL).flag(LV_OBJ_FLAG_CLICKABLE);
    g.unflag(LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_SCROLL_CHAIN);
    unsafe { lv_obj_set_ext_click_area(g.0, 12) };
    // Three dots along the corner, as on a window one can draw larger.
    for (x, y) in [(20, 9), (15, 15), (9, 20)] {
        g.plate(x, y, 4, 4, INK, PILL);
    }
    for code in [LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST] {
        g.on(code, drag, i);
    }
    g
}

/// Every widget that is not there, to be picked.
fn draw_tray(d: &Dash) {
    const H: i32 = 72;
    let across = if is_tall() { 3 } else { 4 };
    let (t, page, left) = (theme(), stage(), plan().stage.0);
    let wide = page.page_w - RIGHT - left;
    let w = (wide - 48 - (across - 1) * GAP) / across;
    let tray = Obj::root().plate(left, TOP, wide, page.page_h - SHELF_H - 3 * TOP, t.card, CARD);
    // More than fit at once: it is pushed up and down.
    tray.flag(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    unsafe {
        lv_obj_set_scroll_dir(tray.0, LV_DIR_VER);
        lv_obj_set_scrollbar_mode(tray.0, LV_SCROLLBAR_MODE_OFF);
    }
    // Those that somebody put here come first: they are few, and what one looks for after fetching them.
    let (own, others): (&[Kind], &[Kind]) = (&dash::FOILS, &dash::KINDS[..dash::KINDS.len() - dash::FOILS.len()]);
    let rest = others.iter().filter(|k| !dash::SHOWY.contains(k));
    // Of those that nothing was picked for yet one is enough.
    let mut has_spare = false;
    let mut is_offered = |k: Kind| !d.has(k) && widgets::is_here(k) && (!crate::own::is_unset(k) || !core::mem::replace(&mut has_spare, true));
    for (n, kind) in (0..).zip(own.iter().chain(&dash::SHOWY).chain(rest).copied().filter(|&k| is_offered(k))) {
        let (image, name) = widgets::face(kind);
        let b = tray.plate(24 + n % across * (w + GAP), 20 + n / across * (H + 10), w, H, t.line, 22);
        b.press(t.paper, Do::Add.action(kind as i32));
        b.icon_small(image, t.ink, 34, 0);
        let line = b.line(name.as_ptr(), plain(), t.ink, 0, 0, w - 72).align(LV_ALIGN_LEFT_MID, 60, 0);
        if widgets::is_makers_name(kind, name) {
            line.words(name.as_ptr()); // past the dictionary
        }
    }
}

/// The frame round what can be arranged, with the keys at its foot, and over it what this is and how it is done.
fn draw_frame() {
    const ROOM: i32 = 18;
    let (t, page, plan) = (theme(), stage(), plan());
    let wide = (plan.board.2 * LEANT / SCALE_ONE as i32) + 2 * ROOM;
    let middle = plan.board.0 + plan.board.2 / 2;
    let top = page.page_h / 2 - page.page_h / 2 * LEANT / SCALE_ONE as i32 - 4;
    let tall = page.page_h - TOP - top;
    let frame = Obj::root().plate(middle - wide / 2, top, wide, tall, t.card, CARD + 6).opacity(0).outline(t.line, 2);
    let keys = frame.row(10);
    let key = |icon, words, look, action| parts::pill(keys, Some(icon), words, look, action);
    parts::round(keys, fixed!(foil_icon_again), Some(Do::Reset.action(0)));
    key(fixed!(foil_icon_plus), c"Add widget", Look::Raised, Do::Tray.action(0));
    key(fixed!(foil_icon_check), c"Done", Look::Main, Do::Done.action(0));
    keys.align(LV_ALIGN_BOTTOM_MID, 0, -(KEYS_H - 44) / 2);
    let row = Obj::root().row(12);
    row.text(c"Edit widgets", bold(22), accent());
    row.text(c"Drag to move, pull the corner to resize", plain(), t.quiet);
    unsafe {
        lv_obj_update_layout(row.0);
        let (w, h) = (lv_obj_get_width(row.0), lv_obj_get_height(row.0));
        // Between the dock, where that is at the side, and the edge.
        let left = if is_tall() { 0 } else { plan.stage.0 };
        row.pos((left + page.page_w - w) / 2, (top - h) / 2);
    }
}

/// The places there are, faintly, down to the foot of what is seen and one row past the last widget.
fn draw_places(d: &Dash) {
    let Plan { cell, down, .. } = plan();
    let rows = (d.tall() as i32 + 1).max((view().1 - down - TOP) / CELL_H);
    for i in 0..rows * dash::COLS as i32 {
        let (x, y) = (i % dash::COLS as i32, i / dash::COLS as i32);
        let place = BOARD_AT.get().plate(MARGIN + x * cell, down + TOP + y * CELL_H, cell - SEAM, CELL_H - SEAM, theme().card, 16);
        place.opacity(0).outline(theme().line, 1).unflag(LV_OBJ_FLAG_CLICKABLE);
    }
}

/// Under the grid while arranging: what can be done.
fn draw_shelf() {
    let (t, page) = (theme(), stage());
    let is_tray = MODE.get() == Mode::Tray;
    // Beside the stage, or under the tray, which takes its place.
    let plan = plan();
    let (x, w) = if is_tray { (plan.stage.0, page.page_w - RIGHT - plan.stage.0) } else { (plan.board.0, plan.board.2) };
    let is_worded = is_tray && !is_tall();
    let b = Obj::root().plate(x, page.page_h - SHELF_H - TOP, w, SHELF_H, t.card, CARD);
    let (head, words, color) = if is_full() {
        (c"No room left", c"Remove or shrink one first", ALERT)
    } else {
        (c"Add widget", c"Tap one to place it", t.quiet)
    };
    // Beside the stage there is room for the keys alone.
    if is_worded {
        b.text(head, bold(22), t.ink).align(LV_ALIGN_LEFT_MID, 26, -15);
        b.text(words, plain(), color).align(LV_ALIGN_LEFT_MID, 26, 15);
    }
    let keys = b.row(8);
    let plain_key = |icon, words, action| parts::pill(keys, Some(icon), words, Look::Raised, action);
    plain_key(fixed!(foil_icon_again), c"Reset", Do::Reset.action(0));
    if is_tray {
        plain_key(fixed!(foil_icon_back), c"Back", Do::Tray.action(0));
    } else {
        plain_key(fixed!(foil_icon_plus), c"Add widget", Do::Tray.action(0));
    }
    parts::pill(keys, Some(fixed!(foil_icon_check)), c"Done", Look::Main, Do::Done.action(0));
    if is_worded { keys.align(LV_ALIGN_RIGHT_MID, -20, 0) } else { keys.center() };
}

/// Which place was lit last, so that the light sets off from there.
static LIT: Kept<Option<usize>> = Kept::new(None);

/// The places of the round device's menu in the same pictures, and the media. It is the same on every screen:
/// down the left side, or along the foot of a glass that stands.
pub fn draw_dock(lit: Option<usize>) {
    const GLIDE_MS: i32 = 220;
    /// Well inside the dock: the light is not a second dock.
    const INSET: i32 = 10;
    let (t, page, tall) = (theme(), stage(), is_tall());
    let count = crate::frame::DOCK.len() as i32;
    let (wide, high) = if tall { (page.page_w - 2 * DOCK.0, 84) } else { (DOCK.1, page.page_h - 2 * TOP) };
    let at = if tall { (DOCK.0, page.page_h + 2) } else { (DOCK.0 - page.page_x, TOP) };
    let dock = Obj::root().plate(at.0, at.1, wide, high, t.card, 20).flag(LV_OBJ_FLAG_CLICKABLE);
    let step = if tall { (wide - 12) / count } else { 79 };
    let place = |i: usize| if tall { (6 + i as i32 * step, 8) } else { (INSET, 12 + i as i32 * step) };
    let size = if tall { (step - 4, high - 16) } else { (wide - 2 * INSET, step - 9) };
    let was = LIT.replace(lit);
    if let Some(i) = lit {
        let (x, y) = place(i);
        let tile = dock.plate(x + if tall { 2 } else { 0 }, y, size.0, size.1, accent(), 16);
        if let Some(from) = was.filter(|&from| from != i && !unsafe { ui_frozen() }) {
            unsafe {
                if tall { ui_slide_x(tile.0, place(from).0 + 2, x + 2, GLIDE_MS) } else { ui_slide(tile.0, place(from).1, y, GLIDE_MS) };
            }
        }
    }
    for (i, row) in crate::frame::DOCK.iter().enumerate() {
        // Clear, so that the light is seen gliding under them.
        let (x, y) = place(i);
        let (x, w, h) = if tall { (x, step, size.1) } else { (4, wide - 8, step - 8) };
        let k = dock.plate(x, y, w, h, t.line, 14).opacity(0);
        // The lit one leads a step up from what lies further in; at home it ends the arranging.
        let to = match lit {
            Some(0) if i == 0 => Do::Done.action(0),
            Some(on) if on == i && !unsafe { ui_at_place() } => act(A_UP, 0),
            _ => row.to,
        };
        k.press(t.line, to);
        unsafe { ui_sinks(k.0) };
        let image = k.icon_duo_small(row.image, 28, w / 2, -11);
        if lit == Some(i) {
            image.tint(INK, INK);
        }
        k.text(row.name, bold(15), if lit == Some(i) { INK } else { t.ink }).align(LV_ALIGN_BOTTOM_MID, 0, -9);
    }
}

/// What a conversation stands on: its name, and at the foot the line one writes in.
#[no_mangle]
extern "C" fn ui_tab_talk(has_bar: bool, is_busy: bool, write: Action, speak: Action) {
    /// From the edge of the card to the bar.
    const IN: i32 = 12;
    let page = stage();
    set_stage(ui_t { stage: BASE, x: 0, y: 0, ..page }); // in pixels, as the home is
    parts::page(c"Talk", None);
    let t = theme();
    if has_bar {
        let (x, y, wide) = (EDGE + IN, page.page_h - TOP - IN - ASK_H, page.page_w - 2 * (EDGE + IN));
        let bar = Obj::root().plate(x, y, wide - ASK_H - 10, ASK_H, t.card, 16).outline(t.line, 1);
        bar.text(c"Ask anything", plain(), t.quiet).align(LV_ALIGN_LEFT_MID, 20, 0);
        let mic = Obj::root().plate(x + wide - ASK_H, y, ASK_H, ASK_H, if is_busy { t.line } else { accent() }, 16);
        mic.icon(fixed!(foil_icon_mic), if is_busy { t.quiet } else { INK }).center();
        if !is_busy {
            bar.press(t.line, write);
            mic.press(accent_down(), speak);
        }
    }
    set_stage(ui_t { T: stage().T, ..page });
}

/// The bar one asks at. It lies on the board, on a ground of its own.
fn draw_ask() {
    let (t, page) = (theme(), stage());
    let (y, (left, _, wide)) = (page.page_h - TOP - ASK_H, plan().board);
    let ground = Obj::root().plate(left - MARGIN, page.page_h - ASK_ROOM, page.page_w - left + MARGIN, ASK_ROOM, t.paper, 0);
    ground.flag(LV_OBJ_FLAG_CLICKABLE);
    let bar = Obj::root().plate(left, y, wide, ASK_H, t.card, 16).outline(t.line, 1);
    bar.press(t.line, Do::Ask.action(0));
    bar.icon_duo_small(fixed!(foil_icon_chat), 26, 32, 0);
    bar.text(c"Ask the AI", plain(), t.quiet).align(LV_ALIGN_LEFT_MID, 60, 0);
    let key = bar.plate(0, 0, 40, 40, accent(), 11).align(LV_ALIGN_RIGHT_MID, -8, 0).unflag(LV_OBJ_FLAG_CLICKABLE);
    key.icon_small(fixed!(foil_icon_next), INK, 20, 0);
}

#[no_mangle]
extern "C" fn ui_tab_home() {
    let (d, t, page) = (DASH.get(), theme(), stage());
    // The paper itself, for a finger held where there is no widget.
    let paper = Obj::root().plate(0, 0, page.page_w, page.page_h, t.paper, 0).flag(LV_OBJ_FLAG_CLICKABLE);
    holds(paper);
    draw_dock(Some(0));
    if MODE.get() == Mode::Tray {
        draw_shelf();
        return draw_tray(&d);
    }
    if !is_tall() {
        draw_stage();
    }
    if is_editing() {
        draw_frame();
    }
    let foot = if is_editing() { view().1 } else { page.page_h };
    let (left, top, _) = plan().board;
    let board = Obj::root().plate(left - MARGIN, top, page.page_w - left + MARGIN, foot - top, t.paper, 0).opacity(0);
    board.flag(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    unsafe {
        lv_obj_set_scroll_dir(board.0, LV_DIR_VER);
        lv_obj_set_scrollbar_mode(board.0, LV_SCROLLBAR_MODE_OFF);
        lv_obj_set_style_pad_bottom(board.0, page.page_h - view().1 + if is_editing() { CELL_H } else { TOP - SEAM / 2 }, 0);
    }
    holds(board);
    BOARD_AT.set(board);
    if is_tall() {
        draw_stage();
    }
    if is_editing() {
        draw_places(&d);
    }
    if d.items().is_empty() && !is_editing() {
        let l = board.text(c"Hold the screen to place widgets", plain(), t.quiet);
        if is_tall() { l.align(LV_ALIGN_TOP_MID, 0, plan().down + 120) } else { l.center() };
    }
    let mut shown = [NOT_SHOWN; MAX];
    for (i, (it, at)) in d.items().iter().zip(&mut shown).enumerate() {
        *at = draw_widget(i, it);
    }
    SHOWN.set(shown);
    unsafe {
        lv_obj_update_layout(board.0);
        lv_obj_scroll_to_y(board.0, PUSHED.get().min(lv_obj_get_scroll_bottom(board.0)).max(0), false);
    }
    if is_leaning() {
        lean_all();
    }
    COULD_ASK.set(can_ask());
    if can_ask() && !is_editing() {
        draw_ask();
    }
    if !is_editing() {
        unsafe { ui_push_watch(board.0, view().0, view().1) };
    }
}

/// What such a press sounds like.
#[no_mangle]
extern "C" fn ui_tab_sound(n: i32) {
    static TAPS: Kept<i32> = Kept::new(0);
    let taps = TAPS.replace(TAPS.get().wrapping_add(1));
    let is = |to: Do| n % STEP == to as i32;
    unsafe {
        if is(Do::Add) || is(Do::Stage) {
            foil_chime(CHIME_ADD);
        } else if is(Do::Drop) || is(Do::Reset) {
            foil_chime(CHIME_REMOVE);
        } else if is(Do::Poke) || is(Do::Nod) {
            foil_chime_step(CHIME_POKE, taps);
        } else if is(Do::Open) || is(Do::Ask) || is(Do::Story) || is(Do::Tray) {
            foil_chime(CHIME_OPEN);
        } else if is(Do::Done) || is(Do::Tick) {
            foil_chime(CHIME_ON);
        } else {
            foil_chime_step(CHIME_TAP, taps);
        }
    }
}

#[no_mangle]
extern "C" fn ui_tab_act(n: i32) {
    let about = n / STEP;
    let at = about as usize;
    let mut d = DASH.get();
    let mut full = false;
    match n % STEP {
        x if x == Do::Done as i32 => set_mode(Mode::Still),
        x if x == Do::Tray as i32 => {
            MODE.set(if MODE.get() == Mode::Tray { Mode::Editing } else { Mode::Tray });
            return turn();
        }
        x if x == Do::Page as i32 || x == Do::StorePage as i32 || x == Do::StoreSystem as i32 || x == Do::StoreOrder as i32 => {
            match x {
                x if x == Do::Page as i32 => games::turn_to(about),
                x if x == Do::StorePage as i32 => store::turn_to(about),
                x if x == Do::StoreSystem as i32 => store::pick_system(about),
                _ => store::pick_order(about),
            }
            return turn();
        }
        x if x == Do::StoreSearch as i32 => return store::search(),
        x if x == Do::Music as i32 => return music::widget_key(about),
        x if x == Do::Row as i32 => return widgets::open_row(about),
        x if x == Do::Story as i32 => return news::open(about),
        x if x == Do::Grid as i32 => {
            games::show_all(about == 1);
            return turn();
        }
        x if x == Do::Leaf as i32 => return cards::play_leaf(),
        x if x == Do::Bring as i32 => return cards::bring(about),
        x if x == Do::Face as i32 => return widgets::turn_clock(),
        x if x == Do::Sleep as i32 => return unsafe { ui_sleep() },
        x if x == Do::Poke as i32 => return bits::poke(about),
        x if x == Do::Still as i32 => return,
        x if x == Do::Nod as i32 => return banner::nod(),
        x if x == Do::Arrange as i32 => {
            set_mode(Mode::Editing);
            unsafe { ui_go(S_MENU) };
        }
        x if x == Do::Ask as i32 => unsafe {
            ui_chat_begin();
            return ui_app_show(&raw const ui_app_chat);
        },
        x if x == Do::Stage as i32 => {
            if d.to_stage(at) {
                keep(d);
                return turn(); // it opens from the widget it was
            }
        }
        x if x == Do::Front as i32 => return juke::about_front(),
        x if x == Do::Tick as i32 => unsafe { ui_todo_tick(about) },
        x if x == Do::Open as i32 => return dash::KINDS.get(at).copied().map_or((), widgets::open),
        x => {
            if x == Do::Reset as i32 {
                d = Dash::first();
            } else if x == Do::Drop as i32 {
                d.remove(at);
                d.rise();
            } else if let Some(&kind) = dash::KINDS.get(at) {
                full = !d.add(kind);
                d.rise();
            }
            MODE.set(Mode::Editing);
            keep(d);
        }
    }
    FULL.set(full);
    again();
}

/// Leaves the arranging. True when that was all a step back had to do.
#[no_mangle]
extern "C" fn ui_tab_back() -> bool {
    set_mode(match MODE.get() {
        Mode::Still => return false,
        Mode::Editing => Mode::Still,
        Mode::Tray => Mode::Editing,
    });
    again();
    true
}

/// Called all the time. Only the widgets whose own facts changed are drawn again.
#[no_mangle]
extern "C" fn ui_tab_tick(now: screen_t) {
    unsafe { ui_push_tick() };
    let time = moment();
    if now == S_STORE {
        store::tick();
    }
    if now != S_ITEM {
        game::left();
    }
    if now != S_MENU {
        MODE.set(Mode::Still);
        LEAN.set(UPRIGHT);
        banner::tick(); // he stays while one talks to him
        if now == S_HOME {
            juke::tick();
        }
        return;
    }
    let pressed = unsafe { lv_indev_get_state(lv_indev_get_next(core::ptr::null_mut())) == LV_INDEV_STATE_PRESSED };
    lean();
    if is_editing() {
        return glide();
    }
    if is_leaning() {
        return; // what plays writes onto the glass itself, where it does not lie yet
    }
    if pressed {
        // Nothing is taken away under a finger, but what plays goes on.
        return play();
    }
    if COULD_ASK.get() != can_ask() {
        return again();
    }
    let (d, mut shown) = (DASH.get(), SHOWN.get());
    let mut changed = false;
    if !ON_STAGE.get().obj.is_none() && ON_STAGE.get().stamp != widgets::stamp(d.stage, &time) {
        unsafe {
            let (was, place) = (ON_STAGE.get().obj.0, lv_obj_get_index(ON_STAGE.get().obj.0));
            lv_obj_delete(was);
            toys::drop(d.stage);
            draw_stage();
            lv_obj_move_to_index(ON_STAGE.get().obj.0, place);
        }
    }
    for (i, (it, at)) in d.items().iter().zip(&mut shown).enumerate() {
        if at.obj.is_none() || at.stamp == widgets::stamp(it.kind, &time) {
            continue;
        }
        unsafe {
            let place = lv_obj_get_index(at.obj.0);
            lv_obj_delete(at.obj.0);
            toys::drop(it.kind);
            *at = draw_widget(i, it);
            lv_obj_move_to_index(at.obj.0, place);
        }
        changed = true;
    }
    if changed {
        SHOWN.set(shown);
    }
    play();
}
fn play() {
    cards::tick();
    banner::tick();
    if !unsafe { port_revealing() } {
        toys::tick();
        if DASH.get().has(Kind::Photo) {
            crate::own::photo_wanted();
        }
    }
}
