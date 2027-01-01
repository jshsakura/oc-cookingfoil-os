//! News: the feeds a person registered, their stories side by side, and one of them to read. The
//! fetching is core/hub_feed.c, the reading of what comes feed.rs.

use core::ffi::{c_char, CStr};

use crate::c::*;
use crate::frame::{is_tall, page_stage, BODY, EDGE, HEAD, TOP};
use crate::home::Do;
use crate::lv::*;
use crate::parts::{self, Look};
use crate::text::Text;

const CARD_H: i32 = 156;
const GAP: i32 = 12;
/// Where the cards of the stories begin on that of the page.
const LEFT: i32 = EDGE + 14;
const PICTURE: i32 = 240;
/// A paragraph longer than this is shown in two.
const PARAGRAPH: usize = 1600;

/// What a press on these pages does; `n` says with what.
#[derive(Clone, Copy)]
enum Key { Feed, Story, Page, Add, Remove, Again }
impl Key {
    fn act(self, n: i32) -> Action {
        act(A_TOOL, self as i32 + n * 16)
    }
}

#[derive(Clone, Copy)]
struct Choice {
    /// Which feed is shown, or -1 for all of them.
    feed: i32,
    page: i32,
    /// The story that is read, or -1.
    open: i32,
    removing: bool,
}
const START: Choice = Choice { feed: -1, page: 0, open: -1, removing: false };
static CHOICE: Kept<Choice> = Kept::new(START);
static SEEN: Kept<i32> = Kept::new(-1);
static READ: Kept<bool> = Kept::new(false);
static REFUSED: Kept<bool> = Kept::new(false);

pub fn story(index: i32) -> Option<foil_story_t> {
    let mut s = core::mem::MaybeUninit::<foil_story_t>::zeroed();
    unsafe { foil_story(index, s.as_mut_ptr()).then(|| s.assume_init()) }
}
fn feeds() -> impl Iterator<Item = &'static foil_feed_t> {
    (0..unsafe { foil_feed_count() }).map_while(|i| unsafe { foil_feed(i).as_ref() })
}
/// The name it gives itself, or its address until that is known.
fn name_of(f: &foil_feed_t) -> *const c_char {
    if f.name[0] != 0 {
        return f.name.as_ptr();
    }
    let url = unsafe { CStr::from_ptr(f.url.as_ptr()) }.to_bytes();
    let skip = url.windows(3).position(|w| w == b"://").map_or(0, |at| at + 3);
    unsafe { f.url.as_ptr().add(skip) }
}

/// A person's or a stranger's words: never looked up in the dictionary, on so many lines, with dots at the end.
pub fn lines(on: Obj, words: *const c_char, font: *const core::ffi::c_void, ink: u32, at: (i32, i32), width: i32, most: i32) -> Obj {
    let l = on.line(c"".as_ptr(), font, ink, at.0, at.1, width);
    unsafe { lv_obj_set_size(l.0, width, lv_font_get_line_height(font) * most) };
    l.words(words);
    l
}

/// The picture of a story, or its first letter on a colour. It is asked for when it is not here.
pub fn picture(on: Obj, index: i32, s: &foil_story_t, x: i32, y: i32, size: i32) {
    let mut g: foil_game_t = unsafe { core::mem::zeroed() };
    let copy = |to: &mut [c_char], from: *const c_char| {
        let from = unsafe { CStr::from_ptr(from) }.to_bytes();
        let mut n = from.len().min(to.len() - 1);
        while n > 0 && n < from.len() && from[n] & 0xc0 == 0x80 {
            n -= 1;
        }
        to.iter_mut().zip(&from[..n]).for_each(|(to, &b)| *to = b as c_char);
    };
    copy(&mut g.name, s.title);
    copy(&mut g.file, s.art);
    let (tile, has_art) = crate::games::cover(on, &g, x, y, size, size / 2);
    tile.unflag(LV_OBJ_FLAG_CLICKABLE);
    if !has_art {
        unsafe { foil_story_art_want(index) };
    }
}

/// Who wrote it and how long ago.
pub fn source(s: &foil_story_t) -> Text<120> {
    let mut when = [0 as c_char; 32];
    let when = unsafe {
        ui_since(s.when, when.as_mut_ptr(), when.len());
        CStr::from_ptr(when.as_ptr())
    };
    let name = feeds().nth(s.feed as usize).map_or(c"", |f| unsafe { CStr::from_ptr(name_of(f)) });
    let t = Text::new().add(name.to_bytes());
    if when.is_empty() { t } else { t.add(b"  ").add(when.to_bytes()) }
}

#[no_mangle]
extern "C" fn ui_tab_news() {
    page_stage();
    SEEN.set(unsafe { foil_feed_seen() });
    let c = CHOICE.get();
    if let Some(s) = story(c.open) {
        return draw_story(c.open, &s);
    }
    draw_list(Choice { open: -1, ..c });
}

