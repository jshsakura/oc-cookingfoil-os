//! The store on one page: down the left all there is to look through, and beside it the covers, which are pushed up.
//!
//! The list itself is kept by core/hub_store.c. Only the rows that are on the glass, and one more either way, are
//! made: they come and go as the list is pushed. A picture that lands is laid on its own tile, and the page is not
//! drawn again for it.

use core::ffi::{c_char, CStr};

use crate::c::*;
use crate::frame::{is_tall, page_stage, BODY, EDGE, TOP};
use crate::games::cover;
use crate::home::{Do, GAP};
use crate::lv::*;
use crate::parts::{self, Look, Segment};
use crate::text::Text;

/// The menu down the left, and the card beside it.
fn menu_wide() -> i32 {
    parts::MENU
}
fn list_x() -> i32 {
    EDGE + menu_wide() + GAP
}
fn list_wide() -> i32 {
    stage().page_w - EDGE - list_x()
}
const IN: i32 = 14;
/// How the covers stand in the list, counted from its own corner.
struct Shelf {
    across: i32,
    cover: i32,
    pitch: i32,
    step: i32,
    /// How many rows the room has. They fill it, so that none is cut off where the list rests.
    seen: i32,
}
/// Under a cover its name and its size, and over it as much as there is at the least from the line.
const WORDS_H: i32 = 56;
const OVER: i32 = 14;
impl Shelf {
    fn place(&self, slot: i32) -> (i32, i32) {
        (slot % self.across * self.pitch, slot / self.across * self.step + OVER)
    }
    fn rows(&self, count: i32) -> i32 {
        (count + self.across - 1) / self.across
    }
}
fn shelf() -> Shelf {
    let across = if is_tall() { 2 } else { 4 };
    let pitch = (list_wide() - 2 * IN + GAP) / across;
    let cover = pitch - GAP;
    let room = stage().page_h - TOP - list_top();
    let seen = (room / (cover + WORDS_H + OVER)).max(1);
    Shelf { across, cover, pitch, step: room / seen, seen }
}
/// The second line of the head, on a glass that stands.
const HEAD_2: i32 = 56;
/// The line under the head by which the apps are told apart.
const KINDS: i32 = 56;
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
    /// Of the apps, which are looked at.
    kind: u8,
}
static CHOICE: Kept<Choice> = Kept::new(Choice { system: GAMES, order: FOIL_BY_NAME, kind: ANY });

/// How far the list is pushed up. It is still there after a look at one of them.
static PUSHED: Kept<i32> = Kept::new(0);

/// One game on the glass, and what about it can still change.
#[derive(Clone, Copy)]
struct Card {
    /// Its place among those that are looked at, and in the list that is held.
    slot: i32,
    item: i32,
    all: Obj,
    tile: Obj,
    note: Obj,
    wants_art: bool,
}
const NO_CARD: Card = Card { slot: -1, item: -1, all: Obj::NONE, tile: Obj::NONE, note: Obj::NONE, wants_art: false };
/// None is taken away while a finger is down, for it may be the one under it: there is room for all that one push
/// can bring.
const CARDS: usize = 64;
static HELD: Afar<[Card; CARDS]> = Afar::new();
fn cards() -> &'static mut [Card] {
    HELD.at([NO_CARD; CARDS]).map_or(&mut [], |all| unsafe { &mut *all })
}
#[derive(Clone, Copy)]
struct Shown {
    list: Obj,
    /// How far down one is, at the edge of the card.
    mark: Obj,
    /// Where the list was, and since when.
    at: i32,
    since: u32,
    /// How many are looked at, of how many that are held.
    count: i32,
    held: i32,
    art: i32,
    progress: i32,
    /// The page was made just now.
    fresh: bool,
}
const NOTHING: Shown = Shown { list: Obj::NONE, mark: Obj::NONE, at: 0, since: 0, count: 0, held: 0, art: 0, progress: -1, fresh: false };
static SHOWN: Kept<Shown> = Kept::new(NOTHING);

pub fn forget() {
    if !SHOWN.replace(NOTHING).list.is_none() {
        cards().fill(NO_CARD);
    }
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
    PUSHED.set(0);
    if at >= KIND {
        return CHOICE.set(Choice { kind: (at - KIND) as u8, ..CHOICE.get() });
    }
    CHOICE.set(Choice { system: (at as usize).min(SYSTEMS.len() - 1), kind: ANY, ..CHOICE.get() });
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
    PUSHED.set(0);
    CHOICE.set(Choice { order, ..CHOICE.get() });
    ask();
}

