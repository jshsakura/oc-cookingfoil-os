//! The page of one game, on this device or in the store: its cover and who made it on the left, what
//! can be done with it and what it is about on the right.

use core::ffi::{c_char, CStr};

use crate::c::*;
use crate::frame::{is_tall, page_stage, EDGE, TOP};
use crate::games::{self, cover, Game};
use crate::lv::*;
use crate::parts::{self, Look};
use crate::store::as_game;
use crate::text::Text;

const COVER: i32 = 264;
const PAD: i32 = 16;
const LEFT_W: i32 = COVER + 2 * PAD;
/// The cover lies under the key back, and how high its card is where it stands over the others.
const COVER_Y: i32 = TOP + 62;
const LEFT_H: i32 = 62 + COVER + PAD;
const FACT_TALL: i32 = 32;
/// From the top of the card with the keys to them, and to what it is about.
const GLANCE_DOWN: i32 = 62;
const KEYS_DOWN: i32 = 112;
const WORDS_DOWN: i32 = 174 + 12;
/// Where the cards of what can be done begin: right of the cover, or under it.
fn beside() -> (i32, i32) {
    if is_tall() { (EDGE, TOP + LEFT_H + 12) } else { (EDGE + LEFT_W + 12, TOP) }
}
fn words_y() -> i32 {
    beside().1 + WORDS_DOWN
}
const BAR: i32 = 280;

/// What can change while the page stands.
#[derive(Clone, Copy)]
struct Shown {
    about: i32,
    art: i32,
    item: i32,
    bar: Obj,
    percent: Obj,
    is_moving: bool,
    /// How wide the bar is when it is all here.
    room: i32,
}
const NOTHING: Shown = Shown { about: 0, art: 0, item: -1, bar: Obj::NONE, percent: Obj::NONE, is_moving: false, room: BAR };
static SHOWN: Kept<Shown> = Kept::new(NOTHING);
/// The one that was seen arriving on this page: that it is done is said once.
static WATCHED: Kept<i32> = Kept::new(-1);
static ABOUT: Kept<foil_about_t> = Kept::new(unsafe { core::mem::zeroed() });

pub fn forget() {
    SHOWN.set(NOTHING);
}
pub fn left() {
    WATCHED.set(-1);
}

fn is_same(a: &[c_char], b: &[c_char]) -> bool {
    let lower = |c: &c_char| (*c as u8).to_ascii_lowercase();
    let ends = |c: &u8| *c != 0;
    a.iter().map(lower).take_while(ends).eq(b.iter().map(lower).take_while(ends))
}

/// What is asked for, and whether the rest of it is still on its way.
fn read_about(g: &foil_game_t, id: *const c_char) -> (&'static mut foil_about_t, bool) {
    unsafe {
        foil_about_open(g.file.as_ptr(), id, g.name.as_ptr());
        let waiting = foil_about_read(ABOUT.at());
        (&mut *ABOUT.at(), waiting)
    }
}

fn released(date: i32) -> Text<16> {
    let (year, month, day) = (date / 10000, date / 100 % 100, date % 100);
    let year = Text::new().num(year, 1);
    if month > 0 && day > 0 { year.add(b".").num(month, 1).add(b".").num(day, 1) } else { year }
}

