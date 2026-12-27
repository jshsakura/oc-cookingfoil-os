//! What each widget of the home shows, and what pressing it does.

use core::ffi::{c_char, CStr};

use crate::c::*;
use crate::dash::Kind;
use crate::frame::{clock_words, status};
use crate::news;
use crate::store::as_game;
use crate::home::{holds, is_editing, Do, GAP};
use crate::lv::*;
use crate::solo;
use crate::text::Text;
use crate::{airs, bits, cards, faces, gadgets, games, toys};

/// A widget at least this high has room for more, and one less wide than NARROW only for one thing.
const TALL: i32 = 130;
const NARROW: i32 = 200;
/// How high the ones are that are one line with a picture.
const LINE: i32 = 111;
/// While arranging, what stands at a corner makes way for the key there.
const KEY_ROOM: i32 = 26;

pub fn key_room() -> i32 {
    if is_editing() { KEY_ROOM } else { 0 }
}

/// Its picture and name.
pub fn face(kind: Kind) -> (Fixed, &'static CStr) {
    match kind {
        Kind::Resume => (fixed!(foil_icon_pad), c"이어서 하기"),
        Kind::Games => (fixed!(foil_icon_games), c"쿠킹호일"),
        Kind::Clock => (fixed!(foil_icon_clock), c"시계"),
        Kind::Weather => (fixed!(foil_icon_sky), c"날씨"),
        Kind::Storage => (fixed!(foil_icon_box), c"저장 공간"),
        Kind::Hub => (fixed!(foil_icon_link), c"연결 상태"),
        Kind::Download => (fixed!(foil_icon_grid), c"다운로드"),
        Kind::Chat => (fixed!(foil_icon_chat), c"대화"),
        Kind::Store => (fixed!(foil_icon_shop), c"스토어"),
        Kind::Saves => (fixed!(foil_icon_box), c"세이브"),
        Kind::Apps => (fixed!(foil_icon_apps), c"앱"),
        Kind::Note => (fixed!(foil_icon_note), c"메모"),
        Kind::Todo => (fixed!(foil_icon_todo), c"할 일"),
        Kind::Timer => (fixed!(foil_icon_timer), c"타이머"),
        Kind::Days => (fixed!(foil_icon_cal), c"달력"),
        Kind::Music => (fixed!(foil_icon_sound), c"음악"),
        Kind::News => (fixed!(foil_icon_world), c"뉴스"),
        Kind::Fresh => (fixed!(foil_icon_star), c"새 게임"),
        Kind::Best => (fixed!(foil_icon_aim), c"추천 게임"),
        Kind::World => (fixed!(foil_icon_globe), c"세계 시계"),
        Kind::Today => (fixed!(foil_icon_dice), c"오늘의 게임"),
        Kind::Gauges => (fixed!(foil_icon_bolt), c"기기 상태"),
        Kind::Dial => (fixed!(foil_icon_watch), c"바늘 시계"),
        Kind::Moon => (fixed!(foil_icon_moon), c"달 모양"),
        Kind::Graph => (fixed!(foil_icon_warm), c"기온 그래프"),
        Kind::Year => (fixed!(foil_icon_apps), c"올해"),
        Kind::Quick => (fixed!(foil_icon_sun), c"빠른 조절"),
        Kind::Library => (fixed!(foil_icon_games), c"게임 구성"),
        Kind::Wall => (fixed!(foil_icon_grid), c"표지 벽"),
        Kind::Alarm => (fixed!(foil_icon_alarm), c"알람"),
        Kind::Dice => (fixed!(foil_icon_dice), c"주사위"),
        Kind::Light => (fixed!(foil_icon_light), c"조명"),
        Kind::Calc => (fixed!(foil_icon_calc), c"계산기"),
        Kind::Pomo => (fixed!(foil_icon_tomato), c"뽀모도로"),
        Kind::Watch => (fixed!(foil_icon_watch), c"스톱워치"),
        Kind::Record => (fixed!(foil_icon_wave), c"녹음"),
        Kind::Term => (fixed!(foil_icon_term), c"터미널"),
        Kind::Flip => (fixed!(foil_icon_clock), c"넘김 시계"),
        Kind::Ring => (fixed!(foil_icon_watch), c"고리 시계"),
        Kind::Binary => (fixed!(foil_icon_bars), c"이진 시계"),
        Kind::Date => (fixed!(foil_icon_cal), c"날짜"),
        Kind::Week => (fixed!(foil_icon_cal), c"이번 주"),
        Kind::Hours => (fixed!(foil_icon_bars), c"하루 진행"),
        Kind::Weekend => (fixed!(foil_icon_star), c"주말까지"),
        Kind::Feels => (fixed!(foil_icon_warm), c"체감 온도"),
        Kind::Humid => (fixed!(foil_icon_drop), c"습도"),
        Kind::Wind => (fixed!(foil_icon_wind), c"바람"),
        Kind::Rain => (fixed!(foil_icon_rain), c"비 올 확률"),
        Kind::Wear => (fixed!(foil_icon_sun), c"오늘 옷차림"),
        Kind::Cover => (fixed!(foil_icon_sound), c"앨범 표지"),
        Kind::Press => (fixed!(foil_icon_world), c"기사 목록"),
        Kind::Poster => (fixed!(foil_icon_slide), c"표지 액자"),
        Kind::Recent => (fixed!(foil_icon_games), c"최근 게임"),
        Kind::Battery => (fixed!(foil_icon_bolt), c"배터리"),
        Kind::Signal => (fixed!(foil_icon_wifi), c"와이파이"),
        Kind::Sound => (fixed!(foil_icon_sound), c"소리"),
        Kind::Bright => (fixed!(foil_icon_sun), c"밝기"),
        Kind::Theme => (fixed!(foil_icon_paint), c"화면 색"),
        Kind::Fortune => (fixed!(foil_icon_talk), c"오늘의 한마디"),
        Kind::Coin => (fixed!(foil_icon_dice), c"동전"),
        Kind::Counter => (fixed!(foil_icon_count), c"세기"),
        Kind::Breath => (fixed!(foil_icon_wind), c"숨 고르기"),
        Kind::Life => (fixed!(foil_icon_grid), c"생명 게임"),
        Kind::Stars => (fixed!(foil_icon_star), c"별"),
        Kind::Eyes => (fixed!(foil_icon_view), c"두리번 눈"),
        Kind::Fish => (fixed!(foil_icon_drop), c"어항"),
        Kind::Bars => (fixed!(foil_icon_wave), c"소리 막대"),
    }
}

