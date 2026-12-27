//! What every screen of the tablet stands in. Those the menu leads to have a rail down the left: a butter
//! tile that glides from one name to the next. What lies behind them has the whole glass.
//!
//! Screens that have no layout of their own yet get a square stage in the middle of the page.

use core::ffi::CStr;

use crate::c::*;
use crate::lv::*;
use crate::text::Text;
use crate::{game, home, juke, solo, store};

/// From the edge of the page to what is on it.
pub const EDGE: i32 = 20;
/// How wide the rail is.
const RAIL: i32 = 92;
const TILE_W: i32 = 72;
const TILE_H: i32 = 60;
const TAB_Y: i32 = 12;
const TAB_H: i32 = 68;
const GLIDE_MS: i32 = 200;
/// Where the lit tile stood last, so that it sets off from there.
static LIT: Kept<Option<(usize, i32)>> = Kept::new(None);
/// The name of the app that is open.
const HEAD_H: i32 = 104;

struct Row {
    image: Fixed,
    name: &'static CStr,
    to: Action,
}
unsafe impl Sync for Row {}
const fn row(image: Fixed, name: &'static CStr, to: Action) -> Row {
    Row { image, name, to }
}
/// One level at a time. The tablet's own rail holds the tablet's places and no app; an app that is open has
/// its name at the head, its own pages under it, and the way out at the foot.
struct Rail {
    app: Option<(Fixed, &'static CStr)>,
    rows: &'static [Row],
    foot: &'static [Row],
}
unsafe impl Sync for Rail {}
const SLEEP: Row = row(fixed!(foil_icon_moon), c"화면 끄기", home::Do::Sleep.action(0));
const PLACES: &[Row] = &[
    row(fixed!(foil_icon_home), c"홈", go(S_MENU)),
    row(fixed!(foil_icon_apps), c"앱", go(S_APPS)),
    row(fixed!(foil_icon_slide), c"설정", go(S_SET)),
];
static TABLET: Rail = Rail { app: None, rows: PLACES, foot: &[SLEEP] };
/// Only the home can be arranged, so only there is the key for it.
static TABLET_HOME: Rail = Rail { app: None, rows: PLACES, foot: &[row(fixed!(foil_icon_paint), c"홈 꾸미기", home::Do::Arrange.action(0)), SLEEP] };
static FOIL: Rail = Rail {
    app: Some((fixed!(foil_icon_games), c"쿠킹호일")),
    rows: &[
        row(fixed!(foil_icon_games), c"내 게임", go(S_HOME)),
        row(fixed!(foil_icon_shop), c"스토어", go(S_STORE)),
        row(fixed!(foil_icon_save), c"세이브", go(S_SAVES)),
    ],
    foot: &[row(fixed!(foil_icon_leave), c"나가기", go(S_MENU))],
};

/// The rail of a screen, and which of its rows is lit. None for what lies behind one.
fn rail_of(s: screen_t) -> Option<(&'static Rail, usize)> {
    Some(match s {
        S_MENU => (&TABLET_HOME, 0),
        S_APPS => (&TABLET, 1),
        S_APP if unsafe { ui_app_talking() && !ui_chat_open() } => (&TABLET, 1),
        S_SET => (&TABLET, 2),
        S_HOME => (&FOIL, 0),
        S_STORE => (&FOIL, 1),
        S_SAVES => (&FOIL, 2),
        _ => return None,
    })
}

fn framed(s: screen_t) -> bool {
    !matches!(s, S_NONE | S_PLAY | S_PAUSE | S_CLOCK | S_TOUCH)
}

/// From here on a stage unit is a pixel.
pub fn page_stage() {
    set_stage(ui_t { stage: BASE, x: 0, y: 0, ..stage() });
}

/// Before a screen is drawn: the stage it stands on.
#[no_mangle]
extern "C" fn ui_tab_frame(s: screen_t) {
    let (w, h) = screen_size();
    home::forget();
    juke::forget();
    store::forget();
    game::forget();
    solo::forget();
    let top = framed(s) && rail_of(s).is_some();
    let page_x = if top { RAIL } else { 0 };
    let page_w = w - page_x;
    set_stage(ui_t { page_x, page_w, page_h: h, top, stage: h, x: (page_w - h) / 2, y: 0, ..stage() });
    if top {
        // Whatever is put on the screen counts from the page: the rail stands in the margin.
        unsafe { lv_obj_set_style_pad_left(stage().root, RAIL, 0) };
    }
    if matches!(s, S_MENU | S_HOME) {
        page_stage();
    }
}

/// After it: the rail.
#[no_mangle]
extern "C" fn ui_tab_shell(s: screen_t) {
    let Some((rail, lit)) = rail_of(s).filter(|_| stage().top) else { return };
    let was = stage();
    set_stage(ui_t { stage: BASE, x: 0, y: 0, ..was });
    draw_tabs(rail, lit);
    set_stage(was);
}

fn draw_tabs(of: &'static Rail, lit: usize) {
    let t = theme();
    let (_, h) = screen_size();
    // An app's rail lies on another ground, so that it is seen not to be the tablet's.
    let ground = if of.app.is_some() { t.card } else { t.paper };
    let rail = Obj::root().plate(-RAIL, 0, RAIL, h, ground, 0).flag(LV_OBJ_FLAG_CLICKABLE);
    let first = TAB_Y + if of.app.is_some() { HEAD_H } else { 0 };
    if let Some((image, name)) = of.app {
        let badge = rail.plate((RAIL - 52) / 2, 14, 52, 52, BUTTER, 18);
        badge.icon(image, INK).center();
        rail.text(name, bold(15), t.ink).align(LV_ALIGN_TOP_MID, 0, 72);
        rail.plate(RAIL / 2 - 14, 102, 28, 2, t.line, PILL);
    }
    let tile_y = first + lit as i32 * TAB_H + (TAB_H - TILE_H) / 2;
    let (tile_color, lit_ink) = if of.app.is_some() { (t.line, t.ink) } else { (BUTTER, INK) };
    let tile = rail.plate((RAIL - TILE_W) / 2, tile_y, TILE_W, TILE_H, tile_color, 20);
    let glides = |&(rail, y): &(usize, i32)| rail == of as *const Rail as usize && y != tile_y;
    if let Some((_, from)) = LIT.replace(Some((of as *const Rail as usize, tile_y))).filter(glides).filter(|_| !unsafe { ui_frozen() }) {
        unsafe { ui_slide(tile.0, from, tile_y, GLIDE_MS) };
    }
    let tab = |row: &Row, y: i32, is_lit: bool| {
        let ink = if is_lit { lit_ink } else { t.quiet };
        // Clear, so the tile is seen gliding under them.
        let b = rail.plate(0, y, RAIL, TAB_H, ground, 0).opacity(0);
        b.icon_small(row.image, ink, RAIL / 2, -10);
        b.text(row.name, bold(15), ink).align(LV_ALIGN_BOTTOM_MID, 0, -9);
        b.flag(LV_OBJ_FLAG_CLICKABLE);
        unsafe { lv_obj_add_event_cb(b.0, Some(ui_on_action), LV_EVENT_CLICKED, row.to.0) };
    };
    for (i, row) in of.rows.iter().enumerate() {
        tab(row, first + i as i32 * TAB_H, i == lit);
    }
    for (i, row) in of.foot.iter().rev().enumerate() {
        tab(row, h - (i as i32 + 1) * TAB_H - 8, false);
    }
}

/// What the widgets ask to tell whether something changed.
pub mod status {
    use super::*;

    /// The state of the radio and of the hub in one number, to tell when either changed.
    pub fn link() -> u32 {
        unsafe { foil_wifi_state() | foil_hub_state() << 8 }
    }

    /// Minutes since midnight, or -1 until the clock has been set.
    pub fn minute(now: &ui_moment_t) -> i32 {
        if now.set { now.hour as i32 * 60 + now.minute as i32 } else { -1 }
    }
}

pub fn clock_words(now: &ui_moment_t) -> Text<16> {
    match now.set {
        true => Text::new().num(now.hour as i32, 1).add(b":").num(now.minute as i32, 2),
        false => Text::new().add(b"--:--"),
    }
}
