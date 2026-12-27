//! The music player: the songs on the device and on its card, beside a record player. It looks as SOLO does and
//! keeps SOLO's dark room in either theme. The songs are found by core/solo_local.c, the sound is core/solo_play.c.

use core::ffi::{c_char, c_void, CStr};

use crate::c::*;
use crate::dash::Kind;
use crate::deck;
use crate::frame::{page_stage, EDGE};
use crate::home::{is_editing, Do};
use crate::lv::*;
use crate::text::Text;

const GROUND: u32 = 0x131316;
const SURFACE: u32 = 0x232328;
const SUNK: u32 = 0x2e2e34;
const LINE: u32 = 0x34343a;
const LIGHT: u32 = 0xf6f4ef;
const SOFT: u32 = 0xb0afb6;
const FAINT: u32 = 0x9a99a1;
/// What a song without a cover is wrapped in.
const SLEEVES: [u32; 7] = [0xb9c8f0, 0xffc23d, 0x9fd3c7, 0xf4b6c2, 0xcdbdf2, 0xd6e9a8, 0xf6c9a0];

const ACROSS: i32 = 4;
const PER_PAGE: usize = 8;
const PITCH: i32 = 153;
const COVER: i32 = FOIL_SLEEVE as i32;
const TOP: i32 = 84;
const TALL: i32 = 236;
/// The room left of the player.
const WIDE: i32 = ACROSS * PITCH - 12;
const DECK_X: i32 = EDGE + WIDE + 20;
const DECK_W: i32 = 1024 - EDGE - DECK_X;
const BAR_X: i32 = 22;
const BAR_W: i32 = DECK_W - 2 * BAR_X;
const BAR_Y: i32 = 414;
const DISC: i32 = 220;
/// What a press on these pages does; `n` says with what.
#[derive(Clone, Copy)]
#[rustfmt::skip]
enum Key { Page, Song, Toggle, Back, Next, Again }
const KEYS: i32 = 32;
impl Key {
    fn act(self, n: i32) -> Action {
        act(A_TOOL, self as i32 + n * KEYS)
    }
}
#[derive(Clone, Copy)]
struct Card {
    song: i32,
    tile: Obj,
}
#[derive(Clone, Copy)]
struct Shown {
    cards: [Card; PER_PAGE],
    fill: Obj,
    time: Obj,
    /// How wide the bar is when the song is over.
    room: i32,
    second: i32,
    stamp: u32,
}
const NOTHING: Shown =
    Shown { cards: [Card { song: -1, tile: Obj::NONE }; PER_PAGE], fill: Obj::NONE, time: Obj::NONE, room: 0, second: -1, stamp: 0 };

static SHOWN: Kept<Shown> = Kept::new(NOTHING);
static PAGE: Kept<i32> = Kept::new(0);
static LATE: Kept<bool> = Kept::new(false);
/// Too large for the stack of a callback, and asked for many times a second.
static NOW: Kept<foil_solo_now_t> = Kept::new(unsafe { core::mem::zeroed() });

pub fn now() -> &'static foil_solo_now_t {
    unsafe {
        foil_solo_now(NOW.at());
        &*NOW.at()
    }
}
/// The screen is about to change: nothing on it may be touched any more.
pub fn forget() {
    SHOWN.set(NOTHING);
}
/// Everything that decides what the player looks like, except where in the song it is.
fn stamp(n: &foil_solo_now_t) -> u32 {
    let song = n.song.id.iter().take_while(|&&c| c != 0).fold(7u32, |all, &c| all.wrapping_mul(31).wrapping_add(c as u8 as u32));
    song << 3 | (n.playing as u32) << 2 | (n.waiting as u32) << 1 | n.failed as u32
}
pub fn sleeve(id: *const c_char) -> u32 {
    let sum: u32 = unsafe { CStr::from_ptr(id) }.to_bytes().iter().map(|&b| b as u32).sum();
    SLEEVES[sum as usize % SLEEVES.len()]
}
fn clock(seconds: i32) -> Text<16> {
    Text::new().num(seconds / 60, 1).add(b":").num(seconds % 60, 2)
}
fn lay(on: Obj, picture: *const c_void) {
    unsafe {
        let i = lv_image_create(on.0);
        lv_image_set_src(i, picture);
        lv_obj_center(i);
    }
}