const fn colored(card: u32, down: u32, ink: u32, quiet: u32) -> theme_t {
    theme_t { paper: down, card, ink, quiet, line: down, pill: ink, pill_text: card, good: 0x1d6b43 }
}
static CREAM: theme_t = colored(0xf6f3ec, 0xe2ddd0, INK, 0x65625b);
/// The cream one on light paper, where cream would not be seen.
static NIGHT: theme_t = colored(0x212421, 0x313431, 0xf6f3ec, 0xb5b2ad);
static YELLOW: theme_t = colored(BUTTER, BUTTER_DOWN, INK, 0x5a4310);
static GREEN: theme_t = colored(0x1f6a58, 0x18574a, WHITE, 0xc9e3dc);
/// The colour a widget is a block of. Most are quiet, so that these few and the pictures stand out.
pub fn block(kind: Kind) -> Option<*const theme_t> {
    Some(match kind {
        Kind::Clock | Kind::Calc | Kind::Date | Kind::Flip if theme().paper >> 8 & 255 > 128 => &raw const NIGHT,
        Kind::Clock | Kind::Calc | Kind::Date | Kind::Flip => &raw const CREAM,
        Kind::Games | Kind::Apps | Kind::Light | Kind::Counter => &raw const YELLOW,
        Kind::Dice | Kind::Coin | Kind::Fortune => &raw const GREEN,
        _ => return None,
    })
}

/// Opens what a widget stands for.
pub fn open(kind: Kind) {
    let app = match kind {
        Kind::Weather => &raw const ui_app_weather,
        Kind::Chat => &raw const ui_app_chat,
        Kind::Note => &raw const ui_app_note,
        Kind::Todo => &raw const ui_app_todo,
        Kind::Timer => &raw const ui_app_timer,
        Kind::Days => &raw const ui_app_days,
        Kind::Music => &raw const ui_app_solo,
        Kind::News => &raw const ui_app_news,
        Kind::World => &raw const ui_app_world,
        Kind::Alarm => &raw const ui_app_alarm,
        Kind::Dice => &raw const ui_app_dice,
        Kind::Light => &raw const ui_app_light,
        Kind::Calc => &raw const ui_app_calc,
        Kind::Pomo => &raw const ui_app_pomo,
        Kind::Watch => &raw const ui_app_watch,
        Kind::Record => &raw const ui_app_rec,
        Kind::Term => &raw const ui_app_term,
        Kind::Games => return unsafe { ui_go(S_HOME) },
        Kind::Store => return unsafe { ui_go(S_STORE) },
        Kind::Saves => return unsafe { ui_go(S_SAVES) },
        Kind::Apps => return unsafe { ui_go(S_APPS) },
        _ => return,
    };
    unsafe { ui_app_show(app) }
}

