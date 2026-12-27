//! The page of one game, on this device or in the store: its cover and who made it on the left, what
//! can be done with it and what it is about on the right.

use core::ffi::{c_char, CStr};

use crate::c::*;
use crate::frame::{page_stage, EDGE};
use crate::games::{self, cover, Game};
use crate::lv::*;
use crate::parts::{self, Look};
use crate::store::as_game;
use crate::text::Text;

const COVER: i32 = 264;
const TOP: i32 = 84;
const RIGHT: i32 = EDGE + COVER + 28;
const FACT_TALL: i32 = 32;
const KEYS_Y: i32 = TOP + 54;
const WORDS_Y: i32 = KEYS_Y + 84;
const BAR: i32 = 280;

/// What can change while the page stands.
#[derive(Clone, Copy)]
struct Shown {
    about: i32,
    art: i32,
    item: i32,
    bar: Obj,
    percent: Obj,
}
const NOTHING: Shown = Shown { about: 0, art: 0, item: -1, bar: Obj::NONE, percent: Obj::NONE };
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
    cover(root, g, EDGE, TOP, COVER, 120).0.unflag(LV_OBJ_FLAG_CLICKABLE);
    let date = released(about.released);
    let players = Text::<24>::new().form(word(c"%d명"), Text::<16>::new().num(about.players, 1).bytes());
    let facts: [(&CStr, *const c_char, bool); 6] = [
        (c"장르", about.genres.as_ptr(), about.genres[0] != 0),
        (c"개발사", about.developer.as_ptr(), about.developer[0] != 0),
        (c"출시", date.as_ptr(), about.released != 0),
        (c"인원", players.as_ptr(), about.players != 0),
        (c"버전", about.version.as_ptr(), about.version[0] != 0),
        (c"칩", about.chip.as_ptr(), about.chip[0] != 0),
    ];
    let known = facts.iter().filter(|f| f.2).count() as i32;
    if known == 0 {
        return;
    }
    let card = root.plate(EDGE, TOP + COVER + 16, COVER, known * FACT_TALL + 24, t.card, 20);
    for (i, (name, value, _)) in (0..).zip(facts.iter().filter(|f| f.2)) {
        let y = 16 + i * FACT_TALL;
        card.text(name, plain(), t.quiet).pos(18, y);
        card.line(*value, plain(), t.ink, 90, y, COVER - 90 - 18);
    }
}

fn draw_glance(g: &foil_game_t, about: &foil_about_t, is_saved: bool) {
    let t = theme();
    let row = Obj::root().row(12).pos(RIGHT, TOP);
    unsafe { ui_chip(row.0, ui_system_words(g), t.card, t.ink) };
    if about.rating > 0 {
        let stars = row.row(6);
        stars.icon(fixed!(foil_icon_star), BUTTER);
        stars.text_at(Text::<16>::new().num(about.rating / 10, 1).add(b".").num(about.rating % 10, 1).as_ptr(), bold(20), t.ink);
    }
    let mut size = [0 as c_char; 24];
    unsafe { ui_size_words(g.size as u64, size.as_mut_ptr(), size.len() as i32) };
    row.text_at(size.as_ptr(), plain(), t.quiet);
    if is_saved {
        row.text(c"세이브", plain(), t.good);
    }
}

fn keys() -> Obj {
    Obj::root().row(12).pos(RIGHT, KEYS_Y)
}

/// Deleting asks first, and says what happens to the saves.
fn draw_own_keys(index: i32, is_armed: bool, is_saved: bool) {
    let row = keys();
    if !is_armed {
        let start = if is_saved { c"이어하기" } else { c"시작하기" };
        parts::pill(row, Some(fixed!(foil_icon_play)), start, Look::Main, act(A_PLAY, index));
        parts::round(row, fixed!(foil_icon_trash), Some(act(A_DELETE, index)));
        return;
    }
    let ask = if is_saved { c"세이브는 남겨 둘 수 있습니다" } else { c"이 게임을 기기에서 삭제합니다" };
    row.text(ask, plain(), ALERT);
    let only = if is_saved { c"게임만 삭제" } else { c"삭제" };
    parts::pill(row, None, only, Look::Plain, act(A_ERASE, index * 2));
    if is_saved {
        parts::pill(row, None, c"모두 삭제", Look::Plain, act(A_ERASE, index * 2 + 1));
    }
    parts::pill(row, None, c"취소", Look::Plain, act(A_DELETE, index));
}

