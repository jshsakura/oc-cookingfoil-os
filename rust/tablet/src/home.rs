//! The home, a dashboard: widgets where the person put them, and the way to put them elsewhere.

use core::ffi::{c_void, CStr};

use crate::c::*;
use crate::dash::{self, Dash, Item, Kind, COLS, MAX, ROWS};
use crate::lv::*;
use crate::text::Text;
use crate::parts::{self, Look};
use crate::{bits, cards, game, games, juke, news, solo, store, toys, widgets};

pub const GAP: i32 = 12;
/// The grid reaches from the rail to the edges of the glass.
const RIGHT: i32 = 14;
const TOP: i32 = 14;
/// While arranging it is drawn smaller, over what can be added.
const SMALL_W: i32 = 744;
const SMALL_H: i32 = 462;
const SHELF_H: i32 = 96;

/// The grid and a gap beyond it: left, top, wide, high.
fn field() -> (i32, i32, i32, i32) {
    let (w, h) = (stage().page_w, stage().page_h);
    if is_editing() { ((w - RIGHT - SMALL_W) / 2, TOP, SMALL_W, SMALL_H) } else { (0, TOP, w - RIGHT + GAP, h - 2 * TOP + GAP) }
}
/// Where a widget is on the page: left, top, wide, high.
fn place_of(it: &Item) -> (i32, i32, i32, i32) {
    let (x0, y0, w, h) = field();
    let across = |n: u8| n as i32 * w / COLS as i32;
    let down = |n: u8| n as i32 * h / ROWS as i32;
    (x0 + across(it.x), y0 + down(it.y), across(it.x + it.w) - across(it.x) - GAP, down(it.y + it.h) - down(it.y) - GAP)
}
/// The nearest number of cells in so many pixels.
fn cells(px: i32, whole: i32, count: u8) -> i32 {
    (px * count as i32 + whole / 2).div_euclid(whole)
}
const KEY: i32 = 28;
/// The corner a widget is drawn larger and smaller by.
const GRIP: i32 = 34;

/// What an A_DASH press asks for; what it is about is added in steps of STEP.
#[derive(Clone, Copy)]
pub enum Do { Done, Tray, Reset, Open, Drop, Poke, Add, Page, StorePage, StoreSystem, StoreOrder, StoreSearch, Music, Row, Story, Tick, Front, Still, Arrange, Grid, Leaf, Bring, Sleep, Face }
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

pub fn is_editing() -> bool {
    MODE.get() != Mode::Still
}
pub fn is_full() -> bool {
    FULL.get()
}
/// The screen is about to change: nothing on it may be touched any more.
pub fn forget() {
    SHOWN.set([NOT_SHOWN; MAX]);
    HAND.set(None);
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
    // The finger that opened this must not also press what is under it.
    lv_indev_wait_release(lv_indev_active());
    MODE.set(Mode::Editing);
    FULL.set(false);
    again();
}
/// A finger held here starts the arranging.
pub fn holds(o: Obj) {
    o.on(LV_EVENT_LONG_PRESSED, hold, 0);
}