/// A number that changes when the widget has something new to show. Asked for all the time.
pub fn stamp(kind: Kind, now: &ui_moment_t) -> u32 {
    unsafe {
        match kind {
            Kind::Clock if HANDS.get() => ui_second() as u32 | (status::minute(now) as u32) << 8 | 1 << 31,
            Kind::Clock | Kind::World | Kind::Flip | Kind::Hours => status::minute(now) as u32 | (now.day as u32) << 16,
            Kind::Days | Kind::Moon | Kind::Year | Kind::Date | Kind::Week | Kind::Weekend => now.day as u32 | (now.month as u32) << 8,
            Kind::Dial | Kind::Ring | Kind::Binary => ui_second() as u32 | (status::minute(now) as u32) << 8,
            Kind::Gauges | Kind::Battery => {
                let mut charging = false;
                status::minute(now) as u32 | (ui_battery_now(&mut charging) as u32) << 16
            }
            Kind::Quick => (foil_settings.volume as u32) << 8 | foil_settings.brightness as u32,
            Kind::Library | Kind::Wall | Kind::Recent => covers(),
            Kind::Poster => bits::poster_stamp() ^ covers() << 8,
            Kind::Dice | Kind::Coin | Kind::Counter => bits::poke_stamp(kind),
            Kind::Fortune => (now.day as u32) << 16 | bits::poke_stamp(kind),
            Kind::Today => (now.day as u32) << 24 ^ covers(),
            Kind::News | Kind::Press => news::widget_stamp() << 1 | (foil_wifi_state() == FOIL_WIFI_UP) as u32,
            Kind::Fresh | Kind::Best => {
                foil_row_want(row_of(kind));
                cards::front_stamp() << 28 ^ (foil_row_seen() as u32) << 20 ^ covers() ^ (foil_hub_state() == FOIL_HUB_READY) as u32
            }
            Kind::Timer => {
                let (left, _, running) = timer_left();
                (left as u32 + 999) / 1000 << 1 | running as u32
            }
            Kind::Weather | Kind::Graph | Kind::Feels | Kind::Humid | Kind::Wind | Kind::Rain | Kind::Wear => {
                let mut now = core::mem::MaybeUninit::<foil_weather_t>::zeroed();
                (foil_weather_seen() as u32) << 1 | foil_weather(now.as_mut_ptr()) as u32
            }
            Kind::Hub | Kind::Signal => status::link(),
            Kind::Music | Kind::Cover => solo::widget_stamp(),
            Kind::Download => {
                let at = foil_store_getting();
                if at < 0 { u32::MAX } else { (at as u32) << 8 | foil_store_progress() as u32 & 0xff }
            }
            Kind::Resume => covers(),
            Kind::Games => covers(),
            Kind::Storage => (foil_shrink_done() as u32) << 8 ^ games::count() as u32,
            _ => 0,
        }
    }
}

/// Changes when a game or a cover has come or gone.
fn covers() -> u32 {
    (unsafe { foil_art_arrivals() } as u32) << 8 ^ games::count() as u32
}