/// One line of what the server said, which is nobody's to translate.
fn told(on: Obj, words: *const c_char, font: *const c_void, ink: u32, x: i32, y: i32, width: i32) {
    on.line(c"".as_ptr(), font, ink, x, y, width).words(words);
}

/// A key as wide as it is told, words in its middle. They stand as they are: word() is the caller's.
fn key(on: Obj, x: i32, y: i32, w: i32, h: i32, text: *const c_char, lit: bool, action: Action) -> Obj {
    let (ground, down, ink) = if lit { (BUTTER, BUTTER_DOWN, INK) } else { (SURFACE, LINE, LIGHT) };
    let k = on.plate(x, y, w, h, ground, h / 2).press(down, action);
    let font = if lit { bold(20) } else { plain() };
    let room = w - 20;
    let l = k.text(c"", font, ink);
    l.words(text);
    unsafe {
        lv_obj_update_layout(l.0);
        if lv_obj_get_width(l.0) > room {
            lv_label_set_long_mode(l.0, LV_LABEL_LONG_MODE_DOTS);
            lv_obj_set_size(l.0, room, lv_font_get_line_height(font));
        }
    }
    l.center();
    k
}
fn disc(on: Obj, x: i32, y: i32, size: i32, icon: Fixed, lit: bool, action: Action) {
    let k = on.plate(x, y, size, size, if lit { BUTTER } else { SUNK }, PILL).press(if lit { BUTTER_DOWN } else { LINE }, action);
    k.icon(icon, if lit { INK } else { LIGHT }).center();
}

#[no_mangle]
extern "C" fn ui_tab_solo() {
    page_stage();
    unsafe { foil_solo_open() };
    let root = Obj::root();
    root.plate(0, 0, stage().page_w, screen_size().1, GROUND, 0);
    SHOWN.set(NOTHING);
    let count = unsafe { foil_solo_count() };
    root.text(c"음악", bold(30), LIGHT).pos(EDGE + 60, 20); // beside the way back
    if count > 0 {
        let songs = Text::<24>::new().form(word(c"%d곡"), Text::<16>::new().num(count, 1).bytes());
        root.text_at(songs.as_ptr(), plain(), SOFT).pos(EDGE + 126, 30);
    }
    draw_library(count);
    draw_deck();
}

// ---------------------------------------------------------------- the library

/// What there is to do when there is no song yet.
fn draw_none() {
    let shelf = Obj::root().plate(EDGE, TOP, WIDE, 500, SURFACE, CARD);
    shelf.plate(0, 0, 84, 84, SUNK, 26).align(LV_ALIGN_CENTER, 0, -120).icon(fixed!(foil_icon_sound), BUTTER).center();
    shelf.text(c"음악이 없습니다", bold(26), LIGHT).align(LV_ALIGN_CENTER, 0, -40);
    shelf.text(c"SD 카드의 music 폴더에 MP3 파일을 넣습니다", plain(), SOFT).align(LV_ALIGN_CENTER, 0, 0);
    key(shelf, (WIDE - 170) / 2, 300, 170, 52, word(c"다시 찾기").as_ptr(), true, Key::Again.act(0));
}