/// The cover, and under it who, when and what kind.
fn draw_left(g: &foil_game_t, about: &foil_about_t) {
    let (t, root) = (theme(), Obj::root());
    cover(root, g, EDGE + PAD, COVER_Y, COVER, 120).0.unflag(LV_OBJ_FLAG_CLICKABLE);
    let date = released(about.released);
    let players = Text::<24>::new().form(word(c"%dP"), Text::<16>::new().num(about.players, 1).bytes());
    let facts: [(&CStr, *const c_char, bool); 6] = [
        (c"Genre", about.genres.as_ptr(), about.genres[0] != 0),
        (c"Made by", about.developer.as_ptr(), about.developer[0] != 0),
        (c"Released", date.as_ptr(), about.released != 0),
        (c"Players", players.as_ptr(), about.players != 0),
        (c"Version", about.version.as_ptr(), about.version[0] != 0),
        (c"Chip", about.chip.as_ptr(), about.chip[0] != 0),
    ];
    let (x, top, step, room) = if is_tall() {
        let x = EDGE + PAD + COVER + 24;
        (x, COVER_Y + 12, 42, stage().page_w - EDGE - PAD - x)
    } else {
        (EDGE + PAD + 4, COVER_Y + COVER + 14, FACT_TALL, COVER - 8)
    };
    // As far in as the longest of the names, whatever the language.
    let named = facts.iter().filter(|f| f.2).map(|f| unsafe { ui_text_width(word(f.0).as_ptr(), plain()) }).max().unwrap_or(0).max(64) + 12;
    for (i, (name, value, _)) in (0..).zip(facts.iter().filter(|f| f.2)) {
        let y = top + i * step;
        root.text(name, plain(), t.quiet).pos(x, y);
        root.own_line(*value, plain(), t.ink, x + named, y, room - named); // the hub's words, or ours already said
    }
}

/// The three cards of the page, and from here on the colours of what lies on them.
fn lay_cards() {
    let (t, root, page) = (theme(), Obj::root(), stage());
    let (x, top) = beside();
    let wide = page.page_w - x - EDGE;
    let cover = if is_tall() { (wide, LEFT_H) } else { (LEFT_W, page.page_h - 2 * TOP) };
    root.plate(EDGE, TOP, cover.0, cover.1, t.card, CARD);
    root.plate(x, top, wide, WORDS_DOWN - 12, t.card, CARD);
    root.plate(x, words_y(), wide, page.page_h - words_y() - TOP, t.card, CARD);
    unsafe { ui_on_card() };
}

fn draw_glance(g: &foil_game_t, about: &foil_about_t, is_saved: bool) {
    let t = theme();
    let row = Obj::root().row(12).pos(beside().0 + 22, beside().1 + GLANCE_DOWN);
    unsafe { ui_chip(row.0, ui_system_words(g), t.card, t.ink) };
    if about.rating > 0 {
        let stars = row.row(6);
        stars.icon(fixed!(foil_icon_star), GOLD);
        stars.text_at(Text::<16>::new().num(about.rating / 10, 1).add(b".").num(about.rating % 10, 1).as_ptr(), bold(20), t.ink);
    }
    let mut size = [0 as c_char; 24];
    unsafe { ui_size_words(g.size as u64, size.as_mut_ptr(), size.len() as i32) };
    row.text_at(size.as_ptr(), plain(), t.quiet);
    if is_saved {
        row.text(c"Saves", plain(), t.good);
    }
}

fn keys() -> Obj {
    Obj::root().row(12).pos(beside().0 + 22, beside().1 + KEYS_DOWN)
}

/// Deleting asks first, and says what happens to the saves.
/// `update` when the hub has it newer; the saves stay.
fn draw_own_keys(index: i32, is_armed: bool, is_saved: bool, update: Option<Action>) {
    let row = keys();
    if !is_armed {
        if let Some(update) = update {
            parts::pill(row, Some(fixed!(foil_icon_again)), c"Update", Look::Main, update);
        }
        let start = if is_saved { c"Continue" } else { c"Play" };
        parts::pill(row, Some(fixed!(foil_icon_play)), start, if update.is_some() { Look::Plain } else { Look::Main }, act(A_PLAY, index));
        parts::round(row, fixed!(foil_icon_trash), Some(act(A_DELETE, index)));
        return;
    }
    let ask = if is_saved { c"You can keep the save" } else { c"This deletes the game from the device" };
    if !is_tall() {
        row.text(ask, plain(), ALERT); // on a glass that stands the keys take the whole row, and say it
    }
    let only = if is_saved { c"Game only" } else { c"Delete" };
    parts::pill(row, None, only, Look::Plain, act(A_ERASE, index * 2));
    if is_saved {
        parts::pill(row, None, c"Save too", Look::Plain, act(A_ERASE, index * 2 + 1));
    }
    parts::pill(row, None, c"Cancel", Look::Plain, act(A_DELETE, index));
}