/// Fills the card, whatever its size. Returns what pressing it does.
pub fn fill(b: Obj, kind: Kind, w: i32, h: i32) -> Action {
    let is_line = h < TALL;
    let is_narrow = w < NARROW;
    match kind {
        Kind::Clock => clock(b, w, h),
        Kind::Resume => cards::reel(b, w, h),
        Kind::Fresh if w < 340 => cards::fresh(b, w, h),
        Kind::Games | Kind::Fresh | Kind::Best if is_narrow || h < TALL => opener(b, w, h, kind),
        Kind::Games => shelf(b, w, h),
        Kind::Fresh | Kind::Best => row(b, w, h, kind),
        Kind::Weather => cards::weather(b, w, h),
        Kind::Storage | Kind::Hub | Kind::Download | Kind::Timer if !is_narrow => {
            let line = b.inner(w, LINE);
            match kind {
                Kind::Storage => storage(line, w),
                Kind::Hub => hub(line, w),
                Kind::Download => download(line, w),
                _ => timer(line, w),
            }
        }
        Kind::Hub => bits::signal(b, w, h),
        Kind::Storage => {
            let full = storage_percent();
            faces::told(b, w, h, Text::<8>::new().num(full, 1).add(b"%").as_ptr(), c"저장 공간", theme().ink, theme().quiet);
            go(S_STORAGE)
        }
        Kind::Music | Kind::News if is_narrow && is_line => opener(b, w, h, kind),
        Kind::Music => solo::widget(b, w, h),
        Kind::News => news::widget(b, w, h, key_room()),
        Kind::Days => days(b, w, h),
        Kind::World if is_narrow => opener(b, w, h, kind),
        Kind::World => world(b, h),
        Kind::Today => today(b, w, h),
        Kind::Note => note(b, w, h),
        Kind::Todo if is_narrow && is_line => opener(b, w, h, kind),
        Kind::Todo => todo(b, w, h),
        Kind::Dial => gadgets::dial(b, w, h),
        Kind::Moon => gadgets::moon(b, w, h),
        Kind::Graph => gadgets::graph(b, w, h),
        Kind::Gauges => gadgets::gauges(b, w, h),
        Kind::Year => gadgets::year(b, w, h),
        Kind::Quick => gadgets::quick(b, w, h),
        Kind::Library => gadgets::library(b, w, h),
        Kind::Wall => gadgets::wall(b, w, h),
        Kind::Flip => faces::flip(b, w, h),
        Kind::Ring => faces::ring(b, w, h),
        Kind::Binary => faces::binary(b, w, h),
        Kind::Date => faces::date(b, w, h),
        Kind::Week if w >= 330 => faces::week(b, w, h),
        Kind::Week => faces::date(b, w, h),
        Kind::Hours => faces::hours(b, w, h),
        Kind::Weekend => faces::weekend(b, w, h),
        Kind::Feels => airs::feels(b, w, h),
        Kind::Rain => airs::rain(b, w, h),
        Kind::Wear => airs::wear(b, w, h),
        Kind::Humid | Kind::Wind => {
            if airs::now().is_none() {
                return airs::nothing(b, w);
            }
            toys::put(b, kind, w, h);
            toys::words(b, kind, w, h)
        }
        Kind::Cover => bits::cover(b, w, h),
        Kind::Press => bits::press(b, w, h),
        Kind::Poster => bits::poster(b, w, h),
        Kind::Recent => bits::recent(b, w, h),
        Kind::Battery => bits::battery(b, w, h),
        Kind::Signal => bits::signal(b, w, h),
        Kind::Sound | Kind::Bright => bits::slider(b, w, h, kind),
        Kind::Theme => {
            opener(b, w, h, kind);
            act(A_THEME, 0)
        }
        Kind::Fortune => bits::fortune(b, w, h),
        Kind::Coin => bits::coin(b, w, h),
        Kind::Dice => bits::dice(b, w, h),
        Kind::Counter => bits::counter(b, w, h),
        Kind::Breath | Kind::Life | Kind::Stars | Kind::Eyes | Kind::Fish | Kind::Bars => {
            toys::put(b, kind, w, h);
            if kind == Kind::Bars { Do::Open.action(Kind::Music as i32) } else { act(A_DASH, Do::Still as i32) }
        }
        _ => opener(b, w, h, kind),
    }
}

/// Takes the finger all over itself, so that a press on it means nothing else.
pub fn is_slider(kind: Kind, w: i32, h: i32) -> bool {
    matches!(kind, Kind::Sound | Kind::Bright) || (kind == Kind::Quick && (w < 320 || h < 170))
}

/// A cover with its name, for a widget with no room for the large one.
fn cover_tile(b: Obj, g: &games::Game, w: i32, h: i32, head: &'static CStr) {
    let t = theme();
    if h < 170 && w >= NARROW {
        let side = h - 28;
        games::cover(b, g.at, 14 + key_room(), 14, side, side * 2 / 5).0.unflag(LV_OBJ_FLAG_CLICKABLE);
        let x = side + 32 + key_room();
        b.line(head.as_ptr(), plain(), t.quiet, x, h / 2 - 29, w - x - 16);
        news::lines(b, g.name(), bold(20), t.ink, (x, h / 2 - 2), w - x - 16, 1);
        return;
    }
    let has_words = h >= 170;
    let side = (w - 28).min(h - if has_words { 88 } else { 24 });
    games::cover(b, g.at, (w - side) / 2, if has_words { 14 } else { (h - side) / 2 }, side, side * 2 / 5).0.unflag(LV_OBJ_FLAG_CLICKABLE);
    if has_words {
        let name = news::lines(b, g.name(), bold(20), t.ink, (0, 0), (unsafe { ui_text_width(g.name(), bold(20)) } + 2).min(w - 28), 1);
        name.align(LV_ALIGN_BOTTOM_MID, 0, -14);
        b.text(head, plain(), t.quiet).align(LV_ALIGN_BOTTOM_MID, 0, -42);
    }
}

