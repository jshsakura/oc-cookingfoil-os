//! The games on this device: what the home shows of them, and their own page.

use core::ffi::{c_char, CStr};

use crate::c::*;
use crate::frame::EDGE;
use crate::home::{Do, GAP};
use crate::lv::*;
use crate::{juke, parts};

const ACROSS: i32 = 5;
const PER_PAGE: i32 = 2 * ACROSS;
const PITCH_X: i32 = 180;
const COVER: i32 = PITCH_X - GAP;
const COVER_PITCH: i32 = 240;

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
    let (t, root) = (theme(), Obj::root());
    let pages = (count() + PER_PAGE - 1) / PER_PAGE;
    let page = PAGE.get().clamp(0, (pages - 1).max(0));
    PAGE.set(page);
    parts::title(c"내 게임", Some(count()));
    let turn = root.row(10);
    parts::turner(turn, page, pages, |to| Do::Page.action(to));
    parts::round(turn, fixed!(foil_icon_view), Some(Do::Grid.action(0)));
    turn.align(LV_ALIGN_TOP_RIGHT, -EDGE, 14);
    for (n, g) in (0..PER_PAGE).zip(all().skip((page * PER_PAGE) as usize)) {
        let (x, y) = (EDGE + n % ACROSS * PITCH_X, 80 + n / ACROSS * COVER_PITCH);
        g.cover_key(root, x, y, COVER);
        root.line(g.name(), plain(), t.ink, x, y + COVER + 8, COVER);
        let (words, color) = if g.has_save() { (word(c"세이브").as_ptr(), t.good) } else { (unsafe { ui_system_words(g.at) }, t.quiet) };
        root.line(words, plain(), color, x, y + COVER + 32, COVER);
    }
}
