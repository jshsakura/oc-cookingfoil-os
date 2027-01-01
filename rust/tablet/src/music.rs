//! The music player: the songs on the device and on its card, beside a record player. The room is dark in
//! either theme. The songs are found by core/music_files.c, the sound is core/music_play.c.

use core::ffi::{c_char, c_void, CStr};

use crate::c::*;
use crate::dash::Kind;
use crate::deck;
use crate::frame::{is_tall, page_stage, EDGE, HEAD, TOP};
use crate::home::{holds_still, is_editing, Do};
use crate::lv::*;
use crate::parts;
use crate::text::Text;

/// What a song without a cover is wrapped in.
const SLEEVES: [u32; 7] = [0xb9c8f0, 0xffc23d, 0x9fd3c7, 0xf4b6c2, 0xcdbdf2, 0xd6e9a8, 0xf6c9a0];

const ACROSS: i32 = 3;
const PER_PAGE: usize = 6;
const COVER: i32 = FOIL_SLEEVE as i32;
const TALL: i32 = 236;
/// Between two covers, and how far in the first begins on the card they lie on.
const PITCH: i32 = 153;
const INSET: i32 = 13;
/// How wide that card is beside the player.
pub const SHELF: i32 = ACROSS * PITCH - 12 + 2 * INSET;
/// The record player, as large as it was designed, and as it lies over the songs.
const PLAYER_W: i32 = 350;
const SMALL_W: i32 = 270;
/// How high it is to look as it was designed, and how wide.
fn tall_of(wide: i32) -> i32 {
    wide * 342 / PLAYER_W * deck::shape() / 1000
}
fn wide_of(tall: i32) -> i32 {
    tall * PLAYER_W / 342 * 1000 / deck::shape()
}
pub const DECK_H: i32 = 264 + 28;

/// The card of the songs: left, top, wide, and from one cover to the next.
pub fn shelf_at() -> (i32, i32, i32, i32) {
    let top = TOP;
    if !is_tall() {
        return (EDGE, top, SHELF, PITCH);
    }
    let wide = stage().page_w - 2 * EDGE;
    (EDGE, top + DECK_H + 12, wide, (wide - 2 * INSET - COVER) / (ACROSS - 1))
}
fn cover_at(slot: i32) -> (i32, i32) {
    let (x, y, _, pitch) = shelf_at();
    (x + INSET + slot % ACROSS * pitch, y + HEAD + 4 + slot / ACROSS * TALL)
}
/// What a press on these pages does; `n` says with what.
#[derive(Clone, Copy)]
#[rustfmt::skip]
enum Key { Page, Song, Toggle, Back, Next, Again, Store }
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
static NOW: Kept<foil_music_now_t> = Kept::new(unsafe { core::mem::zeroed() });