/// Where covers of about a hundred stand in a widget: how many across and down, how large, from where.
struct Grid {
    across: i32,
    down: i32,
    size: i32,
    top: i32,
    pitch_y: i32,
    has_names: bool,
}
impl Grid {
    fn of(w: i32, h: i32) -> Grid {
        const SMALLEST: i32 = 100;
        let inside = w - 48;
        let head = if h < TALL { 0 } else { 58 };
        let has_names = h >= 200;
        let under = if has_names { 34 } else { 0 };
        let across = ((inside + GAP) / (SMALLEST + GAP)).max((inside + GAP) / (h - head - under - 14 + GAP)).max(1);
        let size = ((inside - GAP * (across - 1)) / across).min(h - head - under - 14);
        let pitch_y = size + under + GAP;
        let down = ((h - head - 12 + GAP) / pitch_y).max(1);
        let top = if head == 0 { (h - size) / 2 } else { head };
        Grid { across, down, size, top, pitch_y, has_names }
    }
    fn count(&self) -> i32 {
        self.across * self.down
    }
    fn at(&self, i: i32) -> (i32, i32) {
        (24 + i % self.across * (self.size + GAP), self.top + i / self.across * self.pitch_y)
    }
}

fn shelf(b: Obj, w: i32, h: i32) -> Action {
    let (t, grid) = (theme(), Grid::of(w, h));
    if h >= TALL {
        b.text(c"내 게임", bold(22), t.ink).pos(24 + key_room(), 16);
        b.text(c"모두 보기", plain(), t.quiet).align(LV_ALIGN_TOP_RIGHT, -24, 18);
    }
    if games::count() == 0 {
        b.text(c"아직 받은 게임이 없습니다", plain(), t.quiet).align(LV_ALIGN_CENTER, 0, if h < TALL { 0 } else { 14 });
    }
    for (i, g) in (0..grid.count()).zip(games::all()) {
        let (x, y) = grid.at(i);
        if is_editing() {
            games::cover(b, g.at, x, y, grid.size, 54);
        } else {
            holds(g.cover_key(b, x, y, grid.size));
        }
        if grid.has_names {
            b.line(g.name(), plain(), t.ink, x, y + grid.size + 6, grid.size);
        }
    }
    go(S_HOME)
}

/// The month, the day and the day of the week.
pub fn date_words(now: &ui_moment_t) -> Text<32> {
    const DAYS: [&CStr; 7] = [c"일", c"월", c"화", c"수", c"목", c"금", c"토"];
    let day = word(DAYS.get(now.weekday as usize).copied().unwrap_or(c"")).to_bytes();
    Text::new().num(now.month as i32, 1).add(b".").num(now.day as i32, 2).add(b" (").add(day).add(b")")
}

/// Numbers, or hands: a tap changes it.
static HANDS: Kept<bool> = Kept::new(false);
pub fn turn_clock() {
    HANDS.set(!HANDS.get());
}
fn clock(b: Obj, w: i32, h: i32) -> Action {
    if HANDS.get() {
        gadgets::dial(b, w, h);
        return Do::Face.action(0);
    }
    let (t, now) = (theme(), moment());
    let time = clock_words(&now);
    let size = faces::fit(time.as_ptr(), w - 36, h - 44);
    b.text_at(time.as_ptr(), bold(size), t.ink).align(LV_ALIGN_CENTER, 0, -14);
    let date = date_words(&now);
    let words = if now.set { date.as_ptr() } else if w < NARROW { c"".as_ptr() } else { c"연결되면 시간을 맞춥니다".as_ptr() };
    b.text_at(words, plain(), t.quiet).align(LV_ALIGN_CENTER, 0, size * 5 / 8);
    Do::Face.action(0)
}

/// A picture, a title and a line under it, and a bar for how full it is.
pub fn fact(b: Obj, w: i32, image: Fixed, title: *const c_char, words: *const c_char, percent: Option<i32>, warn: bool) {
    let t = theme();
    let (badge_y, y) = if percent.is_some() { (18, 14) } else { (31, 28) };
    let x = 20 + key_room();
    b.badge(image, 48).pos(x, badge_y);
    let room = w - x - 78;
    b.line(title, plain(), t.quiet, x + 62, y, room);
    b.line(words, bold(20), t.ink, x + 62, y + 27, room);
    if let Some(percent) = percent {
        let long = w - 40;
        let track = b.plate(20, 82, long, 10, t.line, PILL);
        track.plate(0, 0, (long * percent.clamp(0, 100) / 100).max(10), 10, if warn { ALERT } else { BUTTER }, PILL);
    }
}