/// Getting it: the bar and the number, which the tick moves.
fn draw_progress() -> (Obj, Obj) {
    let t = theme();
    let row = keys();
    let track = row.plate(0, 0, BAR, 12, t.line, PILL);
    let bar = track.plate(0, 0, 12, 12, BUTTER, PILL);
    let percent = row.text(c"", bold(20), t.ink);
    parts::pill(row, Some(fixed!(foil_icon_stop)), c"취소", Look::Plain, act(A_CANCEL, 0));
    (bar, percent)
}

fn set_progress(shown: &Shown) {
    let percent = unsafe { foil_store_progress() }.clamp(0, 100);
    unsafe { lv_obj_set_width(shown.bar.0, (BAR * percent / 100).max(12)) };
    shown.percent.words(Text::<16>::new().num(percent, 1).add(b"%").as_ptr());
}

/// What it is about, in a box of its own that scrolls.
fn draw_words(about: &foil_about_t, is_waiting: bool) {
    let t = theme();
    let (words, color) = if about.text[0] != 0 {
        (about.text.as_ptr(), t.ink)
    } else if is_waiting {
        (c"게임 정보를 불러오고 있습니다".as_ptr(), t.quiet)
    } else {
        (c"게임 정보가 없습니다".as_ptr(), t.quiet)
    };
    let wide = stage().page_w - RIGHT - EDGE;
    let b = Obj::root().plate(RIGHT, WORDS_Y, wide, stage().page_h - WORDS_Y - 16, t.card, CARD);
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

fn draw_name(g: &foil_game_t) {
    // The way back stands to the left of it.
    Obj::root().line(g.name.as_ptr(), bold(28), theme().ink, 78, 20, stage().page_w - 78 - EDGE);
}

/// `index` in the library, or -1 and `item` in the store's list. `armed` is the one about to be deleted.
#[no_mangle]
extern "C" fn ui_tab_game(index: i32, item: i32, armed: i32) {
    page_stage();
    let mut shown = unsafe { Shown { about: foil_about_seen(), art: foil_art_arrivals(), item, ..NOTHING } };
    if index >= 0 {
        let Some(own) = games::all().nth(index as usize) else { return unsafe { ui_go(S_HOME) } };
        let (about, is_waiting) = read_about(own.at, c"".as_ptr());
        draw_name(own.at);
        draw_left(own.at, about);
        draw_glance(own.at, about, own.has_save());
        draw_own_keys(index, armed == index, own.has_save());
        draw_words(about, is_waiting);
        return SHOWN.set(shown);
    }
    let is_ready = item >= 0 && unsafe { foil_store_state() } == FOIL_STORE_READY;
    let Some(it) = (if is_ready { unsafe { foil_store_item(item).as_ref() } } else { None }) else {
        return unsafe { ui_go(S_STORE) };
    };
    let g = as_game(it);
    let (about, is_waiting) = read_about(&g, it.id.as_ptr());
    fill_from_list(about, it);
    let own: Option<Game> = games::all().find(|own| is_same(&own.at.file, &g.file));
    let is_saved = own.is_some_and(|own| own.has_save());
    unsafe {
        if !foil_art_has(g.file.as_ptr()) {
            foil_art_want(g.file.as_ptr(), it.id.as_ptr());
        }
    }
    draw_name(&g);
    draw_left(&g, about);
    draw_glance(&g, about, is_saved);
    if unsafe { foil_store_getting() } == item {
        WATCHED.set(item);
        (shown.bar, shown.percent) = draw_progress();
        set_progress(&shown);
    } else if it.kind as u32 == FOIL_KIND_FIRMWARE {
        keys().text(c"컴퓨터로 기기에 설치하는\n펌웨어입니다", plain(), theme().ink);
    } else if let Some(own) = own {
        draw_own_keys(own.index, armed == own.index, is_saved);
        if WATCHED.get() == item && armed != own.index {
            Obj::root().text(c"다운로드가 완료되었습니다", plain(), theme().good).align(LV_ALIGN_TOP_RIGHT, -EDGE, KEYS_Y + 10);
        }
    } else {
        parts::pill(keys(), Some(fixed!(foil_icon_down)), c"받기", Look::Main, act(A_GET, item));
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
    if !shown.bar.is_none() && unsafe { foil_store_getting() } == shown.item {
        set_progress(&shown);
    }
    unsafe { foil_about_seen() != shown.about || (shown.item >= 0 && foil_art_arrivals() != shown.art) }
}
