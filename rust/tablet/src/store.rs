//! The store on one page: which system, in what order, and two rows of covers at a time.
//!
//! The list itself is kept by core/hub_store.c. Only what is on the glass is asked for as a picture,
//! and a picture that lands is laid on its own tile: the page is not drawn again for it.

use core::ffi::{c_char, CStr};

use crate::c::*;
use crate::frame::{page_stage, EDGE};
use crate::games::cover;
use crate::home::{Do, GAP};
use crate::lv::*;
use crate::parts::{self, Look, Segment};
use crate::text::Text;

const ACROSS: i32 = 6;
const PITCH_X: i32 = 150;
const COVER: i32 = PITCH_X - GAP;
const PER_PAGE: usize = 2 * ACROSS as usize;
const TOP: i32 = 96;
const PITCH_Y: i32 = 242;
const EVERYTHING: &CStr = c"*";

struct System {
    id: &'static CStr,
    name: &'static CStr,
    image: Fixed,
}
unsafe impl Sync for System {}
const fn system(id: &'static CStr, name: &'static CStr, image: Fixed) -> System {
    System { id, name, image }
}
/// What the hub can hold that this device can run.
static SYSTEMS: [System; 4] = [
    system(c"gb", c"게임보이", fixed!(foil_sys_gb)),
    system(c"gbc", c"게임보이 컬러", fixed!(foil_sys_gbc)),
    system(c"nes", c"패미컴", fixed!(foil_sys_nes)),
    system(c"w4", c"홈브류", fixed!(foil_sys_w4)),
];
struct Order {
    by: foil_order_t,
    name: &'static CStr,
    image: Fixed,
}
unsafe impl Sync for Order {}
static ORDERS: [Order; 3] = [
    Order { by: FOIL_BY_RATING, name: c"추천", image: fixed!(foil_icon_star) },
    Order { by: FOIL_BY_AGE, name: c"새 게임", image: fixed!(foil_icon_clock) },
    Order { by: FOIL_BY_NAME, name: c"전체", image: fixed!(foil_icon_bars) },
];