fn storage_percent() -> i32 {
    let (mut all, mut left) = (0u64, 0u64);
    unsafe { ui_storage_now(&mut all, &mut left) };
    // Counted in 64 KB, a hundred times a card of a terabyte still fits the 32 bits this chip divides by itself.
    let (all, used) = ((all >> 16) as u32, (all.saturating_sub(left) >> 16) as u32);
    if all == 0 { 0 } else { (used * 100 / all) as i32 }
}
fn storage(b: Obj, w: i32) -> Action {
    let (mut all, mut left) = (0u64, 0u64);
    let mut size = [0 as c_char; 24];
    let left_words = unsafe {
        ui_storage_now(&mut all, &mut left);
        ui_size_words(left, size.as_mut_ptr(), size.len() as i32);
        CStr::from_ptr(size.as_ptr())
    };
    let words = Text::<48>::new().form(word(c"%s 남음"), left_words.to_bytes());
    let percent = storage_percent();
    fact(b, w, fixed!(foil_icon_box), c"저장 공간".as_ptr(), words.as_ptr(), Some(percent), percent >= 90);
    go(S_STORAGE)
}

fn hub(b: Obj, w: i32) -> Action {
    let (up, ready) = unsafe { (foil_wifi_state() == FOIL_WIFI_UP, foil_hub_state() == FOIL_HUB_READY) };
    let title = if up { unsafe { foil_wifi_name() } } else { c"와이파이".as_ptr() };
    let words = if !up { c"연결 안 됨" } else if ready { c"허브 연결됨" } else { c"허브 연결 안 됨" };
    fact(b, w, fixed!(foil_icon_link), title, words.as_ptr(), None, false);
    go(if up { S_HUB } else { S_WIFI })
}

fn download(b: Obj, w: i32) -> Action {
    let (item, percent) = unsafe {
        let at = foil_store_getting();
        (if at < 0 { None } else { foil_store_item(at).as_ref() }, foil_store_progress())
    };
    let words = item.map_or(c"받는 중인 게임이 없습니다".as_ptr(), |it| it.name.as_ptr());
    fact(b, w, fixed!(foil_icon_grid), c"다운로드".as_ptr(), words, item.map(|_| percent), false);
    go(S_STORE)
}

const fn row_of(kind: Kind) -> foil_row_t {
    if kind as u8 == Kind::Fresh as u8 { FOIL_ROW_NEW } else { FOIL_ROW_BEST }
}

/// Games of the hub: the newest, or the best of them.
fn row(b: Obj, w: i32, h: i32, kind: Kind) -> Action {
    let (t, of, grid) = (theme(), row_of(kind), Grid::of(w, h));
    let size = grid.size;
    if h >= TALL {
        b.text(face(kind).1, bold(22), t.ink).pos(24 + key_room(), 16);
        b.text(c"스토어", plain(), t.quiet).align(LV_ALIGN_TOP_RIGHT, -24, 18);
    }
    let count = unsafe {
        foil_row_want(of);
        foil_row_seen();
        foil_row_count(of)
    };
    if count == 0 {
        let ready = unsafe { foil_hub_state() } == FOIL_HUB_READY;
        let words = if ready { c"새 게임을 불러오고 있습니다" } else { c"허브에 연결하면 여기에 나타납니다" };
        b.text(words, plain(), t.quiet).align(LV_ALIGN_CENTER, 0, 14);
        return go(if ready { S_STORE } else { S_HUB });
    }
    for i in 0..grid.count().min(count) {
        let Some(item) = (unsafe { foil_row_item(of, i).as_ref() }) else { break };
        let (x, y) = grid.at(i);
        let (tile, has_art) = games::cover(b, &as_game(item), x, y, size, 54);
        if !has_art {
            unsafe { foil_art_want(item.file.as_ptr(), item.id.as_ptr()) };
        }
        if !is_editing() {
            holds(tile.press(shade(unsafe { ui_tile_color(item.name.as_ptr()) }, 85), Do::Row.action(of as i32 * STEP_ROW + i)));
        }
        if grid.has_names {
            news::lines(b, item.name.as_ptr(), plain(), t.ink, (x, y + size + 6), size, 1);
        }
    }
    go(S_STORE)
}
pub const STEP_ROW: i32 = 16;
/// One of them was pressed: the row becomes the store's list and the game its open page.
pub fn open_row(n: i32) {
    unsafe {
        if foil_row_lay((n / STEP_ROW) as foil_row_t) {
            ui_item_pick(n % STEP_ROW);
            ui_go(S_ITEM);
        }
    }
}

