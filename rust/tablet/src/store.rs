//! The store on one page: which system, in what order, and two rows of covers at a time.
//!
//! The list itself is kept by core/hub_store.c. Only what is on the glass is asked for as a picture,
//! and a picture that lands is laid on its own tile: the page is not drawn again for it.

use core::ffi::{c_char, CStr};

use crate::c::*;
use crate::frame::{is_tall, page_stage, EDGE, TOP};
use crate::games::cover;
use crate::home::{Do, GAP};
use crate::lv::*;
use crate::parts::{self, Look, Segment};
use crate::text::Text;

/// Two rows of six, or three of four.
const PER_PAGE: usize = 12;
const LEFT: i32 = EDGE + 13;
struct Shelf {
    across: i32,
    cover: i32,
    pitch: i32,
    step: i32,
    top: i32,
}
impl Shelf {
    fn place(&self, slot: i32) -> (i32, i32) {
        (LEFT + slot % self.across * self.pitch, self.top + slot / self.across * self.step)
    }
}
fn shelf() -> Shelf {
    let (across, step, top) = if is_tall() { (4, 244, 94 + HEAD_2) } else { (6, 244, 92) };
    let (step, top) = match (has_kinds(), is_tall()) {
        (true, true) => (step, top + KINDS),
        (true, false) => (222, top + KINDS - 6),
        _ => (step, top),
    };
    let pitch = (stage().page_w - 2 * LEFT + GAP) / across;
    Shelf { across, cover: pitch - GAP, pitch, step, top }
}
/// The second line of the head, on a glass that stands.
const HEAD_2: i32 = 64;
/// The line under the head by which the apps are told apart.
const KINDS: i32 = 50;
const EVERYTHING: &CStr = c"*";
/// Its songs are no games: no engine runs them, and they are looked through by themselves.
const MUSIC: &CStr = c"music";
/// The apps, which are every .foil. No kind of file for the games on the device to have a part for.
const APPS: &CStr = c"apps";
fn is_apps(id: &CStr) -> bool {
    id == APPS
}
/// What they are for, in the order of foil_shelf_t.
const FOR: [&CStr; 5] = [c"Education", c"Pets", c"Explore", c"Media", c"Daily life"];
const ANY: u8 = u8::MAX;
/// What a press of Do::StoreSystem adds to one of those, ANY being the last.
const KIND: i32 = 100;
/// The first that has games: the store opens there.
pub const GAMES: usize = 2;

pub struct System {
    id: &'static CStr,
    pub name: &'static CStr,
    pub image: Fixed,
    /// A name such as its files have: a device without the engine for them does not show it.
    pub file: &'static CStr,
}
unsafe impl Sync for System {}
const fn system(id: &'static CStr, name: &'static CStr, image: Fixed, file: &'static CStr) -> System {
    System { id, name, image, file }
}
/// What the hub can hold that this device can run.
pub static SYSTEMS: [System; 12] = [
    system(MUSIC, c"Music", fixed!(foil_sys_music), c""),
    system(APPS, c"Apps", fixed!(foil_sys_apps), c""),
    system(c"gb", c"Game Boy", fixed!(foil_sys_gb), c"a.gb"),
    system(c"gbc", c"Game Boy Color", fixed!(foil_sys_gbc), c"a.gbc"),
    system(c"gba", c"Game Boy Advance", fixed!(foil_sys_gba), c"a.gba"),
    system(c"nes", c"NES", fixed!(foil_sys_nes), c"a.nes"),
    system(c"snes", c"Super NES", fixed!(foil_sys_snes), c"a.sfc"),
    system(c"sms", c"Master System", fixed!(foil_sys_sms), c"a.sms"),
    system(c"gg", c"Game Gear", fixed!(foil_sys_gg), c"a.gg"),
    system(c"pce", c"PC Engine", fixed!(foil_sys_pce), c"a.pce"),
    system(c"lynx", c"Atari Lynx", fixed!(foil_sys_lynx), c"a.lnx"),
    system(c"brew", c"WASM-4", fixed!(foil_sys_w4), c"a.wasm"),
];
struct Order {
    by: foil_order_t,
    name: &'static CStr,
    image: Fixed,
}
unsafe impl Sync for Order {}
/// Everything is always there; this is only what comes first.
static ORDERS: [Order; 2] = [
    Order { by: FOIL_BY_NAME, name: c"By name", image: fixed!(foil_icon_bars) },
    Order { by: FOIL_BY_AGE, name: c"Newest first", image: fixed!(foil_icon_clock) },
];

