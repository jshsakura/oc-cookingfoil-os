//! The games on this device: what the home shows of them, and their own page.

use core::ffi::{c_char, CStr};

use crate::c::*;
use crate::frame::{is_tall, BODY, EDGE, TOP};
use crate::home::{Do, GAP};
use crate::lv::*;
use crate::parts::Segment;
use crate::store::{GAMES, SYSTEMS};
use crate::{juke, parts};


static PAGE: Kept<i32> = Kept::new(0);
/// Side by side in an arch, or all of them in rows.
static ALL: Kept<bool> = Kept::new(true);
pub fn show_all(yes: bool) {
    ALL.set(yes);
}
pub fn turn_to(page: i32) {
    PAGE.set(page);
}

#[derive(Clone, Copy)]
pub struct Game {
    pub index: i32,
    pub at: &'static foil_game_t,
}

/// The games. The apps the store brought stand behind them in the list and are the apps' page's (apps.rs).
pub fn count() -> i32 {
    unsafe { foil_game_count - foil_tool_count }
}
/// Everything that is here to be started, the games and behind them the apps: what is asked for by its place or its file.
pub fn every() -> impl Iterator<Item = Game> + Clone {
    (0..unsafe { foil_game_count }).map(|index| Game { index, at: unsafe { &*(&raw const foil_games).cast::<foil_game_t>().add(index as usize) } })
}
/// The library changes only on the thread that runs LVGL.
pub fn all() -> impl Iterator<Item = Game> + Clone {
    (0..count()).map(|index| Game { index, at: unsafe { &*(&raw const foil_games).cast::<foil_game_t>().add(index as usize) } })
}

/// A cover filed under `file`, or the first letter of the name until there is one.
pub fn cover(parent: Obj, game: &foil_game_t, x: i32, y: i32, size: i32, letter: i32) -> (Obj, bool) {
    unsafe {
        let tile = ui_tile(parent.0, game, x, y, size, letter);
        (Obj(tile), ui_tile_art(tile, game.file.as_ptr()))
    }
}

impl Game {
    pub fn name(&self) -> *const c_char {
        self.at.name.as_ptr()
    }
    pub fn was_last(&self) -> bool {
        unsafe { CStr::from_ptr(self.at.file.as_ptr()) == CStr::from_ptr((&raw const foil_settings.last).cast()) }
    }
    pub fn has_save(&self) -> bool {
        unsafe { foil_game_has_save(self.at) }
    }
    /// The cover as a key to the game's page.
    pub fn cover_key(&self, parent: Obj, x: i32, y: i32, size: i32) -> Obj {
        let down = shade(unsafe { ui_tile_color(self.name()) }, 85);
        cover(parent, self.at, x, y, size, 54).0.press(down, act(A_DETAIL, self.index))
    }
}

/// The one to go on with: played last, else the first there is.
pub fn last() -> Option<Game> {
    // An app that was the last thing open is still what goes on from here, though it is no game.
    every().find(Game::was_last).or_else(|| all().next())
}

/// Which system is looked at, by its place in the store's list; 0 is all of them.
static SYSTEM: Kept<usize> = Kept::new(0);
pub fn pick_system(at: usize) {
    SYSTEM.set(at);
    PAGE.set(0);
}
fn is_of(g: &Game, at: usize) -> bool {
    at == 0 || SYSTEMS.get(at).is_some_and(|s| unsafe { ui_is_like(g.at, s.file.as_ptr()) })
}

#[no_mangle]
extern "C" fn ui_tab_games() {
    if !ALL.get() || count() == 0 {
        return juke::draw();
    }
    unsafe { ui_page_card() };
    let (t, root) = (theme(), Obj::root());
    // The systems there are games of, as in the store; the one that was looked at may have lost its last.
    let has = |at: usize| all().any(|g| is_of(&g, at));
    if !has(SYSTEM.get()) {
        SYSTEM.set(0);
    }
    let system = SYSTEM.get();
    let shown = || all().filter(move |g| is_of(g, system));
    let count = shown().count() as i32;
    // How many in a row and one over the other, and from one to the next.
    let (across, down, pitch, step) = if is_tall() { (3, 3, 182, 270) } else { (5, 2, 175, 250) };
    let (per_page, side) = (across * down, pitch - GAP);
    let pages = (count + per_page - 1) / per_page;
    let page = PAGE.get().clamp(0, (pages - 1).max(0));
    PAGE.set(page);
    let turn = root.row(8);
    parts::turner(turn, page, pages, |to| Do::Page.action(to));
    parts::round(turn, fixed!(foil_icon_view), Some(Do::Grid.action(0)));
    parts::round(turn, fixed!(foil_icon_save), Some(go(S_SAVES)));
    parts::corner(turn, stage().page_w - EDGE, TOP);
    let taken = unsafe {
        lv_obj_update_layout(turn.0);
        lv_obj_get_width(turn.0)
    };
    let everything = Segment { image: fixed!(foil_icon_games), name: c"My games", is_chosen: system == 0, is_picture: false, action: Do::GameSystem.action(0) };
    let others = SYSTEMS.iter().enumerate().skip(GAMES).filter(|&(at, _)| has(at)).map(|(at, s)| Segment {
        image: s.image,
        name: s.name,
        is_chosen: at == system,
        is_picture: true,
        action: Do::GameSystem.action(at as i32),
    });
    let x = EDGE + 10;
    parts::strip(x, TOP + 6, stage().page_w - x - EDGE - parts::KEYS_IN - taken - 12, core::iter::once(everything).chain(others));
    for (n, g) in (0..per_page).zip(shown().skip((page * per_page) as usize)) {
        let (x, y) = (EDGE + 13 + n % across * pitch, BODY + n / across * step);
        g.cover_key(root, x, y, side);
        root.own_line(g.name(), plain(), t.ink, x, y + side + 8, side);
        let (words, color) = if g.has_save() { (word(c"Saves").as_ptr(), t.good) } else { (unsafe { ui_system_words(g.at) }, t.quiet) };
        root.line(words, plain(), color, x, y + side + 32, side);
    }
}

/// Is it the one that waits behind the menu?
pub fn waits(at: i32) -> bool {
    unsafe { foil_play_state() == FOIL_PLAY_PAUSED && every().nth(at as usize).is_some_and(|g| g.was_last()) }
}