/// The month as a sheet, or only the day.
fn days(b: Obj, w: i32, h: i32) -> Action {
    const WEEK: [&CStr; 7] = [c"일", c"월", c"화", c"수", c"목", c"금", c"토"];
    let (t, now) = (theme(), moment());
    let action = Do::Open.action(Kind::Days as i32);
    if h < 220 || w < NARROW {
        let (day, name) = (Text::<16>::new().num(now.day as i32, 1), WEEK[now.weekday as usize % 7]);
        let ink = if now.weekday == 0 { ALERT } else { t.ink };
        if w > NARROW {
            b.text_at(day.as_ptr(), bold(60), ink).align(LV_ALIGN_LEFT_MID, 28 + key_room(), 0);
            b.text_at(date_words(&now).as_ptr(), plain(), t.quiet).align(LV_ALIGN_RIGHT_MID, -26, 0);
        } else {
            b.text(name, plain(), if now.weekday == 0 { ALERT } else { t.quiet }).align(LV_ALIGN_TOP_MID, 0, 14);
            b.text_at(day.as_ptr(), bold(50), ink).align(LV_ALIGN_CENTER, 0, 14);
        }
        return action;
    }
    let mut count = 0;
    let first = unsafe { ui_month(&mut count) };
    let cell = (w - 24) / 7;
    let weeks = (first + count + 6) / 7;
    let tall = (h - 24) / (weeks + 1);
    let mid = |x: i32| 12 + x * cell + cell / 2 - w / 2;
    for (i, name) in (0..).zip(WEEK) {
        b.text(name, bold(16), if i == 0 { ALERT } else { t.quiet }).align(LV_ALIGN_TOP_MID, mid(i), 14);
    }
    for d in 1..=count {
        let at = first + d - 1;
        let y = 12 + (at / 7 + 1) * tall;
        let is_today = d == now.day as i32;
        if is_today {
            b.plate(0, 0, 32, 28, BUTTER, PILL).unflag(LV_OBJ_FLAG_CLICKABLE).align(LV_ALIGN_TOP_MID, mid(at % 7), y - 3);
        }
        let ink = if is_today { INK } else if at % 7 == 0 { ALERT } else { t.ink };
        b.text_at(Text::<16>::new().num(d, 1).as_ptr(), bold(18), ink).align(LV_ALIGN_TOP_MID, mid(at % 7), y);
    }
    action
}

fn world(b: Obj, h: i32) -> Action {
    let t = theme();
    let action = Do::Open.action(Kind::World as i32);
    if !moment().set {
        b.badge(fixed!(foil_icon_globe), 48).align(LV_ALIGN_CENTER, 0, -20);
        b.text(c"연결되면 시간을 맞춥니다", plain(), t.quiet).align(LV_ALIGN_CENTER, 0, 28);
        return action;
    }
    let rows = ((h - 20) / 42).clamp(1, 5);
    let tall = (h - 24) / rows;
    for i in 0..rows {
        let mut name = core::ptr::null();
        let minute = unsafe { ui_world_minute(i, &mut name) };
        let mid = 12 + i * tall + tall / 2 - h / 2;
        let is_day = (360..1080).contains(&minute);
        b.icon_small(if is_day { fixed!(foil_icon_sun) } else { fixed!(foil_icon_moon) }, if is_day { BUTTER } else { t.quiet }, 34 + key_room(), mid);
        b.text_at(name, plain(), t.ink).align(LV_ALIGN_LEFT_MID, 58 + key_room(), mid);
        let time = Text::<16>::new().num(minute / 60, 1).add(b":").num(minute % 60, 2);
        b.text_at(time.as_ptr(), bold(24), t.ink).align(LV_ALIGN_RIGHT_MID, if i == 0 { -22 - key_room() } else { -22 }, mid);
    }
    action
}

/// Another one of the library every day.
fn today(b: Obj, w: i32, h: i32) -> Action {
    let now = moment();
    let count = games::count();
    if count == 0 {
        if w < NARROW {
            opener(b, w, h, Kind::Today);
        } else {
            fact(b.inner(w, LINE), w, fixed!(foil_icon_dice), c"오늘의 게임".as_ptr(), c"게임이 없습니다".as_ptr(), None, false);
        }
        return go(S_STORE);
    }
    let day = now.month as i32 * 31 + now.day as i32;
    let Some(g) = games::all().nth((day * 7919 % count) as usize) else { return go(S_HOME) };
    let detail = act(A_DETAIL, g.index);
    cover_tile(b, &g, w, h, c"오늘의 게임");
    detail
}