/// What the person chose. It outlives the page.
#[derive(Clone, Copy)]
struct Choice {
    system: usize,
    order: foil_order_t,
    page: i32,
    /// Of the apps, which are looked at.
    kind: u8,
}
static CHOICE: Kept<Choice> = Kept::new(Choice { system: GAMES, order: FOIL_BY_NAME, page: 0, kind: ANY });

/// One game on the glass, and what about it can still change.
#[derive(Clone, Copy)]
struct Card {
    item: i32,
    tile: Obj,
    note: Obj,
    wants_art: bool,
}
const NO_CARD: Card = Card { item: -1, tile: Obj::NONE, note: Obj::NONE, wants_art: false };
#[derive(Clone, Copy)]
struct Shown {
    cards: [Card; PER_PAGE],
    art: i32,
    progress: i32,
}
const NOTHING: Shown = Shown { cards: [NO_CARD; PER_PAGE], art: 0, progress: -1 };
static SHOWN: Kept<Shown> = Kept::new(NOTHING);

pub fn forget() {
    SHOWN.set(NOTHING);
}

/// The text a C function points at.
fn told(words: *const c_char) -> &'static CStr {
    unsafe { CStr::from_ptr(words) }
}
fn query() -> &'static CStr {
    told(unsafe { foil_store_query() })
}
fn chosen() -> &'static System {
    SYSTEMS.get(CHOICE.get().system).unwrap_or(&SYSTEMS[GAMES])
}

/// The apps are told apart by what they are for, but not among what a search found.
fn has_kinds() -> bool {
    is_apps(chosen().id) && query().is_empty()
}
/// Where in the list that is held those are that are looked at.
fn looked_at(count: i32) -> impl Iterator<Item = i32> + Clone {
    let kind = if has_kinds() { CHOICE.get().kind } else { ANY };
    (0..count).filter(move |at| kind == ANY || unsafe { foil_store_item(*at).as_ref() }.is_some_and(|it| it.shelf == kind))
}

fn is_music() -> bool {
    chosen().id == MUSIC
}

/// Is the list that is held the one that was chosen? A change waits for a game on its way.
fn is_right_list() -> bool {
    !query().is_empty() || unsafe { told(foil_store_system()) == chosen().id && foil_store_order() == CHOICE.get().order }
}

fn ask() {
    let (id, order) = (chosen().id.as_ptr(), CHOICE.get().order);
    unsafe {
        if order == FOIL_BY_NAME { foil_store_open(id, c"".as_ptr()) } else { foil_store_shelf(id, order) }
    }
}

pub fn pick_system(at: i32) {
    if at >= KIND {
        return CHOICE.set(Choice { kind: (at - KIND) as u8, page: 0, ..CHOICE.get() });
    }
    CHOICE.set(Choice { system: (at as usize).min(SYSTEMS.len() - 1), page: 0, kind: ANY, ..CHOICE.get() });
    ask();
}
/// The store as it is entered from the apps: on the shelf of those that are no games.
#[no_mangle]
extern "C" fn ui_store_tools() {
    pick_system(SYSTEMS.iter().position(|s| is_apps(s.id)).unwrap_or(GAMES) as i32);
}
/// The store as it is entered from the player.
pub fn open_music() {
    pick_system(0); // the songs come first
    unsafe { ui_go(S_STORE) };
}
pub fn pick_order(at: i32) {
    let order = ORDERS.get(at as usize).map_or(FOIL_BY_NAME, |o| o.by);
    CHOICE.set(Choice { order, page: 0, ..CHOICE.get() });
    ask();
}
pub fn turn_to(page: i32) {
    CHOICE.set(Choice { page, ..CHOICE.get() });
}

