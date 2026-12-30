//! The home. On the left the dock, beside it on a third of the glass the stage with one large widget, on the rest the board:
//! widgets where the person put them, pushed up and down, and over its foot the bar one asks at. On a glass that
//! stands the large one heads the board and is pushed along with it.

use core::ffi::{c_void, CStr};
use core::sync::atomic::{AtomicUsize, Ordering};

use crate::c::*;
use crate::dash::{self, Dash, Item, Kind, MAX};
use crate::lean::{self, Picture};
use crate::lv::*;
use crate::moves::{stretch, Spot, Way};
use crate::frame::is_tall;
use crate::text::Text;
use crate::parts::{self, Look};
use crate::{banner, bits, cards, game, games, juke, news, music, stills, store, toys, tray, widgets};

pub const GAP: i32 = 12;
const TOP: i32 = 14;
/// Between two widgets, and how high a cell of the board is with that.
const SEAM: i32 = 14;
const CELL_H: i32 = 73;
/// The dock at the side: left and wide.
const DOCK: (i32, i32) = (12, 80);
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
        const STAGE_H: i32 = 346;
        Plan { stage: (TOP, TOP, wide, STAGE_H), board: (TOP, 0, wide), cell: (wide + SEAM) / dash::COLS as i32, down: if MODE.get() == Mode::Tray { 0 } else { STAGE_H + TOP } }
    } else {
        Plan { stage: (106, TOP, 329, page.page_h - 2 * TOP), board: (449, 0, 561), cell: 115, down: 0 }
    }
}
/// The board has room beside it, for the keys at the corners of its widgets.
const MARGIN: i32 = 8;
/// At the foot of the frame round the board while it is arranged: what can be done.
const KEYS_H: i32 = 84;