fn note(b: Obj, w: i32, h: i32) -> Action {
    let text = unsafe { ui_note_latest() };
    if unsafe { *text } == 0 {
        return opener(b, w, h, Kind::Note);
    }
    // A slip of paper in SOLO's yellow, whatever the theme.
    b.ground(0xffe2a0);
    let left = 22 + key_room();
    news::lines(b, text, bold(20), INK, (left, 18), w - left - 20, ((h - 30) / 27).max(1));
    Do::Open.action(Kind::Note as i32)
}

fn todo(b: Obj, w: i32, h: i32) -> Action {
    let t = theme();
    let action = Do::Open.action(Kind::Todo as i32);
    let mut done = 0;
    let count = unsafe { ui_todo_count(&mut done) };
    if count == 0 && h < TALL {
        fact(b, w, fixed!(foil_icon_todo), c"할 일".as_ptr(), c"비어 있습니다".as_ptr(), None, false);
        return action;
    }
    if count == 0 {
        return opener(b, w, h, Kind::Todo);
    }
    let item = |i: i32| {
        let mut is_done = false;
        let text = unsafe { ui_todo_item(i, &mut is_done) };
        (text, is_done)
    };
    if h < TALL {
        let next = (0..count).map(item).find(|i| !i.1).map_or(c"모두 끝냈습니다".as_ptr(), |i| i.0);
        fact(b, w, fixed!(foil_icon_todo), c"할 일".as_ptr(), next, Some(done * 100 / count), false);
        return action;
    }
    b.text(c"할 일", bold(22), t.ink).pos(22 + key_room(), 14);
    let of = Text::<24>::new().num(done, 1).add(b" / ").num(count, 1);
    if !is_editing() {
        b.text_at(of.as_ptr(), plain(), t.quiet).align(LV_ALIGN_TOP_RIGHT, -22, 16);
    }
    // What is left comes first.
    let open = (0..count).filter(|&i| !item(i).1);
    let shut = (0..count).filter(|&i| item(i).1);
    for (n, i) in (0..(h - 56) / 44).zip(open.chain(shut)) {
        let (text, is_done) = item(i);
        let k = b.plate(10, 50 + n * 44, w - 20, 42, t.card, 16);
        if is_editing() {
            k.unflag(LV_OBJ_FLAG_CLICKABLE);
        } else {
            holds(k.press(t.line, Do::Tick.action(i)));
        }
        let ring = k.plate(12, 8, 26, 26, if is_done { BUTTER } else { t.card }, PILL).unflag(LV_OBJ_FLAG_CLICKABLE);
        if is_done { ring.icon_small(fixed!(foil_icon_check), INK, 13, 0) } else { ring.outline(t.quiet, 2) };
        news::lines(k, text, plain(), if is_done { t.quiet } else { t.ink }, (50, 9), w - 84, 1);
    }
    action
}

fn timer_left() -> (i32, i32, bool) {
    let (mut whole, mut running) = (0, false);
    let left = unsafe { ui_timer_left(&mut whole, &mut running) };
    (left, whole, running)
}
fn timer(b: Obj, w: i32) -> Action {
    let (left, whole, running) = timer_left();
    let seconds = (left + 999) / 1000;
    let time = Text::<16>::new().num(seconds / 60, 1).add(b":").num(seconds % 60, 2);
    let words = if running { c"타이머 실행 중" } else { c"타이머" };
    let percent = (running && whole > 0).then(|| 100 - left / (whole / 100).max(1));
    fact(b, w, fixed!(foil_icon_timer), words.as_ptr(), time.as_ptr(), percent, false);
    Do::Open.action(Kind::Timer as i32)
}

/// The ones that only open something, and what the others are while they have nothing to show.
pub fn opener(b: Obj, w: i32, h: i32, kind: Kind) -> Action {
    let (image, name) = face(kind);
    let words = b.text(name, plain(), theme().ink);
    let side = (h / 2).min(w / 3).clamp(52, 110);
    if w < 130 || h < 100 {
        b.icon(image, theme().ink).align(LV_ALIGN_CENTER, 0, -14);
        words.align(LV_ALIGN_CENTER, 0, 24);
        return Do::Open.action(kind as i32);
    }
    if w > NARROW && h < 170 {
        let x = 20 + key_room();
        b.badge(image, side).align(LV_ALIGN_LEFT_MID, x, 0);
        words.align(LV_ALIGN_LEFT_MID, x + side + 16, 0);
    } else {
        b.badge(image, side).align(LV_ALIGN_CENTER, 0, -16);
        words.align(LV_ALIGN_CENTER, 0, side / 2 + 8);
    }
    Do::Open.action(kind as i32)
}
