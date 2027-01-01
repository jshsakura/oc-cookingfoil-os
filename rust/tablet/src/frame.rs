//! What every screen of the tablet stands in: the dock down the left, always the same one in the same place, and
//! beside it the page. Only a game, the clock and the fitting of the touch take the whole glass.
//!
//! Screens that have no layout of their own yet get a square stage in the middle of the page.

use core::ffi::CStr;

use crate::c::*;
use crate::lv::*;
use crate::text::Text;
use crate::{game, home, juke, music, store};

/// From the edge of the page to what is on it.
pub const EDGE: i32 = 20;
/// Where the cards of a page begin and how far from its foot they end, in one line with the dock. No page has a
/// heading over its cards: what it is called and its keys stand in the head of a card (WIDE_EDGE and WIDE_BODY in
/// core/ui_kit.c).
pub const TOP: i32 = 14;
pub const HEAD: i32 = 64;
/// Under the head of a card that begins there.
pub const BODY: i32 = TOP + HEAD;
/// Where the page beside the dock begins, and how much the dock takes from the foot of a glass that stands.
const PAGE: i32 = 88;
const DOCK_ROOM: i32 = 98;

/// The glass stands on its short side: the dock lies at its foot, and what stood side by side stands one over the other.
pub fn is_tall() -> bool {
    let (w, h) = screen_size();
    h > w
}

pub struct Row {
    pub image: Fixed,
    pub name: &'static CStr,
    pub to: Action,
}
unsafe impl Sync for Row {}
const fn row(image: Fixed, name: &'static CStr, to: Action) -> Row {
    Row { image, name, to }
}
/// The place of the music among the apps (core/ui_apps.c, RING).
const MUSIC: i32 = 8;
/// And that of the home of Home Assistant.
const HOUSE_AT: i32 = 9;
const HOME: Row = row(fixed!(foil_icon_home), c"Home", go(S_MENU));
const TALK: Row = row(fixed!(foil_icon_chat), c"Talk", act(A_SHOW, 0));
const HOUSE: Row = row(fixed!(foil_icon_house), c"HA", act(A_APP, HOUSE_AT));
const SHOP: Row = row(fixed!(foil_icon_grid), c"Store", go(S_STORE));
const GAMES: Row = row(fixed!(foil_icon_games), c"Games", go(S_HOME));
const MEDIA: Row = row(fixed!(foil_icon_media), c"Media", act(A_APP, MUSIC));
const APPS: Row = row(fixed!(foil_icon_apps), c"Apps", go(S_APPS));
const SETTINGS: Row = row(fixed!(foil_icon_slide), c"Settings", go(S_SET));
/// The home, the five of the round device's menu in the same pictures, and the media. The store stands between
/// what it fills. The home of Home Assistant is among them once it was connected in the settings.
static WITH_HOUSE: [Row; 8] = [HOME, TALK, HOUSE, APPS, SHOP, GAMES, MEDIA, SETTINGS];
static WITHOUT: [Row; 7] = [HOME, TALK, APPS, SHOP, GAMES, MEDIA, SETTINGS];
fn has_house() -> bool {
    unsafe { foil_ha_has_token() }
}
pub fn dock() -> &'static [Row] {
    if has_house() { &WITH_HOUSE } else { &WITHOUT }
}
/// Which place of the dock a screen belongs to.
fn place_of(s: screen_t) -> Option<usize> {
    let further = has_house() as usize;
    Some(match s {
        S_MENU => 0,
        S_APP if unsafe { ui_app_talking() } => 1,
        S_APP if unsafe { ui_app_housing() } => if crate::house::is_place() { 2 } else { 6 + further },
        S_STORE | S_SHOP | S_ITEM => 3 + further,
        S_DETAIL if unsafe { ui_detail_tool() } => 2 + further,
        S_PAUSE if unsafe { ui_played_tool() } => 2 + further,
        S_HOME | S_DETAIL | S_SAVES | S_PAUSE => 4 + further,
        S_APP if unsafe { ui_app_playing() } => 5 + further,
        S_APP if unsafe { ui_app_setting() } => 6 + further,
        S_APPS | S_APP => 2 + further,
        S_KEYS => return KEYS_OF.get(),
        _ => 6 + further,
    })
}
/// The place one was at when the keyboard came: it belongs to whoever asked.
static KEYS_OF: Kept<Option<usize>> = Kept::new(None);

/// Three fingers went sideways: on to the next of them.
#[no_mangle]
extern "C" fn ui_tab_dock_step(by: i32) {
    let at = place_of(unsafe { ui_now() }).unwrap_or(0) as i32 + by;
    if let Some(row) = usize::try_from(at).ok().and_then(|i| dock().get(i)) {
        unsafe { ui_do(row.to.0) };
    }
}

/// Has it the dock beside it?
fn framed(s: screen_t) -> bool {
    !matches!(s, S_NONE | S_PLAY | S_CLOCK | S_TOUCH)
}
/// One of the places the dock itself leads to: a step back from there is home.
fn is_place(s: screen_t) -> bool {
    matches!(s, S_STORE | S_HOME | S_APPS | S_SET) || (s == S_APP && unsafe { ui_app_talking() || ui_app_playing() || (ui_app_housing() && crate::house::is_place()) })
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
    crate::locks::forget();
    crate::when::forget();
    crate::house::forget();
    juke::forget();
    store::forget();
    game::forget();
    music::forget();
    crate::radio::forget();
    crate::voice::forget();
    let tall = is_tall();
    let page_x = if framed(s) && s != S_MENU && !tall { PAGE } else { 0 };
    let page_w = w - page_x;
    let page_h = if framed(s) && tall { h - DOCK_ROOM } else { h };
    let side = w.min(h);
    set_stage(ui_t { page_x, page_w, page_h, top: s == S_MENU || is_place(s), stage: side, x: (page_w - side) / 2, y: (page_h - side) / 2, ..stage() });
    if page_x != 0 {
        // Whatever is put on the screen counts from the page: the dock stands in the margin.
        unsafe { lv_obj_set_style_pad_left(stage().root, page_x, 0) };
    }
    if matches!(s, S_MENU | S_HOME) {
        page_stage();
    }
}

/// After it: the dock.
#[no_mangle]
extern "C" fn ui_tab_shell(s: screen_t) {
    if !framed(s) || s == S_MENU {
        return KEYS_OF.set(None); // the home puts it in itself
    }
    let was = stage();
    set_stage(ui_t { stage: BASE, x: 0, y: 0, ..was });
    let place = place_of(s);
    KEYS_OF.set(place);
    home::draw_dock(place);
    set_stage(was);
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
        true => Text::new().num(if unsafe { foil_settings.ampm } { (now.hour as i32 + 11) % 12 + 1 } else { now.hour as i32 }, 1).add(b":").num(now.minute as i32, 2),
        false => Text::new().add(b"--:--"),
    }
}