/// Getting it, or moving it: the bar and the number, which the tick moves.
fn draw_progress(is_moving: bool) -> (Obj, Obj) {
    let t = theme();
    let row = keys();
    let track = row.plate(0, 0, BAR, 12, t.line, PILL);
    let bar = track.plate(0, 0, 12, 12, accent(), PILL);
    let percent = row.text(c"", bold(20), t.ink);
    if is_moving {
        row.text(c"Moving", plain(), t.quiet);
    } else {
        parts::pill(row, Some(fixed!(foil_icon_stop)), c"Cancel", Look::Plain, act(A_CANCEL, 0));
    }
    (bar, percent)
}

fn set_progress(shown: &Shown) {
    let percent = unsafe { if shown.is_moving { foil_carry_percent() } else { foil_store_progress() } }.clamp(0, 100);
    unsafe { lv_obj_set_width(shown.bar.0, (shown.room * percent / 100).max(12)) };
    shown.percent.words(Text::<16>::new().num(percent, 1).add(b"%").as_ptr());
}

/// What it is about, in a box of its own that scrolls.
fn draw_words(about: &foil_about_t, is_waiting: bool) {
    let t = theme();
    let (words, color) = if about.text[0] != 0 {
        (about.text.as_ptr(), t.ink)
    } else if is_waiting {
        (c"Getting the game's details".as_ptr(), t.quiet)
    } else {
        (c"No details saved yet".as_ptr(), t.quiet)
    };
    let (x, y) = (beside().0, words_y());
    let wide = stage().page_w - x - EDGE;
    let b = Obj::root().plate(x, y, wide, stage().page_h - y - TOP, t.paper, CARD);
    b.flag(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    let text = b.text_at(words, plain(), color).pos(26, 24);
    unsafe {
        lv_obj_set_scroll_dir(b.0, LV_DIR_VER);
        lv_obj_set_scrollbar_mode(b.0, LV_SCROLLBAR_MODE_OFF);
        lv_obj_set_width(text.0, wide - 52);
        lv_obj_set_style_text_line_space(text.0, 8, 0);
        lv_obj_set_style_pad_bottom(text.0, 24, 0);
    }
}

fn is_card_in() -> bool {
    unsafe { port_card() == PORT_CARD_IN }
}

/// Where it lies, and the key that takes it to the other place. Beside its name.
const MOVE_W: i32 = 210;
fn draw_move(g: &foil_game_t, index: i32) {
    if !is_card_in() {
        return;
    }
    let row = Obj::root().row(0).align(LV_ALIGN_TOP_RIGHT, -EDGE - 22, beside().1 + 12);
    parts::pill(row, None, if g.card { c"Move to built-in" } else { c"Move to SD card" }, Look::Plain, act(A_CARRY, index));
}

/// Where the one that is got goes: this one alone. Where all go is said in the settings.
fn draw_choice(row: Obj) {
    if !is_card_in() {
        return;
    }
    let now = unsafe { ui_item_place() };
    for (n, name) in [(1, c"Built-in"), (2, c"SD card")] {
        parts::pill(row, None, name, if now == n { Look::Chosen } else { Look::Plain }, act(A_PUT, n));
    }
}

/// `spare`: what is kept free of it on the right.
fn draw_name(g: &foil_game_t, spare: i32) {
    lay_cards();
    let (x, y) = beside();
    Obj::root().own_line(g.name.as_ptr(), bold(26), theme().ink, x + 22, y + 18, stage().page_w - x - EDGE - 44 - spare);
}

/// `index` in the library, or -1 and `item` in the store's list. `armed` is the one about to be deleted.
#[no_mangle]
extern "C" fn ui_tab_game(index: i32, item: i32, armed: i32) {
    page_stage();
    let mut shown = unsafe { Shown { about: foil_about_seen(), art: foil_art_arrivals(), item, ..NOTHING } };
    if index >= 0 {
        let Some(own) = games::all().nth(index as usize) else { return unsafe { ui_go(S_HOME) } };
        let (about, is_waiting) = read_about(own.at, c"".as_ptr());
        draw_name(own.at, if is_card_in() { MOVE_W } else { 0 });
        draw_left(own.at, about);
        draw_glance(own.at, about, own.has_save());
        let update = unsafe { foil_store_app_newer(own.at.file.as_ptr()) }.then(|| act(A_UPGRADE, index));
        if unsafe { foil_carry_is(own.at.file.as_ptr()) } {
            shown.is_moving = true;
            (shown.bar, shown.percent) = draw_progress(true);
            set_progress(&shown);
        } else {
            draw_own_keys(index, armed == index, own.has_save(), update);
            draw_move(own.at, index);
        }
        draw_words(about, is_waiting);
        return SHOWN.set(shown);
    }
    let is_ready = item >= 0 && unsafe { foil_store_state() } == FOIL_STORE_READY;
    let Some(it) = (if is_ready { unsafe { foil_store_item(item).as_ref() } } else { None }) else {
        return unsafe { ui_go(S_STORE) };
    };
    let g = as_game(it);
    let (about, is_waiting) = read_about(&g, it.id.as_ptr());
    if it.kind as u32 == FOIL_KIND_SONG {
        let it = *it;
        if let Some(moving) = crate::songs::draw(item, &it, about.developer.as_ptr(), armed == item) {
            (shown.bar, shown.percent, shown.room) = (moving.bar, moving.percent, moving.room);
            set_progress(&shown);
        }
        return SHOWN.set(shown);
    }
    fill_from_list(about, it);
    let own: Option<Game> = games::all().find(|own| is_same(&own.at.file, &g.file));
    let is_saved = own.is_some_and(|own| own.has_save());
    unsafe {
        if !foil_art_has(g.file.as_ptr()) {
            foil_art_want(g.file.as_ptr(), it.id.as_ptr());
        }
    }
    draw_name(&g, 0);
    draw_left(&g, about);
    draw_glance(&g, about, is_saved);
    if unsafe { foil_store_getting() } == item {
        WATCHED.set(item);
        (shown.bar, shown.percent) = draw_progress(false);
        set_progress(&shown);
    } else if let Some(own) = own {
        let update = it.newer.then(|| act(A_GET, item));
        let rest = unsafe { it.newer && foil_store_next_newer(foil_store_next_newer(0) + 1) >= 0 };
        draw_own_keys(own.index, armed == own.index, is_saved, update);
        if rest && armed != own.index {
            // Beside the size and the kind, where the row has room to spare on both glasses.
            let all = Obj::root().row(0).align(LV_ALIGN_TOP_RIGHT, -EDGE - 22, beside().1 + GLANCE_DOWN - 8);
            parts::pill(all, None, c"Update all apps", Look::Plain, act(A_UPGRADE, UI_ALL_APPS as i32));
        }
        if WATCHED.get() == item && armed != own.index {
            Obj::root().text(c"Download complete", plain(), theme().good).align(LV_ALIGN_TOP_RIGHT, -EDGE - 22, beside().1 + if is_tall() { GLANCE_DOWN + 2 } else { KEYS_DOWN + 10 });
        }
    } else {
        let row = keys();
        parts::pill(row, Some(fixed!(foil_icon_down)), c"Get", Look::Main, act(A_GET, item));
        draw_choice(row);
    }
    draw_words(about, is_waiting);
    SHOWN.set(shown);
}

/// The list already knew this much.
fn fill_from_list(about: &mut foil_about_t, it: &foil_store_item_t) {
    if about.rating == 0 {
        about.rating = it.rating as i32;
    }
    if about.players == 0 {
        about.players = it.players as i32;
    }
    if about.released == 0 {
        about.released = it.year as i32 * 10000;
    }
}

/// True when something the page shows has changed. What only moves is moved here.
#[no_mangle]
extern "C" fn ui_tab_game_stale() -> bool {
    let shown = SHOWN.get();
    if !shown.bar.is_none() && (shown.is_moving || unsafe { foil_store_getting() } == shown.item) {
        set_progress(&shown);
    }
    unsafe { foil_about_seen() != shown.about || (shown.item >= 0 && foil_art_arrivals() != shown.art) }
}
