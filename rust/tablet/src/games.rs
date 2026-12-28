//! The games on this device: what the home shows of them, and their own page.

use core::ffi::{c_char, CStr};

use crate::c::*;
use crate::frame::{is_tall, BODY, EDGE, TOP};
use crate::home::{Do, GAP};
use crate::lv::*;
use crate::{juke, parts};


static PAGE: Kept<i32> = Kept::new(0);
/// Side by side in an arch, or all of them in rows.
static ALL: Kept<bool> = Kept::new(false);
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

pub fn count() -> i32 {
    unsafe { foil_game_count }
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
    all().find(Game::was_last).or_else(|| all().next())
}

#[no_mangle]
extern "C" fn ui_tab_games() {
    if !ALL.get() || count() == 0 {
        return juke::draw();
    }
    parts::page(c"My games", Some(count()));
    let (t, root) = (theme(), Obj::root());
    // How many in a row and one over the other, and from one to the next.
    let (across, down, pitch, step) = if is_tall() { (3, 3, 182, 270) } else { (5, 2, 175, 250) };
    let (per_page, side) = (across * down, pitch - GAP);
    let pages = (count() + per_page - 1) / per_page;
    let page = PAGE.get().clamp(0, (pages - 1).max(0));
    PAGE.set(page);
    let turn = root.row(8);
    parts::turner(turn, page, pages, |to| Do::Page.action(to));
    parts::round(turn, fixed!(foil_icon_view), Some(Do::Grid.action(0)));
    parts::round(turn, fixed!(foil_icon_save), Some(go(S_SAVES)));
    parts::corner(turn, stage().page_w - EDGE, TOP);
    for (n, g) in (0..per_page).zip(all().skip((page * per_page) as usize)) {
        let (x, y) = (EDGE + 13 + n % across * pitch, BODY + n / across * step);
        g.cover_key(root, x, y, side);
        root.own_line(g.name(), plain(), t.ink, x, y + side + 8, side);
        let (words, color) = if g.has_save() { (word(c"Saves").as_ptr(), t.good) } else { (unsafe { ui_system_words(g.at) }, t.quiet) };
        root.line(words, plain(), color, x, y + side + 32, side);
    }
}

/// Is it the one that waits behind the menu?
pub fn waits(at: i32) -> bool {
    unsafe { foil_play_state() == FOIL_PLAY_PAUSED && all().nth(at as usize).is_some_and(|g| g.was_last()) }
}