unsafe extern "C" fn found(text: *const c_char) {
    turn_to(0);
    if CStr::from_ptr(text).is_empty() {
        ask();
    } else {
        foil_store_open(if is_music() { MUSIC } else { EVERYTHING }.as_ptr(), text);
    }
    ui_go(S_STORE);
}
/// Looks through every system at once, or through the songs.
pub fn search() {
    unsafe {
        ui_keys_begin(c"Search".as_ptr(), foil_store_query(), Some(found));
        ui_go(S_KEYS);
    }
}

/// A list kept on the device can be looked through while the network is away or still on its way.
fn can_browse() -> bool {
    unsafe {
        foil_store_state() == FOIL_STORE_READY
            && foil_store_count() > 0
            && matches!(foil_wifi_state(), FOIL_WIFI_UP | FOIL_WIFI_JOINING | FOIL_WIFI_FAILED)
            && matches!(foil_hub_state(), FOIL_HUB_READY | FOIL_HUB_UNREACHABLE)
    }
}

/// All there is to choose, on one line: the machine, the order, the page and a name to look for.
fn draw_head(pages: i32) {
    let (root, choice, searching) = (Obj::root(), CHOICE.get(), !query().is_empty());
    // On two lines where one is too short: what is looked through, and under it how.
    let tall = is_tall();
    let right = root.row(8);
    if tall {
        let pages_row = root.row(8);
        parts::turner(pages_row, choice.page, pages, |to| Do::StorePage.action(to));
        parts::corner(pages_row, stage().page_w - EDGE, TOP + HEAD_2);
    } else {
        parts::turner(right, choice.page, pages, |to| Do::StorePage.action(to));
    }
    parts::round(right, fixed!(foil_icon_search), Some(Do::StoreSearch.action(0)));
    parts::corner(right, stage().page_w - EDGE, TOP);

    let (x, y) = (EDGE + 10, TOP + 6);
    let orders = root.row(12);
    if searching {
        parts::pill(orders, Some(fixed!(foil_icon_stop)), query(), Look::Chosen, Do::StoreSystem.action(choice.system as i32));
    } else {
        // One key: it says how they are ordered, and the next touch orders them the other way.
        let at = ORDERS.iter().position(|o| o.by == choice.order).unwrap_or(0);
        parts::pill(orders, Some(ORDERS[at].image), ORDERS[at].name, Look::Raised, Do::StoreOrder.action(((at + 1) % ORDERS.len()) as i32));
    }
    let wide = |o: Obj| unsafe {
        lv_obj_update_layout(o.0);
        lv_obj_get_width(o.0) + 12
    };
    let room = stage().page_w - x - EDGE - parts::KEYS_IN - wide(right) - if tall { 0 } else { wide(orders) };
    let systems = SYSTEMS.iter().enumerate().filter(|(_, s)| s.id == MUSIC || unsafe { ui_plays((if is_apps(s.id) { c"a.foil" } else { s.file }).as_ptr()) });
    let strip = parts::strip(x, y, room, systems.map(|(i, s)| Segment {
        image: s.image,
        name: s.name,
        is_chosen: !searching && i == choice.system,
        is_picture: true,
        action: Do::StoreSystem.action(i as i32),
    }));
    if tall { orders.pos(x, y + HEAD_2) } else { orders.pos(x + strip + 12, y + 4) };
}

/// One line of words: all of them, and what those that are there are for.
fn draw_kinds(count: i32) {
    let there = |kind: u8| (0..count).any(|at| unsafe { foil_store_item(at).as_ref() }.is_some_and(|it| it.shelf == kind));
    let wide = stage().page_w - LEFT - EDGE - parts::KEYS_IN;
    let line = Obj::root().plate(LEFT, 80 + if is_tall() { HEAD_2 } else { 0 }, wide, 46, theme().card, 0).opacity(0).flag(LV_OBJ_FLAG_SCROLLABLE);
    let row = line.row(8);
    let chosen = CHOICE.get().kind;
    let key = |name: &CStr, kind: u8| parts::pill(row, None, name, if kind == chosen { Look::Chosen } else { Look::Raised }, Do::StoreSystem.action(KIND + kind as i32));
    key(c"All", ANY);
    (0u8..).zip(FOR).filter(|(kind, _)| there(*kind)).for_each(|(kind, name)| key(name, kind));
    unsafe {
        lv_obj_set_scroll_dir(line.0, LV_DIR_HOR);
        lv_obj_set_scrollbar_mode(line.0, LV_SCROLLBAR_MODE_OFF);
        lv_obj_update_layout(line.0);
        if lv_obj_get_width(row.0) > wide {
            line.unflag(LV_OBJ_FLAG_GESTURE_BUBBLE);
        }
    }
}