fn draw_library(count: i32) {
    let root = Obj::root();
    if count == 0 && unsafe { foil_solo_state() } == FOIL_SOLO_READY {
        return draw_none();
    }
    let mut shown = NOTHING;
    if count == 0 {
        // Where the songs will be, while they are looked for.
        for slot in 0..PER_PAGE as i32 {
            root.plate(EDGE + slot % ACROSS * PITCH, TOP + slot / ACROSS * TALL, COVER, COVER, SURFACE, CARD);
        }
        return;
    }
    let pages = (count + PER_PAGE as i32 - 1) / PER_PAGE as i32;
    let page = PAGE.get().clamp(0, pages - 1);
    PAGE.set(page);
    let playing = now();
    for (slot, card) in shown.cards.iter_mut().enumerate() {
        let at = page * PER_PAGE as i32 + slot as i32;
        let Some(song) = (unsafe { foil_solo_song(at).as_ref() }) else { break };
        let (x, y) = (EDGE + slot as i32 % ACROSS * PITCH, TOP + slot as i32 / ACROSS * TALL);
        let color = sleeve(song.id.as_ptr());
        let tile = root.plate(x, y, COVER, COVER, color, CARD).press(shade(color, 85), Key::Song.act(slot as i32));
        let picture = if song.cover { unsafe { foil_solo_cover(song.id.as_ptr()) } } else { core::ptr::null() };
        if picture.is_null() {
            tile.icon(fixed!(foil_icon_sound), INK).center();
        } else {
            lay(tile, picture.cast());
        }
        let on = unsafe { CStr::from_ptr(song.id.as_ptr()) == CStr::from_ptr(playing.song.id.as_ptr()) };
        if on {
            root.plate(x - 4, y - 4, COVER + 8, COVER + 8, GROUND, CARD + 4).opacity(0).outline(BUTTER, 3).unflag(LV_OBJ_FLAG_CLICKABLE);
        }
        told(root, song.title.as_ptr(), bold(20), if on { BUTTER } else { LIGHT }, x, y + COVER + 9, COVER);
        told(root, song.artist.as_ptr(), plain(), FAINT, x, y + COVER + 36, COVER);
        *card = Card { song: if song.cover && picture.is_null() { at } else { -1 }, tile };
    }
    disc(root, EDGE + WIDE - if pages > 1 { 240 } else { 48 }, 16, 48, fixed!(foil_icon_again), false, Key::Again.act(0));
    if pages > 1 {
        if page > 0 {
            disc(root, EDGE + WIDE - 178, 16, 48, fixed!(foil_icon_back), false, Key::Page.act(0));
        }
        let of = Text::<16>::new().num(page + 1, 1).add(b" / ").num(pages, 1);
        root.text_at(of.as_ptr(), plain(), SOFT).align(LV_ALIGN_TOP_LEFT, EDGE + WIDE - 118, 29);
        if page + 1 < pages {
            disc(root, EDGE + WIDE - 48, 16, 48, fixed!(foil_icon_next), false, Key::Page.act(1));
        }
    }
    SHOWN.set(shown);
}

// ---------------------------------------------------------------- the player

/// Where the bar was touched is where the song goes on.
unsafe extern "C" fn sought(e: *mut c_void) {
    let mut p = lv_point_t { x: 0, y: 0 };
    let mut bar = lv_area_t { x1: 0, y1: 0, x2: 0, y2: 0 };
    lv_indev_get_point(lv_indev_active(), &mut p);
    lv_obj_get_coords(lv_event_get_target(e), &mut bar);
    let wide = (bar.x2 - bar.x1).max(1);
    foil_solo_seek(now().song.seconds * 1000 / wide * (p.x - bar.x1).clamp(0, wide));
}

/// How far the song is: a bar one can touch, and the two times under it.
fn draw_bar(on: Obj, n: &foil_solo_now_t, x: i32, y: i32, wide: i32, line: u32, ink: u32) {
    let track = on.plate(x, y, wide, 10, line, PILL).flag(LV_OBJ_FLAG_CLICKABLE).on(LV_EVENT_CLICKED, sought, 0);
    unsafe { lv_obj_set_ext_click_area(track.0, 18) };
    let fill = track.plate(0, 0, 10, 10, BUTTER, PILL).unflag(LV_OBJ_FLAG_CLICKABLE);
    let time = on.text(c"0:00", plain(), ink).pos(x, y + 18);
    if n.song.seconds > 0 {
        let l = on.text_at(clock(n.song.seconds).as_ptr(), plain(), ink);
        unsafe {
            lv_obj_update_layout(l.0);
            l.pos(x + wide - lv_obj_get_width(l.0), y + 18);
        }
    }
    SHOWN.set(Shown { fill, time, room: wide, second: -1, ..SHOWN.get() });
}
/// The two bars of a pause, or the arrow.
fn draw_toggle(key: Obj, playing: bool) {
    if playing {
        for x in [-7, 7] {
            key.plate(0, 0, 8, 26, INK, 3).unflag(LV_OBJ_FLAG_CLICKABLE).align(LV_ALIGN_CENTER, x, 0);
        }
    } else {
        key.icon(fixed!(foil_icon_play), INK).align(LV_ALIGN_CENTER, 2, 0);
    }
}