unsafe extern "C" fn found(text: *const c_char) {
    PUSHED.set(0);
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

/// The two cards of the page: what there is to look through, and the head of the list beside it. From here on the
/// colours are those of things on a card.
fn draw_head(count: Option<i32>) {
    let (root, choice, searching) = (Obj::root(), CHOICE.get(), !query().is_empty());
    let systems = SYSTEMS.iter().enumerate().filter(|(_, s)| s.id == MUSIC || unsafe { ui_plays((if is_apps(s.id) { c"a.foil" } else { s.file }).as_ptr()) });
    let (x, wide, page) = (list_x(), list_wide(), stage());
    root.plate(x, TOP, wide, page.page_h - 2 * TOP, theme().card, CARD);
    let paper = theme().card;
    unsafe { ui_on_card() };
    parts::menu(EDGE, menu_wide(), paper, systems.map(|(i, s)| Segment {
        image: s.image,
        name: s.name,
        is_chosen: !searching && i == choice.system,
        is_picture: true,
        action: Do::StoreSystem.action(i as i32),
    }));

    parts::title(if searching { c"Search" } else { chosen().name }, count, x - 4, TOP);
    let keys = root.row(8);
    let orders = if is_tall() { root.row(8) } else { keys };
    if searching {
        parts::pill(orders, Some(fixed!(foil_icon_stop)), query(), Look::Raised, Do::StoreSystem.action(choice.system as i32));
    } else {
        // One key: it says how they are ordered, and the next touch orders them the other way.
        let at = ORDERS.iter().position(|o| o.by == choice.order).unwrap_or(0);
        parts::pill(orders, Some(ORDERS[at].image), ORDERS[at].name, Look::Raised, Do::StoreOrder.action(((at + 1) % ORDERS.len()) as i32));
    }
    parts::round(keys, fixed!(foil_icon_search), Some(Do::StoreSearch.action(0)));
    parts::corner(keys, page.page_w - EDGE, TOP);
    if is_tall() {
        orders.pos(x + IN, TOP + HEAD_2 + 4);
    }
}

/// How many lines the words over the list take.
static LINES: Kept<i32> = Kept::new(1);
/// Words: all of them, and what those that are there are for. Those that find no room in a line go into the next: none is cut.
fn draw_kinds(count: i32) {
    LINES.set(1);
    let there = |kind: u8| (0..count).any(|at| unsafe { foil_store_item(at).as_ref() }.is_some_and(|it| it.shelf == kind));
    let (wide, top, chosen) = (list_wide() - 2 * IN, head_foot() - KINDS, CHOICE.get().kind);
    let line = |n: i32| Obj::root().row(8).pos(list_x() + IN, top + n * KINDS);
    let mut row = line(0);
    let mut key = |name: &CStr, kind: u8| {
        let put = |row: Obj| parts::pill(row, None, name, if kind == chosen { Look::Chosen } else { Look::Raised }, Do::StoreSystem.action(KIND + kind as i32));
        put(row);
        unsafe {
            lv_obj_update_layout(row.0);
            let keys = lv_obj_get_child_count(row.0) as i32;
            if keys > 1 && lv_obj_get_width(row.0) > wide {
                lv_obj_delete(lv_obj_get_child(row.0, keys - 1));
                row = line(LINES.replace(LINES.get() + 1));
                put(row);
            }
        }
    };
    key(c"All", ANY);
    (0u8..).zip(FOR).filter(|(kind, _)| there(*kind)).for_each(|(kind, name)| key(name, kind));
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

fn draw_card(list: Obj, slot: i32, at: i32, item: &foil_store_item_t) -> Card {
    let (t, shelf) = (theme(), shelf());
    let (x, y) = shelf.place(slot);
    let side = shelf.cover;
    let all = list.plate(x, y, side, side + WORDS_H, t.card, 0).opacity(0);
    let is_song = item.kind as u32 == FOIL_KIND_SONG;
    let (tile, has_art) = if is_song { crate::songs::sleeve(all, item, 0, 0, side) } else { cover(all, &as_game(item), 0, 0, side, 54) };
    tile.press(shade(unsafe { ui_tile_color(item.name.as_ptr()) }, 85), act(A_ITEM, at));
    if !has_art {
        unsafe { foil_art_want(item.file.as_ptr(), item.id.as_ptr()) };
    }
    all.own_line(item.name.as_ptr(), plain(), t.ink, 0, side + 6, side);
    let words = all.line(c"".as_ptr(), plain(), t.quiet, 0, side + 30, side);
    let card = Card { slot, item: at, all, tile, note: words, wants_art: !has_art };
    note(&card, item);
    card
}

/// Where the list begins, under the line.
fn list_top() -> i32 {
    head_foot() + parts::LINE
}
/// The room for the covers: it is pushed up and down.
fn draw_list() -> Obj {
    let (t, root, shelf) = (theme(), Obj::root(), shelf());
    parts::under_head(list_x(), list_wide(), head_foot());
    let list = root.plate(list_x() + IN, list_top(), list_wide() - 2 * IN, shelf.seen * shelf.step, t.paper, 0).flag(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    unsafe {
        lv_obj_set_scroll_dir(list.0, LV_DIR_VER);
        lv_obj_set_scrollbar_mode(list.0, LV_SCROLLBAR_MODE_OFF);
    }
    list
}
/// The mark at the edge that tells where in the list one is; none where all of it is seen.
fn draw_mark(rows: i32) -> Obj {
    let shelf = shelf();
    if rows <= shelf.seen {
        return Obj::NONE;
    }
    let tall = (mark_way() * shelf.seen / rows).max(36);
    Obj::root().plate(list_x() + list_wide() - 9, list_top() + OVER, 4, tall, theme().card, PILL).unflag(LV_OBJ_FLAG_CLICKABLE)
}
fn mark_way() -> i32 {
    let shelf = shelf();
    shelf.seen * shelf.step - 2 * OVER
}
fn place_mark(shown: &Shown) {
    if shown.mark.is_none() {
        return;
    }
    let shelf = shelf();
    let most = ((shelf.rows(shown.count) - shelf.seen) * shelf.step).max(1);
    let free = mark_way() - unsafe { lv_obj_get_height(shown.mark.0) };
    shown.mark.pos(list_x() + list_wide() - 9, list_top() + OVER + PUSHED.get().clamp(0, most) * free / most);
}
/// A list that was let go comes to rest with a whole row at its head.
const RESTS_MS: u32 = 60;
fn settle(shown: &mut Shown) {
    let (now, at, step) = (unsafe { lv_tick_get() }, PUSHED.get(), shelf().step);
    if at != shown.at || is_touched() {
        (shown.at, shown.since) = (at, now);
    } else if at % step != 0 && now.wrapping_sub(shown.since) > RESTS_MS {
        shown.since = now;
        unsafe { lv_obj_scroll_to_y(shown.list.0, (at + step / 2) / step * step, true) };
    }
}

fn is_touched() -> bool {
    unsafe {
        let mut finger = lv_indev_get_next(core::ptr::null_mut());
        while !finger.is_null() {
            if lv_indev_get_state(finger) == LV_INDEV_STATE_PRESSED {
                return true;
            }
            finger = lv_indev_get_next(finger);
        }
    }
    false
}

/// Makes the rows that came into sight, and takes away those that left it.
fn fill(shown: &Shown) {
    let shelf = shelf();
    let tall = stage_tall(shown.list);
    let pushed = PUSHED.get();
    let first = (pushed / shelf.step - 1).max(0) * shelf.across;
    let end = (((pushed + tall) / shelf.step + 2) * shelf.across).min(shown.count);
    let in_sight = pushed / shelf.step * shelf.across..(pushed + tall + shelf.step - 1) / shelf.step * shelf.across;
    let is_near = |slot: i32| (first..end).contains(&slot);
    let cards = cards();
    if !is_touched() {
        for card in cards.iter_mut().filter(|c| c.slot >= 0 && !is_near(c.slot)) {
            unsafe { lv_obj_delete(card.all.0) };
            *card = NO_CARD;
        }
    }
    if (first..end).all(|slot| cards.iter().any(|c| c.slot == slot)) {
        return;
    }
    // Those in sight now, the others a row at a time: the page opens without waiting for what nobody sees yet.
    let mut spare = shelf.across;
    for (slot, at) in (first..end).zip(looked_at(shown.held).skip(first as usize)) {
        if cards.iter().any(|c| c.slot == slot) {
            continue;
        }
        if !in_sight.contains(&slot) {
            if spare == 0 || shown.fresh {
                continue;
            }
            spare -= 1;
        }
        let (Some(free), Some(item)) = (cards.iter_mut().find(|c| c.slot < 0), unsafe { foil_store_item(at).as_ref() }) else { continue };
        *free = draw_card(shown.list, slot, at, item);
    }
}
fn stage_tall(list: Obj) -> i32 {
    unsafe { lv_obj_get_height(list.0) }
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
    BODY + if is_tall() { HEAD_2 } else { 0 } + if has_kinds() { KINDS * LINES.get() } else { 0 }
}

fn draw_empty(is_right: bool) {
    let state = unsafe { foil_store_state() };
    let again = Some((fixed!(foil_icon_again), c"Try again", act(A_REFRESH, 0)));
    let icon = fixed!(foil_icon_shop);
    if is_right && state == FOIL_STORE_FAILED {
        return parts::nothing_in(list_x(), list_wide(), head_foot(), icon, c"The list did not arrive", unsafe { foil_hub_error() }, again);
    }
    if is_right && state == FOIL_STORE_READY {
        if !query().is_empty() {
            let none = if is_music() { c"No song by that name" } else if is_apps(chosen().id) { c"No app by that name" } else { c"No game by that name" };
            return parts::nothing_in(list_x(), list_wide(), head_foot(), icon, none, c"Try another name".as_ptr(), None);
        }
        if is_music() {
            return parts::nothing_in(list_x(), list_wide(), head_foot(), icon, c"No songs to get", c"The hub has no songs\nfor you yet".as_ptr(), again);
        }
        if is_apps(chosen().id) {
            return parts::nothing_in(list_x(), list_wide(), head_foot(), icon, c"No apps to get", c"The hub has no apps\nfor you yet".as_ptr(), again);
        }
        return parts::nothing_in(list_x(), list_wide(), head_foot(), icon, c"No games to get", c"Add Game Boy or custom\ngames on the hub".as_ptr(), again);
    }
    if !is_right && unsafe { foil_store_getting() } >= 0 {
        return parts::nothing_in(list_x(), list_wide(), head_foot(), icon, c"Downloading", c"The list loads when\nthe download is done".as_ptr(), None);
    }
    // Where the covers will be, at their final size: nothing moves when they come.
    let (list, t, side) = (draw_list().unflag(LV_OBJ_FLAG_SCROLLABLE), theme(), shelf().cover);
    let mut middle = list;
    for slot in 0..shelf().across * shelf().seen {
        let (x, y) = shelf().place(slot);
        let cover = list.plate(x, y, side, side, t.card, side / 6);
        if slot == shelf().seen / 2 * shelf().across + shelf().across / 2 {
            middle = cover;
        }
        list.plate(x, y + side + 14, side * 3 / 4, 12, t.card, PILL);
        list.plate(x, y + side + 38, side / 3, 12, t.card, PILL);
    }
    // On the cover in the middle, so that it hides no part of what waits.
    unsafe { ui_spin(middle.icon(fixed!(foil_icon_again), t.ink).center().0) };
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
    // What was asked for just now changed what is known: without this the same page would be drawn twice.
    unsafe { ui_net_seen() };
    page_stage();
    let right = is_right_list();
    if needs_repair() {
        draw_head(None);
        let pair = (fixed!(foil_icon_link), c"Connect again", act(A_PAIR, 1));
        return parts::nothing_in(list_x(), list_wide(), head_foot(), fixed!(foil_icon_link), chosen().name, c"Pair with the hub once more\nto get homebrew".as_ptr(), Some(pair));
    }
    // Read before the covers are looked for: one that lands meanwhile still counts as new.
    let art = unsafe { foil_art_arrivals() };
    let count = if right && unsafe { foil_store_state() } == FOIL_STORE_READY { unsafe { foil_store_count() } } else { 0 };
    // The last of a kind may have gone from the hub.
    if count > 0 && looked_at(count).next().is_none() {
        CHOICE.set(Choice { kind: ANY, ..CHOICE.get() });
    }
    let seen = looked_at(count).count() as i32;
    draw_head((count > 0).then_some(seen));
    if count == 0 {
        return draw_empty(right);
    }
    if has_kinds() {
        draw_kinds(count);
    }
    let shelf = shelf();
    let list = draw_list();
    // As tall as all of them, though most are not there.
    list.plate(0, shelf.rows(seen) * shelf.step - 1, 1, 1, theme().card, 0).opacity(0);
    unsafe {
        lv_obj_update_layout(list.0);
        PUSHED.set((PUSHED.get() / shelf.step * shelf.step).clamp(0, lv_obj_get_scroll_bottom(list.0).max(0)));
        lv_obj_scroll_to_y(list.0, PUSHED.get(), false);
    }
    let shown = Shown { list, mark: draw_mark(shelf.rows(seen)), at: PUSHED.get(), since: 0, count: seen, held: count, art, progress: unsafe { foil_store_progress() }, fresh: true };
    SHOWN.set(Shown { fresh: false, ..shown });
    cards().fill(NO_CARD);
    fill(&shown);
    place_mark(&shown);
}

/// Called all the time while the store is on the glass.
pub fn tick() {
    let mut shown = SHOWN.get();
    // A list that came anew is drawn anew in a moment: these places are no longer its own.
    if shown.list.is_none() || unsafe { foil_store_state() != FOIL_STORE_READY || foil_store_count() != shown.held } {
        return;
    }
    PUSHED.set(unsafe { lv_obj_get_scroll_y(shown.list.0) }.max(0));
    if PUSHED.get() != shown.at {
        place_mark(&shown);
    }
    fill(&shown);
    settle(&mut shown);
    SHOWN.set(shown);
    let (art, progress) = unsafe { (foil_art_arrivals(), foil_store_progress()) };
    if shown.art == art && shown.progress == progress {
        return;
    }
    for card in cards().iter_mut().filter(|card| card.slot >= 0) {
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