/// The line under a name: how far it is, that it is here, or how large it is.
fn note(card: &Card, item: &foil_store_item_t) {
    let t = theme();
    let mut size = [0 as c_char; 24];
    unsafe {
        if card.item == foil_store_getting() {
            let percent = Text::<16>::new().num(foil_store_progress(), 1).add(b"%");
            card.note.ink(t.ink).words(percent.as_ptr());
        } else if item.newer {
            card.note.ink(accent()).words(word(c"Update").as_ptr());
        } else if item.have {
            card.note.ink(t.good).words(word(c"On device").as_ptr());
        } else {
            ui_size_words(item.size as u64, size.as_mut_ptr(), size.len() as i32);
            card.note.ink(t.quiet).words(size.as_ptr());
        }
    }
}

fn draw_card(slot: i32, at: i32, item: &foil_store_item_t) -> Card {
    let (root, t) = (Obj::root(), theme());
    let (shelf, side) = (shelf(), shelf().cover);
    let (x, y) = shelf.place(slot);
    let is_song = item.kind as u32 == FOIL_KIND_SONG;
    let (tile, has_art) = if is_song { crate::songs::sleeve(root, item, x, y, side) } else { cover(root, &as_game(item), x, y, side, 54) };
    tile.press(shade(unsafe { ui_tile_color(item.name.as_ptr()) }, 85), act(A_ITEM, at));
    if !has_art {
        unsafe { foil_art_want(item.file.as_ptr(), item.id.as_ptr()) };
    }
    root.own_line(item.name.as_ptr(), plain(), t.ink, x, y + side + 6, side);
    let words = root.line(c"".as_ptr(), plain(), t.quiet, x, y + side + 30, side);
    let card = Card { item: at, tile, note: words, wants_art: !has_art };
    note(&card, item);
    card
}

/// A game of the hub, in the form the covers and the names of systems are asked with.
pub fn as_game(item: &foil_store_item_t) -> foil_game_t {
    // An app is every .foil.
    let name = unsafe { CStr::from_ptr(item.file.as_ptr()) }.to_bytes();
    let tool = name.len() > 5 && name[name.len() - 5..].eq_ignore_ascii_case(b".foil");
    foil_game_t { name: item.name, file: item.file, system: item.system, size: item.size, card: false, tool, shelf: item.shelf }
}

/// Where the head ends and a card may begin.
fn head_foot() -> i32 {
    crate::frame::BODY + if is_tall() { HEAD_2 } else { 0 }
}

fn draw_empty(is_right: bool) {
    let state = unsafe { foil_store_state() };
    let again = Some((fixed!(foil_icon_again), c"Try again", act(A_REFRESH, 0)));
    let icon = fixed!(foil_icon_shop);
    if is_right && state == FOIL_STORE_FAILED {
        return parts::nothing(head_foot(), icon, c"The list did not arrive", unsafe { foil_hub_error() }, again);
    }
    if is_right && state == FOIL_STORE_READY {
        if !query().is_empty() {
            let none = if is_music() { c"No song by that name" } else if is_apps(chosen().id) { c"No app by that name" } else { c"No game by that name" };
            return parts::nothing(head_foot(), icon, none, c"Try another name".as_ptr(), None);
        }
        if is_music() {
            return parts::nothing(head_foot(), icon, c"No songs to get", c"The hub has no songs\nfor you yet".as_ptr(), again);
        }
        if is_apps(chosen().id) {
            return parts::nothing(head_foot(), icon, c"No apps to get", c"The hub has no apps\nfor you yet".as_ptr(), again);
        }
        return parts::nothing(head_foot(), icon, c"No games to get", c"Add Game Boy or custom\ngames on the hub".as_ptr(), again);
    }
    if !is_right && unsafe { foil_store_getting() } >= 0 {
        return parts::nothing(head_foot(), icon, c"Downloading", c"The list loads when\nthe download is done".as_ptr(), None);
    }
    // Where the covers will be, at their final size: nothing moves when they come.
    let (root, t, side) = (Obj::root(), theme(), shelf().cover);
    for slot in 0..PER_PAGE as i32 {
        let (x, y) = shelf().place(slot);
        root.plate(x, y, side, side, t.card, side / 6);
        root.plate(x, y + side + 14, side * 3 / 4, 12, t.card, PILL);
        root.plate(x, y + side + 40, side / 3, 12, t.card, PILL);
    }
    let page = stage();
    let ring = root.plate(0, 0, 64, 64, t.paper, PILL).align(LV_ALIGN_TOP_MID, 0, (page.page_h + head_foot()) / 2 - 32);
    unsafe { ui_spin(ring.icon(fixed!(foil_icon_again), t.ink).center().0) };
}