fn draw_deck() {
    let n = now();
    let mut shown = SHOWN.get();
    shown.stamp = stamp(n);
    let panel = Obj::root().plate(DECK_X, 16, DECK_W, 568, SURFACE, CARD);
    let chosen = n.song.id[0] != 0;
    let (wide, _) = deck::room(DISC);
    deck::put(panel, (DECK_W - wide) / 2, 14, DISC, SURFACE, n);
    if !chosen {
        panel.text(c"들을 노래를 고릅니다", bold(20), LIGHT).align(LV_ALIGN_TOP_MID, 0, 284);
        SHOWN.set(shown);
        return;
    }
    told(panel, n.song.title.as_ptr(), bold(25), LIGHT, BAR_X, 270, BAR_W);
    let (under, ink) = if n.failed {
        (word(c"재생하지 못했습니다").as_ptr(), 0xff8f86)
    } else if n.waiting {
        (word(c"불러오는 중").as_ptr(), BUTTER)
    } else {
        (n.song.artist.as_ptr(), SOFT)
    };
    told(panel, under, plain(), ink, BAR_X, 306, BAR_W);
    let of = Text::<24>::new().num(n.at + 1, 1).add(b" / ").num(n.count, 1);
    panel.text_at(of.as_ptr(), plain(), FAINT).pos(BAR_X, 350);

    SHOWN.set(shown);
    draw_bar(panel, n, BAR_X, BAR_Y, BAR_W, LINE, SOFT);
    let middle = DECK_W / 2;
    disc(panel, middle - 104, 484, 56, fixed!(foil_icon_back), false, Key::Back.act(0));
    disc(panel, middle + 48, 484, 56, fixed!(foil_icon_next), false, Key::Next.act(0));
    let play = panel.plate(middle - 36, 476, 72, 72, BUTTER, PILL).press(BUTTER_DOWN, Key::Toggle.act(0));
    draw_toggle(play, n.playing);
    follow(n);
}

/// Moves the bar and the time, and nothing else.
fn follow(n: &foil_solo_now_t) {
    let mut shown = SHOWN.get();
    let ms = deck::aimed_ms(n).unwrap_or(n.ms);
    let second = ms / 1000;
    if shown.time.is_none() || second == shown.second {
        return;
    }
    shown.second = second;
    shown.time.words(clock(second).as_ptr());
    if n.song.seconds > 0 {
        unsafe { lv_obj_set_width(shown.fill.0, (shown.room * second.min(n.song.seconds) / n.song.seconds).max(10)) };
    }
    SHOWN.set(shown);
}

// ---------------------------------------------------------------- keys

#[no_mangle]
extern "C" fn ui_tab_solo_key(n: i32) {
    let (what, about) = (n % KEYS, n / KEYS);
    let is = |k: Key| what == k as i32;
    unsafe {
        if is(Key::Page) {
            PAGE.set(PAGE.get() + if about == 1 { 1 } else { -1 });
            return turn();
        }
        if is(Key::Song) {
            foil_solo_play(PAGE.get() * PER_PAGE as i32 + about);
        } else if is(Key::Toggle) {
            foil_solo_toggle();
        } else if is(Key::Back) || is(Key::Next) {
            foil_solo_step(if is(Key::Next) { 1 } else { -1 });
        } else {
            foil_solo_refresh();
        }
    }
    again();
}

#[no_mangle]
extern "C" fn ui_tab_solo_back() -> bool {
    false
}

/// Covers that came are laid on their tiles; the page is drawn again only when its facts changed.
fn hang_covers() {
    let mut shown = SHOWN.get();
    for card in &mut shown.cards {
        let Some(song) = (unsafe { foil_solo_song(card.song).as_ref() }) else { continue };
        let picture = unsafe { foil_solo_cover(song.id.as_ptr()) };
        if !picture.is_null() {
            unsafe { lv_obj_delete(lv_obj_get_child(card.tile.0, 0)) };
            lay(card.tile, picture.cast());
            card.song = -1;
        }
    }
    SHOWN.set(shown);
}