/// What the person chose. It outlives the page.
#[derive(Clone, Copy)]
struct Choice {
    system: usize,
    order: foil_order_t,
    page: i32,
}
static CHOICE: Kept<Choice> = Kept::new(Choice { system: 0, order: FOIL_BY_RATING, page: 0 });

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
    SYSTEMS.get(CHOICE.get().system).unwrap_or(&SYSTEMS[0])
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
    CHOICE.set(Choice { system: (at as usize).min(SYSTEMS.len() - 1), page: 0, ..CHOICE.get() });
    ask();
}
pub fn pick_order(at: i32) {
    let order = ORDERS.get(at as usize).map_or(FOIL_BY_RATING, |o| o.by);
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
        foil_store_open(EVERYTHING.as_ptr(), text);
    }
    ui_go(S_STORE);
}
/// Looks through every system at once.
pub fn search() {
    unsafe {
        ui_keys_begin(c"검색".as_ptr(), foil_store_query(), Some(found));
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
    let left = root.row(12).pos(EDGE, 18);
    parts::segments(left, SYSTEMS.iter().enumerate().map(|(i, s)| Segment {
        image: s.image,
        name: s.name,
        is_chosen: !searching && i == choice.system,
        is_picture: true,
        action: Do::StoreSystem.action(i as i32),
    }));
    if searching {
        parts::pill(left, Some(fixed!(foil_icon_stop)), query(), Look::Chosen, Do::StoreSystem.action(choice.system as i32));
    } else {
        parts::segments(left, ORDERS.iter().enumerate().map(|(i, o)| Segment {
            image: o.image,
            name: o.name,
            is_chosen: o.by == choice.order,
            is_picture: false,
            action: Do::StoreOrder.action(i as i32),
        }));
    }
    let right = root.row(8);
    parts::turner(right, choice.page, pages, |to| Do::StorePage.action(to));
    parts::round(right, fixed!(foil_icon_search), Some(Do::StoreSearch.action(0)));
    right.align(LV_ALIGN_TOP_RIGHT, -EDGE, 24);
}

/// The line under a name: how far it is, that it is here, or how large it is.
fn note(card: &Card, item: &foil_store_item_t) {
    let t = theme();
    let mut size = [0 as c_char; 24];
    unsafe {
        if card.item == foil_store_getting() {
            let percent = Text::<16>::new().num(foil_store_progress(), 1).add(b"%");
            card.note.ink(t.ink).words(percent.as_ptr());
        } else if item.have {
            card.note.ink(t.good).words(word(c"받음").as_ptr());
        } else {
            ui_size_words(item.size as u64, size.as_mut_ptr(), size.len() as i32);
            card.note.ink(t.quiet).words(size.as_ptr());
        }
    }
}

fn draw_card(slot: i32, at: i32, item: &foil_store_item_t) -> Card {
    let (root, t) = (Obj::root(), theme());
    let (x, y) = (EDGE + slot % ACROSS * PITCH_X, TOP + slot / ACROSS * PITCH_Y);
    let (tile, has_art) = cover(root, &as_game(item), x, y, COVER, 54);
    tile.press(shade(unsafe { ui_tile_color(item.name.as_ptr()) }, 85), act(A_ITEM, at));
    if !has_art {
        unsafe { foil_art_want(item.file.as_ptr(), item.id.as_ptr()) };
    }
    root.line(item.name.as_ptr(), plain(), t.ink, x, y + COVER + 6, COVER);
    let words = root.line(c"".as_ptr(), plain(), t.quiet, x, y + COVER + 30, COVER);
    let card = Card { item: at, tile, note: words, wants_art: !has_art };
    note(&card, item);
    card
}

/// A game of the hub, in the form the covers and the names of systems are asked with.
pub fn as_game(item: &foil_store_item_t) -> foil_game_t {
    foil_game_t { name: item.name, file: item.file, system: item.system, size: item.size }
}

fn draw_empty(is_right: bool) {
    let state = unsafe { foil_store_state() };
    let again = Some((fixed!(foil_icon_again), c"다시 시도", act(A_REFRESH, 0)));
    let icon = fixed!(foil_icon_shop);
    if is_right && state == FOIL_STORE_FAILED {
        return parts::nothing(TOP, icon, c"목록을 불러오지 못했습니다", unsafe { foil_hub_error() }, again);
    }
    if is_right && state == FOIL_STORE_READY {
        if !query().is_empty() {
            return parts::nothing(TOP, icon, c"검색 결과가 없습니다", c"다른 이름으로 찾을 수 있습니다".as_ptr(), None);
        }
        return parts::nothing(TOP, icon, c"받을 수 있는 게임이 없습니다", c"허브에 게임을 넣으면\n여기에 나타납니다".as_ptr(), again);
    }
    if !is_right && unsafe { foil_store_getting() } >= 0 {
        return parts::nothing(TOP, icon, c"다운로드 중", c"다운로드가 끝나면\n목록을 불러옵니다".as_ptr(), None);
    }
    // Where the covers will be, at their final size: nothing moves when they come.
    let (root, t) = (Obj::root(), theme());
    for slot in 0..PER_PAGE as i32 {
        let (x, y) = (EDGE + slot % ACROSS * PITCH_X, TOP + slot / ACROSS * PITCH_Y);
        root.plate(x, y, COVER, COVER, t.card, COVER / 6);
        root.plate(x, y + COVER + 14, COVER * 3 / 4, 12, t.card, PILL);
        root.plate(x, y + COVER + 40, COVER / 3, 12, t.card, PILL);
    }
}

/// The hub gives homebrew only to a device paired as what it is.
fn needs_repair() -> bool {
    query().is_empty() && chosen().id == c"w4" && unsafe { foil_store_repair() }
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
                return ui_wifi_screen(c"스토어".as_ptr());
            }
            if foil_hub_state() != FOIL_HUB_READY {
                return ui_hub_screen();
            }
        }
    }
    page_stage();
    let right = is_right_list();
    if needs_repair() {
        draw_head(0);
        let pair = (fixed!(foil_icon_link), c"다시 연결", act(A_PAIR, 1));
        return parts::nothing(TOP, fixed!(foil_icon_link), c"홈브류", c"허브에 한 번 더 연결하면\n홈브류를 받을 수 있습니다".as_ptr(), Some(pair));
    }
    // Read before the covers are looked for: one that lands meanwhile still counts as new.
    let art = unsafe { foil_art_arrivals() };
    let count = if right && unsafe { foil_store_state() } == FOIL_STORE_READY { unsafe { foil_store_count() } } else { 0 };
    let pages = (count + PER_PAGE as i32 - 1) / PER_PAGE as i32;
    turn_to(CHOICE.get().page.clamp(0, (pages - 1).max(0)));
    draw_head(pages);
    if count == 0 {
        return draw_empty(right);
    }
    let first = CHOICE.get().page * PER_PAGE as i32;
    let mut cards = [NO_CARD; PER_PAGE];
    for (slot, (at, card)) in (first..count).zip(&mut cards).enumerate() {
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