/// The hub gives homebrew and songs only to a device paired as what it is.
fn needs_repair() -> bool {
    query().is_empty() && (chosen().id == c"brew" || is_apps(chosen().id) || is_music()) && unsafe { foil_store_repair() }
}

#[no_mangle]
extern "C" fn ui_tab_store() {
    unsafe {
        if !is_right_list() {
            ask();
        } else if foil_store_state() == FOIL_STORE_IDLE && foil_wifi_state() == FOIL_WIFI_UP && foil_hub_state() == FOIL_HUB_READY {
            foil_store_refresh();
        }
        if !is_right_list() || !can_browse() {
            if foil_wifi_state() != FOIL_WIFI_UP {
                return ui_wifi_screen(c"Store".as_ptr());
            }
            if foil_hub_state() != FOIL_HUB_READY {
                return ui_hub_screen();
            }
        }
    }
    page_stage();
    unsafe { ui_page_card() };
    let right = is_right_list();
    if needs_repair() {
        draw_head(0);
        let pair = (fixed!(foil_icon_link), c"Connect again", act(A_PAIR, 1));
        return parts::nothing(head_foot(), fixed!(foil_icon_link), chosen().name, c"Pair with the hub once more\nto get homebrew".as_ptr(), Some(pair));
    }
    // Read before the covers are looked for: one that lands meanwhile still counts as new.
    let art = unsafe { foil_art_arrivals() };
    let count = if right && unsafe { foil_store_state() } == FOIL_STORE_READY { unsafe { foil_store_count() } } else { 0 };
    // The last of a kind may have gone from the hub.
    if count > 0 && looked_at(count).next().is_none() {
        CHOICE.set(Choice { kind: ANY, ..CHOICE.get() });
    }
    let all = looked_at(count);
    let pages = (all.clone().count() as i32 + PER_PAGE as i32 - 1) / PER_PAGE as i32;
    turn_to(CHOICE.get().page.clamp(0, (pages - 1).max(0)));
    draw_head(pages);
    if count == 0 {
        return draw_empty(right);
    }
    if has_kinds() {
        draw_kinds(count);
    }
    let first = CHOICE.get().page as usize * PER_PAGE;
    let mut cards = [NO_CARD; PER_PAGE];
    for (slot, (at, card)) in all.skip(first).zip(&mut cards).enumerate() {
        if let Some(item) = unsafe { foil_store_item(at).as_ref() } {
            *card = draw_card(slot as i32, at, item);
        }
    }
    SHOWN.set(Shown { cards, art, progress: unsafe { foil_store_progress() } });
}

/// Called all the time while the store is on the glass.
pub fn tick() {
    let mut shown = SHOWN.get();
    let (art, progress) = unsafe { (foil_art_arrivals(), foil_store_progress()) };
    if shown.art == art && shown.progress == progress {
        return;
    }
    for card in shown.cards.iter_mut().filter(|card| card.item >= 0) {
        let Some(item) = (unsafe { foil_store_item(card.item).as_ref() }) else { continue };
        if card.wants_art && shown.art != art {
            card.wants_art = !unsafe { ui_tile_art(card.tile.0, item.file.as_ptr()) };
        }
        if card.item == unsafe { foil_store_getting() } {
            note(card, item);
        }
    }
    (shown.art, shown.progress) = (art, progress);
    SHOWN.set(shown);
}