// ---------------------------------------------------------------- the stories

fn draw_list(mut c: Choice) {
    parts::page(c"News", None);
    let (t, root) = (theme(), Obj::root());
    let count = unsafe { foil_feed_count() };
    if count == 0 {
        CHOICE.set(START);
        let why = if REFUSED.get() { c"That is not an address. Check it again." } else { c"Add the address of a blog or a news site\nand its new stories gather here" };
        return parts::nothing(BODY + parts::LINE, fixed!(foil_icon_world), c"No RSS yet", why.as_ptr(), Some((fixed!(foil_icon_plus), c"Add address", Key::Add.act(0))));
    }
    c.feed = c.feed.min(count - 1);
    let shown = || (0..unsafe { foil_story_count() }).filter_map(story_of(c.feed));
    let total = shown().count() as i32;
    let (across, per_page) = if is_tall() { (1, 5) } else { (2, 6) };
    let wide = (stage().page_w - 2 * LEFT - (across - 1) * GAP) / across;
    let pages = (total + per_page - 1) / per_page;
    c.page = c.page.clamp(0, (pages - 1).max(0));
    CHOICE.set(c);

    let keys = root.row(10);
    if c.removing {
        parts::pill(keys, None, c"Cancel", Look::Plain, Key::Feed.act(c.feed + 1));
        parts::pill(keys, Some(fixed!(foil_icon_trash)), c"Remove this RSS", Look::Main, Key::Remove.act(1));
    } else {
        parts::turner(keys, c.page, pages, |to| Key::Page.act(to));
        if c.feed >= 0 {
            parts::round(keys, fixed!(foil_icon_trash), Some(Key::Remove.act(0)));
        }
        parts::round(keys, fixed!(foil_icon_again), Some(Key::Again.act(0)));
        parts::round(keys, fixed!(foil_icon_plus), (count < FOIL_FEEDS as i32).then(|| Key::Add.act(0)));
    }
    parts::corner(keys, stage().page_w - EDGE, TOP);
    unsafe { lv_obj_update_layout(keys.0) };

    // The feeds, in a strip that is pushed sideways when they are many.
    const X: i32 = 126;
    let room = stage().page_w - EDGE - parts::KEYS_IN - X - GAP - unsafe { lv_obj_get_width(keys.0) };
    let strip = root.plate(X, TOP + 9, room, 46, t.paper, 0).flag(LV_OBJ_FLAG_SCROLLABLE);
    unsafe {
        lv_obj_set_scroll_dir(strip.0, LV_DIR_HOR);
        lv_obj_set_scrollbar_mode(strip.0, LV_SCROLLBAR_MODE_OFF);
    }
    let row = strip.row(8);
    let look = |is: bool| if is { Look::Chosen } else { Look::Plain };
    parts::pill(row, None, c"All", look(c.feed < 0), Key::Feed.act(0));
    for (i, f) in (0..).zip(feeds()) {
        let name = Text::<28>::new().add(unsafe { CStr::from_ptr(name_of(f)) }.to_bytes());
        parts::own_pill(row, unsafe { CStr::from_ptr(name.as_ptr()) }, look(c.feed == i), Key::Feed.act(i + 1));
    }

    if total == 0 {
        return draw_none(c.feed);
    }
    for (n, (i, s)) in (0..per_page).zip(shown().skip((c.page * per_page) as usize)) {
        draw_card(root, i, &s, (LEFT + n % across * (wide + GAP), BODY + n / across * (CARD_H + GAP)), wide);
    }
}

fn story_of(feed: i32) -> impl Fn(i32) -> Option<(i32, foil_story_t)> {
    move |i| story(i).filter(|s| feed < 0 || s.feed == feed).map(|s| (i, s))
}

fn draw_card(on: Obj, i: i32, s: &foil_story_t, (x, y): (i32, i32), wide: i32) {
    let t = theme();
    let b = on.plate(x, y, wide, CARD_H, t.card, CARD).press(t.line, Key::Story.act(i));
    let side = CARD_H - 28;
    picture(b, i, s, 14, 14, side);
    let left = 14 + side + 18;
    let room = wide - left - 18;
    lines(b, s.title, bold(20), t.ink, (left, 18), room, 3);
    lines(b, source(s).as_ptr(), plain(), t.quiet, (left, CARD_H - 40), room, 1);
}