/// Where a widget is on the board: left, top, wide, high.
fn place_of(it: &Item) -> (i32, i32, i32, i32) {
    let (x, y, w, h) = (it.x as i32, it.y as i32, it.w as i32, it.h as i32);
    let Plan { cell, down, .. } = plan();
    let (left, top) = (MARGIN + x * cell, down + TOP + y * CELL_H);
    let (w, h) = (w * cell - SEAM, h * CELL_H - SEAM);
    (fit(left), fit(top), fit(left + w) - fit(left), fit(top + h) - fit(top))
}
/// How large a widget of so many cells is where nothing is arranged.
pub fn pixels((w, h): (u8, u8)) -> (i32, i32) {
    (w as i32 * plan().cell - SEAM, h as i32 * CELL_H - SEAM)
}
/// While arranging, everything on the board is a little smaller: a length on it as it is on the glass, and back.
fn fit(v: i32) -> i32 {
    if is_editing() { v * LEANT / SCALE_ONE as i32 } else { v }
}
fn unfit(v: i32) -> i32 {
    if is_editing() { v * SCALE_ONE as i32 / LEANT } else { v }
}
/// Where the board is on the glass: left, top, wide, high.
fn board_box() -> (i32, i32, i32, i32) {
    let (page, (left, top, wide)) = (stage(), plan().board);
    if !is_editing() {
        return (left - MARGIN, top, page.page_w - left + MARGIN, page.page_h - top);
    }
    let across = fit(wide + 2 * MARGIN);
    let half = page.page_h / 2;
    let y = if MODE.get() == Mode::Tray && is_tall() { half + HEAD_H } else { half - fit(half) };
    (left + wide / 2 - across / 2, y, across, page.page_h - KEYS_H - TOP - y)
}
/// Over the frame: what this is and how it is done.
const HEAD_H: i32 = 38;
/// The nearest number of cells in so many pixels.
fn cells(px: i32, cell: i32) -> i32 {
    (px + cell / 2).div_euclid(cell)
}
/// The part of the glass on which the board is seen: from which row to which.
pub fn view() -> (i32, i32) {
    let h = stage().page_h;
    (plan().board.1, h)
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
pub enum Do { Done, Tray, Reset, Open, Drop, Poke, Add, Page, StorePage, StoreSystem, StoreOrder, StoreSearch, Music, Row, Story, Tick, Front, Still, Arrange, Grid, Leaf, Bring, Sleep, Face, Ask, Stage, Nod, Speak, GameSystem, Shelf, House, Radio }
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
    /// The size its picture was drawn for.
    size: (i32, i32),
}
/// Where each of them is on its way, and the size it has there.
#[derive(Clone, Copy)]
struct Going {
    seen: (i32, i32),
    way: Way,
}
static GOING: Afar<[Going; MAX]> = Afar::new();
fn going() -> &'static mut [Going] {
    // One thread, and nobody holds on to it.
    GOING.at([Going { seen: (0, 0), way: Way::at(Spot::new((0, 0, 0, 0))) }; MAX]).map_or(&mut [], |g| unsafe { &mut *g })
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
/// The size the board that is there was drawn at.
static DRAWN_AT: Kept<i32> = Kept::new(SCALE_ONE as i32);
pub fn is_editing() -> bool {
    MODE.get() != Mode::Still
}
/// While arranging, the board and the stage lie a little deeper: they draw together as one, in SCALE_ONEths.
const LEANT: i32 = SCALE_ONE as i32 * 86 / 100;
const LEAN_MS: f32 = 300.0;
/// How large they are drawn now, and from where and since when they are on their way.
/// From the last picture of the way there until the screen is drawn anew the glass is left as it is.
static HELD: Kept<bool> = Kept::new(false);
fn hold_glass(is_held: bool) {
    if HELD.replace(is_held) != is_held {
        unsafe { lv_display_enable_invalidation(core::ptr::null_mut(), !is_held) };
    }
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
/// The arranging begins or ends. The way there is only a picture; what stands there then is drawn at that size.
fn set_mode(to: Mode) {
    keep_now();
    let was = MODE.replace(to);
    if (was == Mode::Still) == (to == Mode::Still) || was == Mode::Tray || BOARD_AT.get().is_none() {
        return;
    }
    let one = SCALE_ONE as i32;
    if sweep(if to == Mode::Still { one * one / LEANT } else { LEANT }) {
        hold_glass(true);
    }
}
pub fn is_full() -> bool {
    FULL.get()
}
/// The screen is about to change: nothing on it may be touched any more.
pub fn forget() {
    hold_glass(false);
    if !BOARD_AT.get().is_none() {
        PUSHED.set(unsafe { lv_obj_get_scroll_y(BOARD_AT.get().0) } * SCALE_ONE as i32 / DRAWN_AT.get());
    }
    BOARD_AT.set(Obj::NONE);
    ON_STAGE.set(NOT_SHOWN);
    (DIM.set(Obj::NONE), GHOST.set(Obj::NONE), SLOT.set(Obj::NONE), FRAME.set([Obj::NONE; 4]));
    tray::forget();
    SHOWN.set([NOT_SHOWN; MAX]);
    HAND.set(None);
    forget_players();
}
/// What a widget lies on.
pub fn ground() -> u32 {
    GROUND.get()
}
static GROUND: Kept<u32> = Kept::new(0);

fn path() -> Text<200> {
    Text::new().add(unsafe { CStr::from_ptr(ui_home_dir()) }.to_bytes()).add(b"/config/dash.conf")
}

/// It is to be kept, once nothing moves: the flash takes its time.
static UNKEPT: Kept<bool> = Kept::new(false);
fn keep_now() {
    if UNKEPT.get() {
        keep(DASH.get());
    }
}
fn keep(d: Dash) {
    UNKEPT.set(false);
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
    // The page is drawn anew once the finger is gone; until then the sound and the sweep tell that it was heard.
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
    AT_LEAST.set(false);
    if is_grip {
        draw_edge();
    }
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
    drop_edge();
    if withdraw() {
        let mut d = hand.was;
        let is_taken = d.to_stage(hand.i);
        unsafe { foil_chime(if is_taken { CHIME_ADD } else { CHIME_DROP }) };
        keep(d);
        return again();
    }
    unsafe { foil_chime(CHIME_DROP) };
    let mut d = DASH.get();
    d.rise();
    DASH.set(d);
    UNKEPT.set(true);
}

/// Another picture of the same card, as large as it is on its way. It goes with the one that takes its place.
fn restretch(at: &mut Shown, kind: Kind, (w, h): (i32, i32)) {
    let Some(still) = stills::known(kind, at.size) else { return };
    let was = unsafe { lv_obj_get_child(at.obj.0, 0) };
    let new = if (w, h) == at.size {
        still.on(at.obj)
    } else {
        let n = (w * h) as usize;
        let px = unsafe { foil_big_alloc(3 * n + 2) }.cast::<u16>();
        if px.is_null() {
            return;
        }
        let to = unsafe { core::slice::from_raw_parts_mut(px, (3 * n).div_ceil(2)) };
        stretch(still.dots(), (at.size.0 as usize, at.size.1 as usize), to, (w as usize, h as usize));
        Obj(unsafe { ui_still(at.obj.0, px, w, h) }).on(LV_EVENT_DELETE, leave, px as usize)
    };
    new.pos(-LINE, -LINE);
    unsafe {
        lv_obj_move_to_index(new.0, 0);
        lv_obj_delete(was);
    }
}
unsafe extern "C" fn leave(e: *mut c_void) {
    foil_big_free(lv_event_get_user_data(e));
}

/// Everything goes to where it belongs, and to the size it has there; every grip stays at its corner. Only once all of
/// it rests, and no finger is down, the pictures that were stretched are drawn anew, one at a time.
fn glide() {
    const PICTURE_MS: u32 = 16;
    static LAST: Kept<u32> = Kept::new(0);
    let ms = unsafe { lv_tick_get() };
    if ms.wrapping_sub(LAST.get()) < PICTURE_MS {
        return;
    }
    LAST.set(ms);
    let (hand, d, mut shown) = (HAND.get(), DASH.get(), SHOWN.get());
    let mut rests = hand.is_none();
    for (i, ((it, at), go)) in d.items().iter().zip(&mut shown).zip(going()).enumerate() {
        if at.grip.is_none() {
            continue;
        }
        let is_held = hand.is_some_and(|h| h.i == i);
        let place = |o: Obj| unsafe { (lv_obj_get_x_aligned(o.0), lv_obj_get_y_aligned(o.0)) };
        let (x, y) = place(at.obj);
        if is_held && hand.is_some_and(|h| !h.is_grip) {
            go.way = Way::at(Spot { x, y, w: go.seen.0, h: go.seen.1 });
            continue;
        }
        go.way.to(Spot::new(place_of(it)), ms);
        rests &= go.way.is_there(ms);
        let now = go.way.now(ms);
        if (now.x, now.y) != (x, y) {
            at.obj.pos(now.x, now.y);
        }
        if (now.w, now.h) != go.seen {
            unsafe { lv_obj_set_size(at.obj.0, now.w, now.h) };
            restretch(at, it.kind, (now.w, now.h));
            go.seen = (now.w, now.h);
        }
        let corner = (now.x + now.w - GRIP, now.y + now.h - GRIP);
        if !is_held && place(at.grip) != corner {
            at.grip.pos(corner.0, corner.1);
        }
    }
    if rests {
        if let Some((i, it)) = d.items().iter().enumerate().find(|&(i, _)| !shown[i].grip.is_none() && going().get(i).is_some_and(|go| go.seen != shown[i].size)) {
            unsafe {
                lv_obj_delete(shown[i].obj.0);
                lv_obj_delete(shown[i].grip.0);
            }
            toys::drop(it.kind);
            shown[i] = draw_widget(i, it);
        } else {
            keep_now();
        }
    }
    SHOWN.set(shown);
}

/// The edge that follows the finger while a card is drawn to another size: four thin bars, for LVGL draws again all that
/// lies under a frame.
static FRAME: Kept<[Obj; 4]> = Kept::new([Obj::NONE; 4]);
const LINE: i32 = 3;
fn draw_edge() {
    drop_edge();
    FRAME.set(core::array::from_fn(|_| BOARD_AT.get().plate(-99, -99, LINE, LINE, accent(), 0).unflag(LV_OBJ_FLAG_CLICKABLE)));
}
fn move_edge((x, y, w, h): (i32, i32, i32, i32)) {
    let bars = [(x, y, w, LINE), (x, y + h - LINE, w, LINE), (x, y, LINE, h), (x + w - LINE, y, LINE, h)];
    for (bar, (x, y, w, h)) in FRAME.get().into_iter().zip(bars) {
        if !bar.is_none() {
            unsafe { lv_obj_set_size(bar.0, w, h) };
            bar.pos(x, y);
        }
    }
}
fn drop_edge() {
    for bar in FRAME.replace([Obj::NONE; 4]) {
        if !bar.is_none() {
            unsafe { lv_obj_delete(bar.0) };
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
fn push_along(at: lv_point_t) -> i32 {
    let (board, (_, top, _, high)) = (BOARD_AT.get(), board_box());
    unsafe {
        let was = lv_obj_get_scroll_y(board.0);
        let by = if at.y < top + 50 { -9 } else if at.y > top + high - 50 { 9 } else { 0 };
        let most = was + lv_obj_get_scroll_bottom(board.0).max(0);
        let to = (was + by).clamp(0, most.max(was));
        if to != was {
            lv_obj_scroll_to_y(board.0, to, false);
        }
        to - was
    }
}
/// Is the one that is drawn to another size as small as it can be?
static AT_LEAST: Kept<bool> = Kept::new(false);
/// The cell whose corner is nearest to a place on the board.
fn cell_at(x: i32, y: i32) -> (i32, i32) {
    let plan = plan();
    (cells(unfit(x) - MARGIN, plan.cell), cells(unfit(y) - TOP - plan.down, CELL_H))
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
        by.y += push_along(finger);
    }
    if by.x == 0 && by.y == 0 {
        return;
    }
    let place = |o: Obj| unsafe { (lv_obj_get_x_aligned(o.0), lv_obj_get_y_aligned(o.0)) };
    let ((gx, gy), (x, y)) = (place(at.grip), place(at.obj));
    let (gx, gy) = (gx + by.x, gy + by.y);
    let mut next = hand.was;
    if hand.is_grip {
        let (w, h) = (gx + GRIP - x, gy + GRIP - y);
        // No smaller than it can be, and then its edge says so.
        let least = DASH.get().items().get(hand.i).map_or((60, 50), |it| {
            let (w, h) = pixels(it.kind.least());
            (fit(w), fit(h))
        });
        let is_least = w < least.0 || h < least.1;
        if AT_LEAST.replace(is_least) != is_least {
            let edge = if is_least { ALERT } else { accent() };
            at.obj.outline(edge, LINE);
            FRAME.get().into_iter().for_each(|bar| {
                bar.ground(edge);
            });
        }
        let (w, h) = (w.max(least.0), h.max(least.1));
        move_edge((x, y, w, h));
        at.grip.pos(x + w - GRIP, y + h - GRIP);
        next.resize(hand.i, cells(unfit(w) + SEAM, plan().cell), cells(unfit(h) + SEAM, CELL_H));
    } else {
        at.obj.pos(x + by.x, y + by.y);
        at.grip.pos(gx, gy);
        let (cx, cy) = cell_at(x + by.x, y + by.y);
        next.shift(hand.i, cx, cy);
    }
    if is_over {
        next = hand.was; // nobody makes way for what leaves
    }
    if next != DASH.get() {
        DASH.set(next);
    }
}

/// Where one from the tray would come to lie.
static SLOT: Kept<Obj> = Kept::new(Obj::NONE);
pub fn arranged() -> Dash {
    DASH.get()
}
/// One from the tray is held over the glass: over the board the others make way for it.
pub fn hover(kind: Kind, was: &Dash, at: lv_point_t) {
    let (left, top, wide, high) = board_box();
    let (x, y) = (at.x - stage().page_x - left, at.y - top);
    let mut next = *was;
    let mut mine = None;
    if (0..wide).contains(&x) && (0..high).contains(&y) {
        push_along(at);
        let (w, h) = pixels(kind.start());
        let (cx, cy) = cell_at(x - fit(w) / 2, y - fit(h) / 2 + unsafe { lv_obj_get_scroll_y(BOARD_AT.get().0) });
        mine = next.insert(kind, cx, cy).then(|| next.items().len() - 1);
    }
    if next != DASH.get() {
        DASH.set(next);
    }
    let slot = SLOT.get();
    match mine {
        Some(i) => {
            let (x, y, w, h) = place_of(&next.items()[i]);
            let slot = if slot.is_none() {
                let o = BOARD_AT.get().plate(x, y, w, h, accent(), fit(CARD)).opacity(60).outline(accent(), 3).unflag(LV_OBJ_FLAG_CLICKABLE);
                SLOT.set(o);
                o
            } else {
                slot
            };
            unsafe { lv_obj_set_size(slot.0, w, h) };
            slot.pos(x, y);
        }
        None if !slot.is_none() => {
            unsafe { lv_obj_delete(slot.0) };
            SLOT.set(Obj::NONE);
        }
        None => {}
    }
}
/// And let go there.
pub fn land(kind: Kind) {
    let mut d = DASH.get();
    let is_in = d.has(kind);
    unsafe { foil_chime(if is_in { CHIME_ADD } else { CHIME_DROP }) };
    if is_in {
        d.rise();
        keep(d);
        FULL.set(false);
        again();
    }
}
/// Tapped, it goes where there is room.
pub fn put_in(kind: Kind) {
    let mut d = DASH.get();
    FULL.set(!d.add(kind));
    d.rise();
    keep(d);
    again();
}

fn corner_key(b: Obj, corner: lv_align_t, icon: Fixed, color: u32, ink: u32, action: Action) {
    let x = if corner == LV_ALIGN_TOP_LEFT { 5 } else { -5 };
    let y = if corner == LV_ALIGN_BOTTOM_RIGHT { -5 } else { 5 };
    let k = b.plate(0, 0, KEY, KEY, color, PILL).align(corner, x, y);
    k.press(shade(color, 80), action).steady();
    unsafe { lv_obj_set_ext_click_area(k.0, 12) };
    k.icon(icon, ink).scale(SCALE_ONE * 9 / 16).center();
}

/// The key that gives a widget the stage, in the corner that is left.
fn stage_key(b: Obj, i: usize) {
    let k = b.plate(0, 0, 28, 28, theme().line, PILL).align(LV_ALIGN_BOTTOM_LEFT, 5, -5);
    k.press(accent(), Do::Stage.action(i as i32)).steady();
    unsafe { lv_obj_set_ext_click_area(k.0, 10) };
    k.icon(fixed!(foil_icon_large), theme().ink).scale(SCALE_ONE * 7 / 8).center();
}

/// `i` is its place among the others.
fn draw_widget(i: usize, it: &Item) -> Shown {
    let (x, y, w, h) = place_of(it);
    if !is_editing() {
        let (b, stamp) = fill_widget(BOARD_AT.get(), it.kind, (x, y, w, h));
        return Shown { obj: b, stamp, size: (w, h), ..NOT_SHOWN };
    }
    let b = draw_still(BOARD_AT.get(), it.kind, pixels((it.w, it.h)), (x, y, w, h), LINE);
    corner_key(b, LV_ALIGN_TOP_LEFT, fixed!(foil_icon_stop), theme().line, theme().ink, Do::Drop.action(i as i32));
    draw_handle(b, h, i);
    if it.kind.is_large() && h > 90 {
        stage_key(b, i);
    }
    if let Some(go) = going().get_mut(i) {
        *go = Going { seen: (w, h), way: Way::at(Spot { x, y, w, h }) };
    }
    Shown { obj: b, grip: draw_grip(i, (x + w - GRIP, y + h - GRIP)), stamp: 0, size: (w, h) }
}
/// A card with the picture of what is on it.
fn draw_still(on: Obj, kind: Kind, full: (i32, i32), (x, y, w, h): (i32, i32, i32, i32), line: i32) -> Obj {
    let still = stills::of(kind, full, (w, h));
    let b = on.plate(x, y, w, h, still.map_or(theme().card, |s| s.color), fit(CARD)).unflag(LV_OBJ_FLAG_CLICKABLE).outline(accent(), line);
    match still {
        Some(s) => s.on(b).pos(-line, -line),
        None => b.icon(widgets::face(kind).0, theme().ink).center(),
    };
    b
}
/// By this alone it is moved: a finger anywhere else pushes the board.
const HANDLE: i32 = 38;
fn draw_handle(b: Obj, h: i32, i: usize) {
    let is_low = h < 2 * HANDLE + 10;
    let k = b.plate(0, 0, HANDLE, HANDLE, theme().line, PILL).flag(LV_OBJ_FLAG_CLICKABLE).unflag(LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_SCROLL_CHAIN);
    // Beside the corner it is drawn larger by, where there is no room above that.
    if is_low { k.align(LV_ALIGN_RIGHT_MID, -GRIP - 8, 0) } else { k.align(LV_ALIGN_TOP_RIGHT, -4, 4) };
    unsafe { lv_obj_set_ext_click_area(k.0, 10) };
    k.icon(fixed!(foil_icon_move), theme().ink).center();
    for code in [LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST] {
        k.on(code, drag, i);
    }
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
    (a.x1..=a.x2).contains(&at.x) && (a.y1..=a.y2).contains(&at.y)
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
    if !is_editing() {
        let (b, stamp) = if is_tall() {
            fill_widget(BOARD_AT.get(), kind, (MARGIN, at.1, at.2, at.3))
        } else {
            fill_widget(Obj::root(), kind, at)
        };
        return ON_STAGE.set(Shown { obj: b, stamp, size: (at.2, at.3), ..NOT_SHOWN });
    }
    let (w, h, half) = (fit(at.2), fit(at.3), stage().page_h / 2);
    let (on, x, y) = if is_tall() { (BOARD_AT.get(), fit(MARGIN), fit(at.1)) } else { (Obj::root(), at.0 + (at.2 - w) / 2, half - fit(half - at.1)) };
    let b = draw_still(on, kind, (at.2, at.3), (x, y, w, h), 0);
    {
        // It is not arranged here, so it steps back.
        let dim = b.plate(0, 0, w, h, 0, fit(CARD)).opacity(105).unflag(LV_OBJ_FLAG_CLICKABLE);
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
    ON_STAGE.set(Shown { obj: b, size: (w, h), ..NOT_SHOWN });
}
/// A widget by itself, for its picture to be taken.
pub fn draw_full(on: Obj, kind: Kind, at: (i32, i32, i32, i32)) -> Obj {
    fill_widget(on, kind, at).0
}
/// Whatever plays on a widget is gone with it.
pub fn forget_players() {
    banner::forget();
    toys::forget();
    cards::forget();
}
/// A card and what is on it.
fn fill_widget(on: Obj, kind: Kind, (x, y, w, h): (i32, i32, i32, i32)) -> (Obj, u32) {
    GROUND.set(theme().paper);
    let b = on.plate(x, y, w, h, theme().card, CARD);
    let stamp = widgets::stamp(kind, &moment());
    let was = stage();
    if let Some(block) = widgets::block(kind) {
        // On a block of colour everything is ink, whatever the theme.
        set_stage(ui_t { T: block, ..was });
        b.ground(theme().card);
    }
    let action = widgets::fill(b, kind, w, h);
    // A clock that does not know the time is there to be told.
    let is_clock = matches!(kind, Kind::Clock | Kind::Flip | Kind::Ring | Kind::Binary | Kind::Dial) || kind.art().is_some();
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
    set_stage(was);
    (b, stamp)
}

fn draw_grip(i: usize, (x, y): (i32, i32)) -> Obj {
    let g = BOARD_AT.get().plate(x, y, GRIP, GRIP, accent(), PILL).flag(LV_OBJ_FLAG_CLICKABLE);
    g.unflag(LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_SCROLL_CHAIN);
    unsafe { lv_obj_set_ext_click_area(g.0, 10) };
    g.icon(fixed!(foil_icon_size), INK).center();
    for code in [LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST] {
        g.on(code, drag, i);
    }
    g
}

/// The frame round what can be arranged, with the keys at its foot, and over it what this is and how it is done.
fn draw_frame() {
    const ROOM: i32 = 18;
    let (t, page) = (theme(), stage());
    let (left, y, wide, _) = board_box();
    let (x, top, is_tray) = (left + fit(MARGIN) - ROOM, y - 4, MODE.get() == Mode::Tray);
    let wide = wide - 2 * fit(MARGIN) + 2 * ROOM;
    let frame = Obj::root().plate(x, top, wide, page.page_h - TOP - top, t.card, CARD + 6).opacity(0).outline(t.line, 2);
    let keys = frame.row(10);
    let key = |icon, words, look, action| parts::pill(keys, Some(icon), words, look, action);
    parts::round(keys, fixed!(foil_icon_again), Some(Do::Reset.action(0)));
    if is_tray {
        key(fixed!(foil_icon_back), c"Back", Look::Raised, Do::Tray.action(0));
    } else {
        key(fixed!(foil_icon_plus), c"Add widget", Look::Raised, Do::Tray.action(0));
    }
    key(fixed!(foil_icon_check), c"Done", Look::Main, Do::Done.action(0));
    keys.align(LV_ALIGN_BOTTOM_MID, 0, -(KEYS_H - 44) / 2);
    let (head, how, color) = if is_full() {
        (c"No room left", c"Remove or shrink one first", ALERT)
    } else if is_tray {
        (c"Add widget", c"Drag one onto the board, or tap it", accent())
    } else {
        (c"Edit widgets", c"Drag the arrows to move, the corner to resize", accent())
    };
    let row = Obj::root().row(12);
    row.text(head, bold(22), color);
    row.text(how, plain(), t.quiet);
    unsafe {
        lv_obj_update_layout(row.0);
        let (w, h) = (lv_obj_get_width(row.0), lv_obj_get_height(row.0));
        // Between the dock, where that is at the side, and the edge.
        let left = if is_tall() { 0 } else { plan().stage.0 };
        row.pos((left + page.page_w - w) / 2, (HEAD_H - h) / 2);
    }
}

/// The places there are, faintly, down to the foot of what is seen and one row past the last widget.
fn draw_places(d: &Dash) {
    let rows = (d.tall() as i32 + 1).max((unfit(board_box().3) - plan().down - TOP) / CELL_H);
    for i in 0..rows * dash::COLS as i32 {
        let (x, y) = (i % dash::COLS as i32, i / dash::COLS as i32);
        let (x, y, w, h) = place_of(&Item { kind: Kind::Clock, x: x as u8, y: y as u8, w: 1, h: 1 });
        let place = BOARD_AT.get().plate(x, y, w, h, theme().card, 14);
        place.opacity(0).outline(theme().line, 1).unflag(LV_OBJ_FLAG_CLICKABLE);
    }
}

/// Which place was lit last, so that the light sets off from there.
static LIT: Kept<Option<usize>> = Kept::new(None);

/// The places of the round device's menu in the same pictures, and the media. It is the same on every screen:
/// down the left side, or along the foot of a glass that stands.
pub fn draw_dock(lit: Option<usize>) {
    const GLIDE_MS: i32 = 220;
    /// Well inside the dock: the light is not a second dock.
    const INSET: i32 = 8;
    let (t, page, tall) = (theme(), stage(), is_tall());
    let rows = crate::frame::dock();
    let count = rows.len() as i32;
    let (wide, high) = if tall { (page.page_w - 2 * DOCK.0, 84) } else { (DOCK.1, page.page_h - 2 * TOP) };
    let at = if tall { (DOCK.0, page.page_h + 2) } else { (DOCK.0 - page.page_x, TOP) };
    let dock = Obj::root().plate(at.0, at.1, wide, high, t.card, 20).flag(LV_OBJ_FLAG_CLICKABLE);
    let step = if tall { (wide - 12) / count } else { 79.min((high - 12) / count) };
    let place = |i: usize| if tall { (6 + i as i32 * step, 8) } else { (INSET, 12 + i as i32 * step) };
    let size = if tall { (step - 4, high - 16) } else { (wide - 2 * INSET, step - 9) };
    // The light is a square in the middle of its place.
    const LIGHT: i32 = 62;
    let light = |i: usize| (place(i).0 + if tall { (step - LIGHT) / 2 } else { (size.0 - LIGHT) / 2 }, place(i).1 + (size.1 - LIGHT) / 2);
    let was = LIT.replace(lit);
    if let Some(i) = lit {
        let (x, y) = light(i);
        let tile = dock.plate(x, y, LIGHT, LIGHT, accent(), 16);
        if let Some(from) = was.filter(|&from| from != i && !unsafe { ui_frozen() }) {
            unsafe {
                if tall { ui_slide_x(tile.0, light(from).0, x, GLIDE_MS) } else { ui_slide(tile.0, light(from).1, y, GLIDE_MS) };
            }
        }
    }
    for (i, row) in rows.iter().enumerate() {
        // Clear, so that the light is seen gliding under them.
        let (x, y) = light(i);
        let k = dock.plate(x, y, LIGHT, LIGHT, t.line, 16).opacity(0);
        // The lit one leads a step up from what lies further in; at home it ends the arranging.
        let to = match lit {
            Some(0) if i == 0 => Do::Done.action(0),
            Some(on) if on == i && !unsafe { ui_at_place() } => act(A_UP, 0),
            _ => row.to,
        };
        k.press(if lit == Some(i) { accent_down() } else { t.line }, to);
        unsafe { ui_sinks(k.0) };
        let image = k.icon_duo_small(row.image, 28, LIGHT / 2, -10);
        if lit == Some(i) {
            image.tint(INK, INK);
        }
        if i as i32 == count - 1 && unsafe { ui_newer() } {
            // An update waits behind the settings: an arrow up, in a ring of what it lies on.
            const MARK: i32 = 26;
            let m = k.plate(LIGHT - MARK + 4, -4, MARK, MARK, if lit == Some(i) { INK } else { accent() }, PILL).outline(t.card, 3).unflag(LV_OBJ_FLAG_CLICKABLE);
            m.icon_small(fixed!(foil_icon_up), if lit == Some(i) { accent() } else { INK }, MARK / 2, 0).center();
        }
        k.text(row.name, bold(15), if lit == Some(i) { INK } else { t.ink }).align(LV_ALIGN_BOTTOM_MID, 0, -7);
    }
}

#[no_mangle]
extern "C" fn ui_tab_home() {
    static IS_READY: Kept<bool> = Kept::new(false);
    if !IS_READY.replace(true) {
        crate::music::prepare();
    }
    let (d, t, page) = (DASH.get(), theme(), stage());
    // The paper itself, for a finger held where there is no widget.
    let paper = Obj::root().plate(0, 0, page.page_w, page.page_h, t.paper, 0).flag(LV_OBJ_FLAG_CLICKABLE);
    holds(paper);
    draw_dock(Some(0));
    DRAWN_AT.set(fit(SCALE_ONE as i32));
    if !is_editing() {
        stills::free();
    }
    let is_tray = MODE.get() == Mode::Tray;
    if is_tray {
        let (at, half) = (plan().stage, page.page_h / 2);
        tray::draw(&d, if is_tall() { (at.0, HEAD_H, at.2, half - HEAD_H - 2 * GAP + 10) } else { (at.0, HEAD_H, board_box().0 - 2 * GAP - at.0, page.page_h - HEAD_H - TOP) });
    } else if !is_tall() {
        draw_stage();
    }
    if is_editing() {
        draw_frame();
    }
    let (left, top, wide, high) = board_box();
    let board = Obj::root().plate(left, top, wide, high, t.paper, 0).opacity(0);
    board.flag(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    unsafe {
        lv_obj_set_scroll_dir(board.0, LV_DIR_VER);
        lv_obj_set_scrollbar_mode(board.0, LV_SCROLLBAR_MODE_OFF);
        lv_obj_set_style_pad_bottom(board.0, if is_editing() { CELL_H } else { TOP - SEAM / 2 }, 0);
    }
    holds(board);
    BOARD_AT.set(board);
    if is_tall() && !is_tray {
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
        lv_obj_scroll_to_y(board.0, fit(PUSHED.get()).min(lv_obj_get_scroll_bottom(board.0)).max(0), false);
    }
    if !is_editing() {
        unsafe { ui_push_watch(board.0, view().0, view().1) };
    }
}

/// What such a press sounds like.
#[no_mangle]
pub extern "C" fn ui_tab_sound(n: i32) {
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
        x if x == Do::Shelf as i32 => {
            tray::pick(about as usize);
            return turn();
        }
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
        x if x == Do::Radio as i32 => return crate::radio::widget_key(about),
        x if x == Do::Row as i32 => return widgets::open_row(about),
        x if x == Do::Story as i32 => return news::open(about),
        x if x == Do::GameSystem as i32 => {
            games::pick_system(at);
            return turn();
        }
        x if x == Do::Grid as i32 => {
            games::show_all(about == 1);
            return turn();
        }
        x if x == Do::Leaf as i32 => return cards::play_leaf(),
        x if x == Do::Bring as i32 => return cards::bring(about),
        x if x == Do::Face as i32 => return widgets::turn_clock(),
        x if x == Do::Sleep as i32 => return unsafe { ui_sleep() },
        x if x == Do::Poke as i32 => return bits::poke(about),
        x if x == Do::House as i32 => return crate::house::widget_key(about),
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
        x if x == Do::Speak as i32 => return unsafe { ui_chat_speak() },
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
            if !is_editing() {
                MODE.set(Mode::Editing);
            }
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
    if now != S_SET {
        crate::set::left();
    }
    unsafe {
        ui_push_tick();
        if !port_revealing() {
            ui_art_tick();
        }
    }
    unsafe { foil_ha_tick() }; // what was pressed is still told when the page is gone
    let time = moment();
    if now != S_CLOCK {
        crate::locks::release();
    }
    if now == S_STORE {
        store::tick();
    }
    if now != S_ITEM {
        game::left();
    }
    if now != S_MENU {
        keep_now();
        MODE.set(Mode::Still);
        stills::free();
        banner::tick(); // he stays while one talks to him
        if now == S_HOME {
            juke::tick();
        }
        return;
    }
    let pressed = unsafe { lv_indev_get_state(lv_indev_get_next(core::ptr::null_mut())) == LV_INDEV_STATE_PRESSED };
    if HELD.get() {
        return; // what plays writes onto the glass itself, where it does not lie yet
    }
    if is_editing() {
        if MODE.get() == Mode::Tray {
            tray::tick();
        }
        return glide();
    }
    if pressed {
        // Nothing is taken away under a finger, but what plays goes on.
        return play();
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
        crate::arts::tick();
        if DASH.get().has(Kind::Photo) {
            crate::own::photo_wanted();
        }
    }
}