pub fn now() -> &'static foil_music_now_t {
    unsafe {
        foil_music_now(NOW.at());
        &*NOW.at()
    }
}
/// The screen is about to change: nothing on it may be touched any more.
pub fn forget() {
    SHOWN.set(NOTHING);
}
/// Everything that decides what the player looks like, except where in the song it is.
fn stamp(n: &foil_music_now_t) -> u32 {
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

/// One line of what a file says of itself, which is nobody's to translate.
fn told(on: Obj, words: *const c_char, font: *const c_void, ink: u32, x: i32, y: i32, width: i32) {
    on.own_line(words, font, ink, x, y, width);
}

/// A key as wide as it is told, words in its middle. They stand as they are: word() is the caller's.
fn key(on: Obj, x: i32, y: i32, w: i32, h: i32, text: *const c_char, lit: bool, action: Action) -> Obj {
    let (ground, down, ink) = if lit { (accent(), accent_down(), INK) } else { (theme().card, theme().line, theme().ink) };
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
    let k = on.plate(x, y, size, size, if lit { accent() } else { theme().line }, PILL).press(if lit { accent_down() } else { theme().quiet }, action);
    k.icon(icon, if lit { INK } else { theme().ink }).center();
}

#[no_mangle]
extern "C" fn ui_tab_music() {
    page_stage();
    unsafe { foil_music_open() };
    SHOWN.set(NOTHING);
    draw_library(unsafe { foil_music_count() });
    draw_deck();
}

// ---------------------------------------------------------------- the library

/// What there is to do when there is no song yet.
fn draw_none() {
    let shelf = shelf();
    shelf.plate(0, 0, 84, 84, theme().line, 26).align(LV_ALIGN_CENTER, 0, -120).icon(fixed!(foil_icon_sound), accent()).center();
    shelf.text(c"No music yet", bold(26), theme().ink).align(LV_ALIGN_CENTER, 0, -40);
    let how = shelf.text(c"Get some in the store, or put your own\nin the folder music of the SD card", plain(), theme().quiet).align(LV_ALIGN_CENTER, 0, 14);
    unsafe { lv_obj_set_style_text_align(how.0, LV_TEXT_ALIGN_CENTER, 0) };
    let (middle, y) = (shelf_at().2 / 2, (stage().page_h - shelf_at().1 - TOP) / 2 + 68);
    key(shelf, middle - 186, y, 230, 52, word(c"Get from the store").as_ptr(), true, Key::Store.act(0));
    key(shelf, middle + 56, y, 130, 52, word(c"Look again").as_ptr(), false, Key::Again.act(0)).ground(theme().line);
}

/// The card of the songs, from the head of the page to its foot.
fn shelf() -> Obj {
    let (x, y, wide, _) = shelf_at();
    Obj::root().plate(x, y, wide, stage().page_h - y - TOP, theme().card, CARD)
}

fn head(count: Option<i32>) {
    let (x, y, _, _) = shelf_at();
    parts::heard(false, count, x, y);
}

fn draw_library(count: i32) {
    let root = Obj::root();
    if count == 0 && unsafe { foil_music_ready() } {
        draw_none();
        return head(None);
    }
    let mut shown = NOTHING;
    shelf();
    if count == 0 {
        // Where the songs will be, while they are looked for.
        for slot in 0..PER_PAGE as i32 {
            let (x, y) = cover_at(slot);
            root.plate(x, y, COVER, COVER, theme().line, CARD);
        }
        return head(None);
    }
    let pages = (count + PER_PAGE as i32 - 1) / PER_PAGE as i32;
    let page = PAGE.get().clamp(0, pages - 1);
    PAGE.set(page);
    let playing = now();
    for (slot, card) in shown.cards.iter_mut().enumerate() {
        let at = page * PER_PAGE as i32 + slot as i32;
        let Some(song) = (unsafe { foil_music_song(at).as_ref() }) else { break };
        let (x, y) = cover_at(slot as i32);
        let color = sleeve(song.id.as_ptr());
        let tile = root.plate(x, y, COVER, COVER, color, CARD).press(shade(color, 85), Key::Song.act(slot as i32));
        let picture = if song.cover { unsafe { foil_music_cover(song.id.as_ptr()) } } else { core::ptr::null() };
        if picture.is_null() {
            tile.icon(fixed!(foil_icon_sound), INK).center();
        } else {
            lay(tile, picture.cast());
        }
        let on = unsafe { CStr::from_ptr(song.id.as_ptr()) == CStr::from_ptr(playing.song.id.as_ptr()) };
        if on {
            root.plate(x - 4, y - 4, COVER + 8, COVER + 8, theme().paper, CARD + 4).opacity(0).outline(accent(), 3).unflag(LV_OBJ_FLAG_CLICKABLE);
        }
        told(root, song.title.as_ptr(), bold(20), theme().ink, x, y + COVER + 9, COVER);
        told(root, song.artist.as_ptr(), plain(), theme().quiet, x, y + COVER + 36, COVER);
        *card = Card { song: if song.cover && picture.is_null() { at } else { -1 }, tile };
    }
    let (x, y, wide, _) = shelf_at();
    // With the keys to the other pages there is no room for how many there are.
    head((pages == 1).then_some(count));
    parts::on_card(|| {
        let keys = root.row(8);
        parts::turner(keys, page, pages, |to| Key::Page.act((to > page) as i32));
        parts::round(keys, fixed!(foil_icon_shop), Some(Key::Store.act(0)));
        parts::round(keys, fixed!(foil_icon_again), Some(Key::Again.act(0)));
        parts::corner(keys, x + wide, y);
    });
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
    foil_music_seek(now().song.seconds * 1000 / wide * (p.x - bar.x1).clamp(0, wide));
}

/// How far the song is: a bar one can touch, and the two times under it.
fn draw_bar(on: Obj, n: &foil_music_now_t, x: i32, y: i32, wide: i32, line: u32, ink: u32) {
    let track = on.plate(x, y, wide, 10, line, PILL).flag(LV_OBJ_FLAG_CLICKABLE).on(LV_EVENT_CLICKED, sought, 0);
    unsafe { lv_obj_set_ext_click_area(track.0, 18) };
    let fill = track.plate(0, 0, 10, 10, accent(), PILL).unflag(LV_OBJ_FLAG_CLICKABLE);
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

fn size_of_deck() -> (i32, i32) {
    let wide = if is_tall() { SMALL_W } else { PLAYER_W };
    (wide, tall_of(wide))
}
/// While the tablet starts, when nobody waits for it yet.
pub fn prepare() {
    deck::prepare(size_of_deck(), theme().card);
}
fn draw_deck() {
    let (n, t) = (now(), theme());
    let mut shown = SHOWN.get();
    shown.stamp = stamp(n);
    let page = stage();
    // Beside the songs with its words under it, or over them with its words beside it.
    let over = is_tall();
    let left = if over { EDGE } else { EDGE + SHELF + 12 };
    let wide = page.page_w - EDGE - left;
    let (top, tall) = if over { (TOP, DECK_H) } else { (TOP, page.page_h - 2 * TOP) };
    let panel = Obj::root().plate(left, top, wide, tall, t.card, CARD);
    let chosen = n.song.id[0] != 0;
    let size = size_of_deck();
    deck::put(panel, (if over { 14 } else { (wide - PLAYER_W) / 2 }, 14), size, t.card, n);
    let (x, room) = if over { (14 + size.0 + 20, wide - size.0 - 54) } else { ((wide - PLAYER_W) / 2, PLAYER_W) };
    let mut y = if over { 34 } else { 14 + size.1 + 14 };
    if !chosen {
        let words = panel.text(c"Pick a song", bold(22), t.ink);
        if over { words.align(LV_ALIGN_LEFT_MID, x, 0) } else { words.align(LV_ALIGN_TOP_MID, 0, y + 50) };
        SHOWN.set(shown);
        return;
    }
    let of = Text::<24>::new().num(n.at + 1, 1).add(b" / ").num(n.count, 1);
    panel.text_at(of.as_ptr(), plain(), t.quiet).align(LV_ALIGN_TOP_RIGHT, x + room - wide, y + 32);
    told(panel, n.song.title.as_ptr(), bold(24), t.ink, x, y, room);
    let (under, ink) = if n.failed {
        (word(c"Could not play it").as_ptr(), ALERT)
    } else if n.waiting {
        (word(c"Loading...").as_ptr(), t.ink)
    } else {
        (n.song.artist.as_ptr(), t.quiet)
    };
    told(panel, under, plain(), ink, x, y + 32, room - 90);
    SHOWN.set(shown);
    y += 72;
    draw_bar(panel, n, x, y, room, t.line, t.quiet);
    let (middle, y) = (x + room / 2, y + if over { 84 } else { 70 });
    disc(panel, middle - 104, y - 26, 52, fixed!(foil_icon_back), false, Key::Back.act(0));
    disc(panel, middle + 52, y - 26, 52, fixed!(foil_icon_next), false, Key::Next.act(0));
    let play = panel.plate(middle - 32, y - 32, 64, 64, accent(), PILL).press(accent_down(), Key::Toggle.act(0));
    draw_toggle(play, n.playing);
    follow(n);
}

/// Moves the bar and the time, and nothing else.
fn follow(n: &foil_music_now_t) {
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

/// The song that was asked for in the store. It plays as soon as the folder has been looked through again.
static WANTED: Kept<Option<Text<112>>> = Kept::new(None);
#[no_mangle]
unsafe extern "C" fn ui_tab_song(file: *const c_char) {
    WANTED.set(Some(Text::new().add(CStr::from_ptr(file).to_bytes())));
    foil_music_open();
    foil_music_refresh();
    ui_app_show(&raw const ui_app_music);
}
fn play_wanted() {
    if WANTED.get().is_none() || !unsafe { foil_music_ready() } {
        return;
    }
    let Some(file) = WANTED.replace(None) else { return };
    unsafe {
        let at = foil_music_find(file.as_ptr());
        if at >= 0 {
            PAGE.set(at / PER_PAGE as i32);
            foil_music_play(at);
        }
    }
}

#[no_mangle]
extern "C" fn ui_tab_music_key(n: i32) {
    let (what, about) = (n % KEYS, n / KEYS);
    let is = |k: Key| what == k as i32;
    if is(Key::Store) {
        return crate::store::open_music();
    }
    unsafe {
        if is(Key::Page) {
            PAGE.set(PAGE.get() + if about == 1 { 1 } else { -1 });
            return turn();
        }
        if is(Key::Song) {
            foil_music_play(PAGE.get() * PER_PAGE as i32 + about);
        } else if is(Key::Toggle) {
            foil_music_toggle();
        } else if is(Key::Back) || is(Key::Next) {
            foil_music_step(if is(Key::Next) { 1 } else { -1 });
        } else {
            foil_music_refresh();
        }
    }
    again();
}

#[no_mangle]
extern "C" fn ui_tab_music_back() -> bool {
    false
}

/// Covers that came are laid on their tiles; the page is drawn again only when its facts changed.
fn hang_covers() {
    let mut shown = SHOWN.get();
    for card in &mut shown.cards {
        let Some(song) = (unsafe { foil_music_song(card.song).as_ref() }) else { continue };
        let picture = unsafe { foil_music_cover(song.id.as_ptr()) };
        if !picture.is_null() {
            unsafe { lv_obj_delete(lv_obj_get_child(card.tile.0, 0)) };
            lay(card.tile, picture.cast());
            card.song = -1;
        }
    }
    SHOWN.set(shown);
}

#[no_mangle]
extern "C" fn ui_tab_music_tick(showing: bool) {
    unsafe {
        let news = foil_music_tick();
        play_wanted();
        let n = now();
        if news as u32 & FOIL_MUSIC_ART != 0 {
            deck::stir();
        }
        deck::tick(n);
        if !showing {
            LATE.set(false);
            return follow(n); // the widget, when it is there
        }
        if deck::is_held() {
            // What is under the finger stays; the rest is made good when it has gone.
            LATE.set(LATE.get() || news as u32 & FOIL_MUSIC_NEWS != 0);
            return follow(n);
        }
        if LATE.replace(false) || news as u32 & FOIL_MUSIC_NEWS != 0 || stamp(n) != SHOWN.get().stamp {
            return again();
        }
        if news as u32 & FOIL_MUSIC_ART != 0 {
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
        return (word(c"Media").as_ptr(), word(c"Play songs").as_ptr());
    }
    (word(if n.playing { c"Playing" } else { c"Stop" }).as_ptr(), n.song.title.as_ptr())
}

/// On the stage: the player above, the song and its keys under it.
fn on_stage(b: Obj, w: i32, h: i32, n: &foil_music_now_t, action: Action) -> Action {
    const FOOT: i32 = 196;
    let t = theme();
    let size = (w - 40).min(wide_of(h - FOOT - 20));
    let tall = tall_of(size);
    let player = deck::put(b, ((w - size) / 2, 20), (size, tall), t.card, n);
    if is_editing() {
        player.unflag(LV_OBJ_FLAG_CLICKABLE);
    } else {
        holds_still(player);
    }
    let (x, y, room) = (28, h - FOOT + 8, w - 56);
    if n.song.id[0] == 0 {
        b.text(c"Media", bold(28), t.ink).pos(x, y + 44);
        b.text(c"Tap to pick a song", plain(), t.quiet).pos(x, y + 86);
        return action;
    }
    told(b, n.song.title.as_ptr(), bold(25), t.ink, x, y, room);
    told(b, n.song.artist.as_ptr(), plain(), t.quiet, x, y + 34, room);
    draw_bar(b, n, x, y + 70, room, t.line, t.quiet);
    keys_of(b, n, w / 2, y + 142);
    follow(n);
    action
}
fn keys_of(b: Obj, n: &foil_music_now_t, x: i32, y: i32) {
    let t = theme();
    let key = |i: i32, at: i32, size: i32, ground: u32, down: u32| {
        let k = b.plate(x + at - size / 2, y - size / 2, size, size, ground, PILL);
        if is_editing() { k.unflag(LV_OBJ_FLAG_CLICKABLE) } else { k.press(down, Do::Music.action(i)) }
    };
    key(2, -72, 48, t.paper, t.line).icon(fixed!(foil_icon_back), t.ink).center();
    draw_toggle(key(0, 0, 60, accent(), accent_down()), n.playing);
    key(1, 72, 48, t.paper, t.line).icon(fixed!(foil_icon_next), t.ink).center();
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
    if w > 400 && h > 400 {
        return on_stage(b, w, h, n, action);
    }
    // It fills a small widget to its rim. In a wide one there is room beside it for what there is to say.
    let is_wide = w > 400;
    let (x, y) = if is_wide { (12, 12) } else { (0, 0) };
    let size = if is_wide { let tall = h - 24; (wide_of(tall).min(w - 250), tall) } else { (w, h) };
    // Filling the widget, its corners show what the widget lies on.
    let player = deck::put(b, (x, y), size, if is_wide { t.card } else { crate::home::ground() }, n);
    if is_editing() {
        player.unflag(LV_OBJ_FLAG_CLICKABLE);
    } else {
        holds_still(player);
    }
    if !is_wide {
        return action;
    }
    let wide = size.0;
    let x = x + wide + 22;
    let room = w - x - 26;
    let b = b.inner(w, 218);
    if n.song.id[0] == 0 {
        b.text(c"Media", bold(24), t.ink).pos(x, 62);
        b.text(c"Tap to pick a song", plain(), t.quiet).pos(x, 98);
        return action;
    }
    told(b, n.song.title.as_ptr(), bold(25), t.ink, x, 26, room);
    told(b, n.song.artist.as_ptr(), plain(), t.quiet, x, 60, room);
    draw_bar(b, n, x, 104, room, t.line, t.quiet);
    keys_of(b, n, x + room / 2, 184);
    follow(n);
    action
}
pub fn widget_key(n: i32) {
    unsafe { if n == 0 { foil_music_toggle() } else { foil_music_step(if n == 1 { 1 } else { -1 }) } }
}