/// Why there is nothing to read.
fn draw_none(feed: i32) {
    let state = match feed {
        ..0 if feeds().any(|f| f.state == FOIL_FEED_WAITING) => FOIL_FEED_WAITING,
        ..0 => FOIL_FEED_AWAY,
        i => feeds().nth(i as usize).map_or(FOIL_FEED_WAITING, |f| f.state),
    };
    let online = unsafe { foil_wifi_state() } == FOIL_WIFI_UP;
    let (head, words) = match state {
        _ if !online => (c"Wi-Fi is not connected", c"New stories load once it is connected"),
        FOIL_FEED_WAITING => (c"Loading new stories", c"One moment"),
        FOIL_FEED_NOT_ONE => (c"No RSS found there", c"Check the address and add it again"),
        FOIL_FEED_READY => (c"No stories yet", c"New stories will show up here"),
        _ => (c"The stories did not load", c"It will be tried again shortly"),
    };
    parts::nothing(BODY + parts::LINE, fixed!(foil_icon_world), head, words.as_ptr(), None);
}

// ---------------------------------------------------------------- one of them

fn draw_story(i: i32, s: &foil_story_t) {
    let (t, root) = (theme(), Obj::root());
    let (tall, foot) = (is_tall(), stage().page_h - TOP);
    picture(root, i, s, EDGE, TOP, PICTURE);
    if unsafe { *s.link } != 0 {
        const CODE: i32 = 194;
        let b = if tall {
            root.plate(EDGE + PICTURE + GAP, TOP, stage().page_w - 2 * EDGE - PICTURE - GAP, PICTURE, t.card, CARD)
        } else {
            root.plate(EDGE, TOP + PICTURE + GAP, PICTURE, foot - TOP - PICTURE - GAP, t.card, CARD)
        };
        Obj(unsafe { ui_code(b.0, s.link, CODE) }).align(LV_ALIGN_TOP_MID, 0, 12);
        b.text(c"Read it on a phone", plain(), t.quiet).align(LV_ALIGN_BOTTOM_MID, 0, -11);
    }
    // The words right of the picture, or under it.
    let (x, y) = if tall { (EDGE, TOP + PICTURE + GAP) } else { (EDGE + PICTURE + GAP, TOP) };
    let wide = stage().page_w - x - EDGE;
    root.plate(x, y, wide, foot - y, t.card, CARD);
    lines(root, source(s).as_ptr(), plain(), t.quiet, (x + 30, y + 22), wide - 30 - 140, 1);
    parts::on_card(|| {
        let (keys, count) = (root.row(8), unsafe { foil_story_count() });
        parts::round(keys, fixed!(foil_icon_back), (i > 0).then(|| Key::Story.act(i - 1)));
        parts::round(keys, fixed!(foil_icon_next), (i + 1 < count).then(|| Key::Story.act(i + 1)));
        parts::corner(keys, x + wide, y);
    });
    let y = y + HEAD;
    let page = root.plate(x, y, wide, foot - y, t.card, CARD).flag(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    unsafe {
        lv_obj_set_scroll_dir(page.0, LV_DIR_VER);
        lv_obj_set_scrollbar_mode(page.0, LV_SCROLLBAR_MODE_OFF);
    }
    let room = wide - 60;
    let mut y = 10;
    y = paragraph(page, unsafe { CStr::from_ptr(s.title) }.to_bytes(), bold(28), t.ink, y, room, 6) + 22;
    // One label for each paragraph: only those in sight are drawn.
    let mut left = unsafe { CStr::from_ptr(s.text) }.to_bytes();
    while !left.is_empty() {
        let end = left.windows(2).position(|w| w == b"\n\n").unwrap_or(left.len());
        let mut take = end.min(PARAGRAPH);
        while take > 0 && take < left.len() && left[take] & 0xc0 == 0x80 {
            take -= 1;
        }
        y = paragraph(page, &left[..take], plain(), t.ink, y, room, 9) + 20;
        left = left[take..].trim_ascii_start();
    }
    page.plate(0, y, 1, 14, t.card, 0); // air under the last line
}

/// Wrapped text. Where it ends.
fn paragraph(on: Obj, words: &[u8], font: *const core::ffi::c_void, ink: u32, y: i32, width: i32, space: i32) -> i32 {
    let l = on.text(c"", font, ink).pos(30, y);
    unsafe {
        lv_obj_set_width(l.0, width);
        lv_obj_set_style_text_line_space(l.0, space, 0);
        l.words(Text::<{ PARAGRAPH + 4 }>::new().add(words).as_ptr());
        lv_obj_update_layout(l.0);
        y + lv_obj_get_height(l.0)
    }
}

// ---------------------------------------------------------------- keys

unsafe extern "C" fn typed(text: *const c_char) {
    let is_new = foil_feed_add(text);
    REFUSED.set(!is_new);
    if is_new {
        CHOICE.set(Choice { feed: foil_feed_count() - 1, ..START });
    }
    ui_app_show(&raw const ui_app_news);
}

/// Opens one from the home.
pub fn open(index: i32) {
    CHOICE.set(Choice { open: index, ..START });
    unsafe { ui_app_show(&raw const ui_app_news) };
}

#[no_mangle]
extern "C" fn ui_tab_news_key(n: i32) {
    let (what, about) = (n % 16, n / 16);
    let c = CHOICE.get();
    let is = |k: Key| what == k as i32;
    if is(Key::Add) {
        unsafe {
            ui_keys_begin_long(c"RSS or site address".as_ptr(), c"".as_ptr(), Some(typed));
            ui_keys_english();
            return ui_go(S_KEYS);
        }
    }
    if is(Key::Again) {
        unsafe { foil_feed_refresh() };
        return;
    }
    CHOICE.set(if is(Key::Feed) {
        Choice { feed: about - 1, ..START }
    } else if is(Key::Story) {
        Choice { open: about, ..c }
    } else if is(Key::Page) {
        Choice { page: about, ..c }
    } else if about == 0 {
        Choice { removing: true, ..c }
    } else {
        unsafe { foil_feed_remove(c.feed) };
        START
    });
    turn();
}

#[no_mangle]
extern "C" fn ui_tab_news_back() -> bool {
    let c = CHOICE.get();
    if c.open < 0 && !c.removing {
        return false;
    }
    CHOICE.set(Choice { open: -1, removing: false, ..c });
    turn();
    true
}

#[no_mangle]
extern "C" fn ui_tab_news_tick(showing: bool) {
    unsafe {
        if !READ.replace(true) {
            foil_feed_open();
        }
        foil_feed_tick();
        if !showing {
            CHOICE.set(Choice { removing: false, ..CHOICE.get() });
            return;
        }
        // Nobody wants the page they read to be pulled away. A list waits for the finger.
        let pressed = lv_indev_get_state(lv_indev_get_next(core::ptr::null_mut())) == LV_INDEV_STATE_PRESSED;
        if CHOICE.get().open < 0 && !pressed && foil_feed_seen() != SEEN.get() {
            again();
        }
    }
}

// ---------------------------------------------------------------- the widget on the home

pub fn widget_stamp() -> u32 {
    unsafe { foil_feed_seen() as u32 }
}

/// Fills the card with as many as there is room for.
pub fn widget(b: Obj, w: i32, h: i32, key_room: i32) -> Action {
    let t = theme();
    let action = Do::Open.action(crate::dash::Kind::News as i32);
    if unsafe { foil_story_count() } == 0 {
        if h < 130 {
            return crate::widgets::opener(b, w, h, crate::dash::Kind::News);
        }
        let words = if unsafe { foil_feed_count() } == 0 { c"Add an RSS address" } else { c"Loading new stories" };
        b.badge(fixed!(foil_icon_world), 48).align(LV_ALIGN_CENTER, 0, -22);
        b.text(words, plain(), t.quiet).align(LV_ALIGN_CENTER, 0, 28);
        return action;
    }
    let small = |i: i32, x: i32, y: i32, wide: i32, side: i32| {
        let Some(s) = story(i) else { return };
        let k = b.plate(x, y, wide, side + 12, t.card, 20);
        if crate::home::is_editing() {
            k.unflag(LV_OBJ_FLAG_CLICKABLE);
        } else {
            crate::home::holds(k.press(t.line, Do::Story.action(i)));
        }
        picture(k, i, &s, 6, 6, side);
        lines(k, s.title, bold(18), t.ink, (side + 20, 8), wide - side - 30, 2);
        if side > 70 {
            lines(k, source(&s).as_ptr(), plain(), t.quiet, (side + 20, side - 18), wide - side - 30, 1);
        }
    };
    if h < 220 {
        small(0, 8 + key_room, (h - 88) / 2, w - 16 - key_room, 76);
    } else if w < 400 {
        let Some(s) = story(0) else { return action };
        // The picture as large as the words leave it.
        let side = (w - 36).min(h - 130).max(90);
        picture(b, 0, &s, 18, 18, side);
        if w - side > 130 {
            lines(b, source(&s).as_ptr(), plain(), t.quiet, (side + 32, 22), w - side - 50, 3);
        }
        lines(b, s.title, bold(20), t.ink, (20, side + 30), w - 40, ((h - side - 42) / 27).clamp(1, 4));
        return Do::Story.action(0);
    } else {
        b.text(c"News", bold(22), t.ink).pos(24 + key_room, 14);
        b.text(c"See all", plain(), t.quiet).align(LV_ALIGN_TOP_RIGHT, -24, 16);
        let columns = if w > 800 { 2 } else { 1 };
        let wide = (w - 32) / columns;
        for i in 0..columns * ((h - 52) / 90) {
            small(i, 16 + i % columns * wide, 48 + i / columns * 90, wide, 76);
        }
    }
    action
}