/// One is taken up: it lies on the others, and they make way for it while it moves.
fn take(i: usize, is_grip: bool) {
    HAND.set(Some(Hand { i, was: DASH.get(), is_grip }));
    if let Some(at) = SHOWN.get().get(i) {
        unsafe {
            lv_obj_move_to_index(at.obj.0, -1);
            lv_obj_move_to_index(at.grip.0, -1);
        }
    }
}
/// It is put down: it goes to its place, and the holes that are left are grown into.
fn put_down() {
    let Some(hand) = HAND.replace(None) else { return };
    let mut d = DASH.get();
    if d != hand.was {
        d.fill(None);
    }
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
/// The one in the hand follows the finger, by its middle or by its corner.
fn carry() {
    let Some(hand) = HAND.get() else { return };
    let Some(at) = SHOWN.get().get(hand.i).copied() else { return };
    let mut by = lv_point_t { x: 0, y: 0 };
    unsafe { lv_indev_get_vect(lv_indev_active(), &mut by) };
    if by.x == 0 && by.y == 0 {
        return;
    }
    let place = |o: Obj| unsafe { (lv_obj_get_x_aligned(o.0), lv_obj_get_y_aligned(o.0)) };
    let (gx, gy) = place(at.grip);
    let (gx, gy) = (gx + by.x, gy + by.y);
    let (x0, y0, whole_w, whole_h) = field();
    let mut next = hand.was;
    if hand.is_grip {
        let (x, y) = place(at.obj);
        let (w, h) = ((gx + GRIP - x).max(60), (gy + GRIP - y).max(60));
        unsafe { lv_obj_set_size(at.obj.0, w, h) };
        at.grip.pos(x + w - GRIP, y + h - GRIP);
        next.resize(hand.i, cells(w + GAP, whole_w, COLS), cells(h + GAP, whole_h, ROWS));
    } else {
        let (x, y) = place(at.obj);
        at.obj.pos(x + by.x, y + by.y);
        at.grip.pos(gx, gy);
        next.shift(hand.i, cells(x + by.x - x0, whole_w, COLS), cells(y + by.y - y0, whole_h, ROWS));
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

/// `i` is its place among the others.
fn draw_widget(i: usize, it: &Item) -> Shown {
    let (x, y, w, h) = place_of(it);
    GROUND.set(theme().paper);
    let b = Obj::root().plate(x, y, w, h, theme().card, CARD);
    let stamp = widgets::stamp(it.kind, &moment());
    let was = stage();
    if let Some(block) = widgets::block(it.kind) {
        // On a block of colour everything is ink, whatever the theme.
        set_stage(ui_t { T: block, ..was });
        b.ground(theme().card);
    }
    let action = widgets::fill(b, it.kind, w, h);
    // A clock that does not know the time is there to be told.
    let is_clock = matches!(it.kind, Kind::Clock | Kind::Flip | Kind::Ring | Kind::Binary | Kind::Dial);
    let action = if is_clock && !moment().set { act(A_CLOCK, 0) } else { action };
    let down = theme().line;
    set_stage(was);
    if !is_editing() {
        if it.kind == Kind::Resume && unsafe { foil_game_count } > 0 {
            // It takes the finger itself.
        } else if toys::is_played(it.kind) || (it.kind == Kind::Weather && crate::airs::now().is_some()) {
            toys::plays(b, action);
        } else if !widgets::is_slider(it.kind, w, h) {
            b.press(down, action);
            holds(b);
        }
        return Shown { obj: b, stamp, size: (w, h), ..NOT_SHOWN };
    }
    b.flag(LV_OBJ_FLAG_CLICKABLE).unflag(LV_OBJ_FLAG_GESTURE_BUBBLE).outline(theme().line, 2);
    for code in [LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST] {
        b.on(code, drag, i);
    }
    corner_key(b, LV_ALIGN_TOP_LEFT, fixed!(foil_icon_stop), INK, WHITE, Do::Drop.action(i as i32));
    Shown { obj: b, grip: draw_grip(i, (x + w - GRIP, y + h - GRIP)), stamp, size: (w, h) }
}

fn draw_grip(i: usize, (x, y): (i32, i32)) -> Obj {
    let g = Obj::root().plate(x, y, GRIP, GRIP, BUTTER, PILL).flag(LV_OBJ_FLAG_CLICKABLE).unflag(LV_OBJ_FLAG_GESTURE_BUBBLE);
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
    const ACROSS: i32 = 4;
    const H: i32 = 72;
    let (t, page) = (theme(), stage());
    let wide = page.page_w - RIGHT;
    let w = (wide - 48 - (ACROSS - 1) * GAP) / ACROSS;
    let tray = Obj::root().plate(0, TOP, wide, SMALL_H - GAP, t.card, CARD);
    // More than fit at once: it is pushed up and down.
    tray.flag(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    unsafe {
        lv_obj_set_scroll_dir(tray.0, LV_DIR_VER);
        lv_obj_set_scrollbar_mode(tray.0, LV_SCROLLBAR_MODE_OFF);
    }
    for (n, kind) in (0..).zip(dash::KINDS.into_iter().filter(|&k| !d.has(k))) {
        let (image, name) = widgets::face(kind);
        let b = tray.plate(24 + n % ACROSS * (w + GAP), 20 + n / ACROSS * (H + 10), w, H, t.line, 22);
        b.press(t.paper, Do::Add.action(kind as i32));
        b.icon_small(image, t.ink, 34, 0);
        b.line(name.as_ptr(), plain(), t.ink, 0, 0, w - 72).align(LV_ALIGN_LEFT_MID, 60, 0);
    }
}

/// Under the grid while arranging: what can be done.
fn draw_shelf() {
    let (t, page) = (theme(), stage());
    let b = Obj::root().plate(0, page.page_h - SHELF_H - TOP, page.page_w - RIGHT, SHELF_H, t.card, CARD);
    let is_tray = MODE.get() == Mode::Tray;
    let (head, words, color) = if is_full() {
        (c"자리가 없습니다", c"하나를 빼거나 줄인 뒤 넣습니다", ALERT)
    } else if is_tray {
        (c"위젯 추가", c"누르면 홈에 놓입니다", t.quiet)
    } else {
        (c"홈 꾸미기", c"끌어서 옮기고 모서리로 크기를 바꿉니다", t.quiet)
    };
    b.text(head, bold(22), t.ink).align(LV_ALIGN_LEFT_MID, 26, -15);
    b.text(words, plain(), color).align(LV_ALIGN_LEFT_MID, 26, 15);
    let keys = b.row(10);
    let plain_key = |icon, words, action| parts::pill(keys, Some(icon), words, Look::Raised, action);
    plain_key(fixed!(foil_icon_again), c"처음으로", Do::Reset.action(0));
    if is_tray {
        plain_key(fixed!(foil_icon_back), c"돌아가기", Do::Tray.action(0));
    } else {
        plain_key(fixed!(foil_icon_plus), c"위젯 추가", Do::Tray.action(0));
    }
    parts::pill(keys, Some(fixed!(foil_icon_check)), c"완료", Look::Main, Do::Done.action(0));
    keys.align(LV_ALIGN_RIGHT_MID, -20, 0);
}

#[no_mangle]
extern "C" fn ui_tab_home() {
    let (d, t, page) = (DASH.get(), theme(), stage());
    if is_editing() {
        draw_shelf();
    }
    if MODE.get() == Mode::Tray {
        return draw_tray(&d);
    }
    // The paper itself, for a finger held where there is no widget.
    let tall = if is_editing() { TOP + SMALL_H } else { page.page_h };
    let paper = Obj::root().plate(0, 0, page.page_w, tall, t.paper, 0).flag(LV_OBJ_FLAG_CLICKABLE);
    holds(paper);
    if d.items().is_empty() && !is_editing() {
        paper.text(c"화면을 길게 누르면 위젯을 놓을 수 있습니다", plain(), t.quiet).center();
    }
    let mut shown = [NOT_SHOWN; MAX];
    for (i, (it, at)) in d.items().iter().zip(&mut shown).enumerate() {
        *at = draw_widget(i, it);
    }
    SHOWN.set(shown);
}

#[no_mangle]
extern "C" fn ui_tab_act(n: i32) {
    let about = n / STEP;
    let at = about as usize;
    let mut d = DASH.get();
    let mut full = false;
    match n % STEP {
        x if x == Do::Done as i32 => MODE.set(Mode::Still),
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
        x if x == Do::Music as i32 => return solo::widget_key(about),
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
        x if x == Do::Arrange as i32 => {
            MODE.set(Mode::Editing);
            unsafe { ui_go(S_MENU) };
        }
        x if x == Do::Front as i32 => return juke::about_front(),
        x if x == Do::Tick as i32 => unsafe { ui_todo_tick(about) },
        x if x == Do::Open as i32 => return dash::KINDS.get(at).copied().map_or((), widgets::open),
        x => {
            if x == Do::Reset as i32 {
                d = Dash::first();
            } else if x == Do::Drop as i32 {
                d.remove(at);
                d.fill(None);
            } else if let Some(&kind) = dash::KINDS.get(at) {
                full = !d.add(kind);
                d.fill(None);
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
    MODE.set(match MODE.get() {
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
    let time = moment();
    if now == S_STORE {
        store::tick();
    }
    if now != S_ITEM {
        game::left();
    }
    if now != S_MENU {
        MODE.set(Mode::Still);
        if now == S_HOME {
            juke::tick();
        }
        return;
    }
    let pressed = unsafe { lv_indev_get_state(lv_indev_get_next(core::ptr::null_mut())) == LV_INDEV_STATE_PRESSED };
    if is_editing() {
        return glide();
    }
    if pressed {
        // Nothing is taken away under a finger, but what plays goes on.
        return play();
    }
    let (d, mut shown) = (DASH.get(), SHOWN.get());
    let mut changed = false;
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
    if !unsafe { port_revealing() } {
        toys::tick();
    }
}