#[no_mangle]
extern "C" fn ui_tab_solo_tick(showing: bool) {
    unsafe {
        let news = foil_solo_tick();
        let n = now();
        if news as u32 & FOIL_SOLO_ART != 0 {
            deck::stir();
        }
        deck::tick(n);
        if !showing {
            LATE.set(false);
            return follow(n); // the widget, when it is there
        }
        if deck::is_held() {
            // What is under the finger stays; the rest is made good when it has gone.
            LATE.set(LATE.get() || news as u32 & FOIL_SOLO_NEWS != 0);
            return follow(n);
        }
        if LATE.replace(false) || news as u32 & FOIL_SOLO_NEWS != 0 || stamp(n) != SHOWN.get().stamp {
            return again();
        }
        if news as u32 & FOIL_SOLO_ART != 0 {
            hang_covers();
        }
        follow(n);
    }
}

// ---------------------------------------------------------------- the widget on the home

/// Changes when the widget has something new to say.
pub fn widget_stamp() -> u32 {
    stamp(now())
}
fn widget_words() -> (*const c_char, *const c_char) {
    let n = now();
    if n.song.id[0] == 0 {
        return (c"음악".as_ptr(), c"노래 듣기".as_ptr());
    }
    (if n.playing { c"재생 중" } else { c"멈춤" }.as_ptr(), n.song.title.as_ptr())
}

/// The largest record whose player fits.
fn largest(w: i32, h: i32) -> i32 {
    (100..=DISC).rev().step_by(4).find(|&size| deck::room(size).0 <= w && deck::room(size).1 <= h).unwrap_or(100)
}

/// The record player itself, alone or with the song and its keys beside it.
pub fn widget(b: Obj, w: i32, h: i32) -> Action {
    let (t, n) = (theme(), now());
    let action = Do::Open.action(Kind::Music as i32);
    if h < 150 {
        let (title, under) = widget_words();
        crate::widgets::fact(b.inner(w, 111), w, fixed!(foil_icon_sound), title, under, None, false);
        return action;
    }
    // The record, and beside it what there is to say when there is room for that.
    let size = largest(if w > 400 { (w - 250).max(150) } else { w - 16 }, h - 16);
    let (wide, tall) = deck::room(size);
    let x = if w > 400 { 16 } else { (w - wide) / 2 };
    let player = deck::put(b, x, (h - tall) / 2, size, t.card, n);
    if is_editing() {
        player.unflag(LV_OBJ_FLAG_CLICKABLE);
    }
    if w < 400 {
        return action;
    }
    let x = x + wide + 22;
    let room = w - x - 26;
    let b = b.inner(w, 218);
    if n.song.id[0] == 0 {
        b.text(c"음악", bold(24), t.ink).pos(x, 62);
        b.text(c"누르면 노래를 고릅니다", plain(), t.quiet).pos(x, 98);
        return action;
    }
    told(b, n.song.title.as_ptr(), bold(25), t.ink, x, 26, room);
    told(b, n.song.artist.as_ptr(), plain(), t.quiet, x, 60, room);
    draw_bar(b, n, x, 104, room, t.line, t.quiet);
    let key = |i: i32, at: i32, size: i32, ground: u32, down: u32| {
        let k = b.plate(x + room / 2 + at - size / 2, 184 - size / 2, size, size, ground, PILL);
        if is_editing() { k.unflag(LV_OBJ_FLAG_CLICKABLE) } else { k.press(down, Do::Music.action(i)) }
    };
    key(2, -72, 48, t.paper, t.line).icon(fixed!(foil_icon_back), t.ink).center();
    draw_toggle(key(0, 0, 60, BUTTER, BUTTER_DOWN), n.playing);
    key(1, 72, 48, t.paper, t.line).icon(fixed!(foil_icon_next), t.ink).center();
    follow(n);
    action
}
pub fn widget_key(n: i32) {
    unsafe { if n == 0 { foil_solo_toggle() } else { foil_solo_step(if n == 1 { 1 } else { -1 }) } }
}
