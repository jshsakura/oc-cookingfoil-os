//! What each widget of the home shows, and what pressing it does.

use core::ffi::{c_char, CStr};

use crate::c::*;
use crate::dash::Kind;
use crate::frame::{clock_words, status};
use crate::own;
use crate::news;
use crate::store::as_game;
use crate::home::{ground, holds, is_editing, Do, GAP};
use crate::lv::*;
use crate::music;
use crate::paper::Paper;
use crate::text::Text;
use crate::{airs, arts, banner, bits, cards, faces, gadgets, games, house, radio, toys, voice};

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

const MISSING: &CStr = c"Missing widget";
const WEB: &CStr = c"From the web";

/// Whether the name is what a widget's maker or the owner called it, which is shown as it is.
pub fn is_makers_name(kind: Kind, name: &CStr) -> bool {
    (kind.foil().is_some() && name != MISSING) || (kind.own().is_some() && name != WEB)
}

/// Its picture and name.
pub fn face(kind: Kind) -> (Fixed, &'static CStr) {
    if let Some(n) = kind.own() {
        let name = unsafe { CStr::from_ptr(foil_own_get(n, FOIL_OWN_NAME)) }; // of what was picked or typed
        return (fixed!(foil_icon_globe), if name.is_empty() { WEB } else { name });
    }
    if let Some(n) = kind.foil() {
        let name = unsafe { CStr::from_ptr(foil_widget_name(n)) }; // it stays until the games are read again
        return (fixed!(foil_icon_apps), if name.is_empty() { MISSING } else { name });
    }
    if let Some(n) = kind.art() {
        return (fixed!(foil_icon_watch), unsafe { CStr::from_ptr(ui_face_name(UI_FACE_ART as i32 + n)) }); // one of a fixed list
    }
    match kind {
        Kind::Resume => (fixed!(foil_icon_pad), c"Continue playing"),
        Kind::Games => (fixed!(foil_icon_games), c"My games"),
        Kind::Clock => (fixed!(foil_icon_clock), c"Clock"),
        Kind::Weather => (fixed!(foil_icon_sky), c"Weather"),
        Kind::Storage => (fixed!(foil_icon_box), c"Storage"),
        Kind::Hub => (fixed!(foil_icon_link), c"Connection"),
        Kind::Download => (fixed!(foil_icon_grid), c"Downloads"),
        Kind::Chat => (fixed!(foil_icon_chat), c"Talk"),
        Kind::Store => (fixed!(foil_icon_shop), c"Store"),
        Kind::Saves => (fixed!(foil_icon_box), c"Saves"),
        Kind::Apps => (fixed!(foil_icon_apps), c"Apps"),
        Kind::Note => (fixed!(foil_icon_note), c"Notes"),
        Kind::Todo => (fixed!(foil_icon_todo), c"To-do"),
        Kind::Timer => (fixed!(foil_icon_timer), c"Timer"),
        Kind::Days => (fixed!(foil_icon_cal), c"Calendar"),
        Kind::Music => (fixed!(foil_icon_sound), c"Music"),
        Kind::Radio => (fixed!(foil_icon_radio), c"Radio"),
        Kind::News => (fixed!(foil_icon_world), c"News"),
        Kind::Fresh => (fixed!(foil_icon_star), c"New"),
        Kind::Best => (fixed!(foil_icon_aim), c"Top games"),
        Kind::World => (fixed!(foil_icon_globe), c"World clock"),
        Kind::Today => (fixed!(foil_icon_dice), c"Game of the day"),
        Kind::Gauges => (fixed!(foil_icon_bolt), c"This device"),
        Kind::Dial => (fixed!(foil_icon_watch), c"Analogue clock"),
        Kind::Moon => (fixed!(foil_icon_moon), c"Moon"),
        Kind::Graph => (fixed!(foil_icon_warm), c"Temperature curve"),
        Kind::Year => (fixed!(foil_icon_apps), c"This year"),
        Kind::Quick => (fixed!(foil_icon_sun), c"Quick controls"),
        Kind::Library => (fixed!(foil_icon_games), c"Library mix"),
        Kind::Wall => (fixed!(foil_icon_grid), c"Cover wall"),
        Kind::Alarm => (fixed!(foil_icon_alarm), c"Alarms"),
        Kind::Paint => (fixed!(foil_icon_paint), c"Paint"),
        Kind::Calc => (fixed!(foil_icon_calc), c"Calculator"),
        Kind::Pomo => (fixed!(foil_icon_tomato), c"Pomodoro"),
        Kind::Watch => (fixed!(foil_icon_watch), c"Stopwatch"),
        Kind::Record => (fixed!(foil_icon_wave), c"Voice notes"),
        Kind::Term => (fixed!(foil_icon_term), c"Terminal"),
        Kind::Flip => (fixed!(foil_icon_clock), c"Flip clock"),
        Kind::Ring => (fixed!(foil_icon_watch), c"Ring clock"),
        Kind::Binary => (fixed!(foil_icon_bars), c"Binary clock"),
        Kind::Date => (fixed!(foil_icon_cal), c"Date"),
        Kind::Week => (fixed!(foil_icon_cal), c"This week"),
        Kind::Hours => (fixed!(foil_icon_bars), c"The day so far"),
        Kind::Weekend => (fixed!(foil_icon_star), c"Until the weekend"),
        Kind::Feels => (fixed!(foil_icon_warm), c"Feels like"),
        Kind::Humid => (fixed!(foil_icon_drop), c"Humidity"),
        Kind::Wind => (fixed!(foil_icon_wind), c"Wind"),
        Kind::Rain => (fixed!(foil_icon_rain), c"Chance of rain"),
        Kind::Wear => (fixed!(foil_icon_sun), c"What to wear"),
        Kind::Cover => (fixed!(foil_icon_sound), c"Album cover"),
        Kind::Press => (fixed!(foil_icon_world), c"Headlines"),
        Kind::Poster => (fixed!(foil_icon_slide), c"Cover frame"),
        Kind::Recent => (fixed!(foil_icon_games), c"Recent games"),
        Kind::Battery => (fixed!(foil_icon_bolt), c"Battery"),
        Kind::Signal => (fixed!(foil_icon_wifi), c"Wi-Fi"),
        Kind::Sound => (fixed!(foil_icon_sound), c"Sound"),
        Kind::Bright => (fixed!(foil_icon_sun), c"Brightness"),
        Kind::Theme => (fixed!(foil_icon_paint), c"Colours"),
        Kind::Fortune => (fixed!(foil_icon_talk), c"A word for today"),
        Kind::Coin => (fixed!(foil_icon_dice), c"Coin"),
        Kind::Counter => (fixed!(foil_icon_count), c"Tally"),
        Kind::Breath => (fixed!(foil_icon_wind), c"Breathe"),
        Kind::Life => (fixed!(foil_icon_grid), c"Game of Life"),
        Kind::Stars => (fixed!(foil_icon_star), c"Stars"),
        Kind::Eyes => (fixed!(foil_icon_view), c"Eyes"),
        Kind::Fish => (fixed!(foil_icon_drop), c"Fish tank"),
        Kind::Bars => (fixed!(foil_icon_wave), c"Sound bars"),
        Kind::Moni => (fixed!(foil_icon_chat), c"Moni"),
        Kind::Scene => (fixed!(foil_icon_sky), c"Living view"),
        Kind::Planets => (fixed!(foil_icon_globe), c"Planets today"),
        Kind::Photo => (fixed!(foil_icon_view), c"Photo frame"),
        Kind::Desk => (fixed!(foil_icon_cal), c"The day at a glance"),
        Kind::House => (fixed!(foil_icon_house), c"Home Assistant room"),
        Kind::Lamp => (fixed!(foil_icon_lamp), c"Home Assistant light"),
        Kind::Scenes => (fixed!(foil_icon_scene), c"Home Assistant scenes"),
        _ => (fixed!(foil_icon_wifi), c"Network and storage"),
    }
}

const fn colored(card: u32, down: u32, ink: u32, quiet: u32) -> theme_t {
    theme_t { paper: down, card, ink, quiet, line: down, pill: ink, pill_text: card, good: 0x1d6b43 }
}
/// In the tone of the theme: made anew whenever one is asked for.
static ACCENT: Kept<theme_t> = Kept::new(colored(GOLD, GOLD, INK, INK));
/// The card of the theme with a breath of that tone.
static TINT: Kept<theme_t> = Kept::new(colored(GOLD, GOLD, INK, INK));
/// The colour a widget is a block of. Most are quiet, so that these few and the pictures stand out.
pub fn block(kind: Kind) -> Option<*const theme_t> {
    Some(match kind {
        Kind::Games | Kind::Apps | Kind::Paint | Kind::Counter => {
            ACCENT.set(colored(accent(), accent_down(), INK, shade(accent(), 34)));
            ACCENT.at().cast_const()
        }
        Kind::Lamp if house::is_lamp_lit() => {
            ACCENT.set(colored(accent(), accent_down(), INK, shade(accent(), 34)));
            ACCENT.at().cast_const()
        }
        Kind::Coin | Kind::Fortune | Kind::Note => {
            let t = theme();
            TINT.set(colored(mix(t.card, accent(), 26), mix(t.card, accent(), 42), t.ink, mix(t.ink, t.card, 22)));
            TINT.at().cast_const()
        }
        _ => return None,
    })
}

/// Opens what a widget stands for.
pub fn open(kind: Kind) {
    if let Some(n) = kind.foil() {
        return open_foil(n);
    }
    if let Some(n) = kind.own() {
        return unsafe { ui_own_show(n) };
    }
    if kind == Kind::Photo {
        return unsafe { foil_photo_next() };
    }
    let app = match kind {
        Kind::Weather => &raw const ui_app_weather,
        Kind::House | Kind::Lamp | Kind::Scenes => return house::open(),
        Kind::Chat => &raw const ui_app_chat,
        Kind::Note => &raw const ui_app_note,
        Kind::Todo => &raw const ui_app_todo,
        Kind::Timer => &raw const ui_app_timer,
        Kind::Days => &raw const ui_app_days,
        Kind::Music => &raw const ui_app_music,
        Kind::Radio => &raw const ui_app_radio,
        Kind::News => &raw const ui_app_news,
        Kind::World => &raw const ui_app_world,
        Kind::Alarm => &raw const ui_app_alarm,
        Kind::Paint => &raw const ui_app_paint,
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

/// The program gets the whole glass. One that waits there goes on.
fn open_foil(n: i32) {
    unsafe {
        let game = foil_widget_game(n);
        if game >= 0 {
            ui_play_game(game, games::waits(game));
        }
    }
}

/// Is it to be offered? Of the widgets that come as files, those that are here.
pub fn is_here(kind: Kind) -> bool {
    if matches!(kind, Kind::House | Kind::Lamp | Kind::Scenes) {
        return unsafe { foil_ha_has_token() };
    }
    kind.foil().is_none_or(|n| unsafe { foil_widget_here(n) })
}

/// The newest picture of a widget that comes as a file; until there is one, what it is called.
fn foil(b: Obj, w: i32, h: i32, kind: Kind, n: i32) -> Action {
    unsafe { foil_widget_size(n, w, h) };
    let picture = sheet(b, w, h).and_then(|(o, px)| {
        if unsafe { foil_widget_picture(n, px.as_mut_ptr(), w, h) } {
            return Some(px);
        }
        unsafe { lv_obj_delete(o.0) };
        None
    });
    let Some(px) = picture else {
        let action = opener(b, w, h, kind);
        if unsafe { foil_widget_failed(n) } && h >= TALL {
            b.text(c"It did not load", plain(), theme().quiet).align(LV_ALIGN_BOTTOM_MID, 0, -12);
        }
        return action;
    };
    Paper { px, w: w as usize, h: h as usize }.round(CARD as f32, ground());
    Do::Open.action(kind as i32)
}

/// A number that changes when the widget has something new to show. Asked for all the time.
pub fn stamp(kind: Kind, now: &ui_moment_t) -> u32 {
    if let Some(n) = kind.foil() {
        return unsafe { foil_widget_look(n) };
    }
    if let Some(n) = kind.own() {
        return own::stamp(n);
    }
    if kind.art().is_some() {
        return status::minute(now) as u32 | (now.day as u32) << 16 | (unsafe { foil_weather_seen() } as u32) << 24;
    }
    unsafe {
        match kind {
            Kind::House | Kind::Lamp | Kind::Scenes => house::widget_stamp(kind),
            Kind::Photo => own::photo_stamp(),
            Kind::Desk => own::desk_stamp(now),
            Kind::Clock if HANDS.get() => ui_second() as u32 | (status::minute(now) as u32) << 8 | 1 << 31,
            Kind::Clock => status::minute(now) as u32 | (now.day as u32) << 16 | (foil_weather_seen() as u32) << 24,
            Kind::World | Kind::Flip | Kind::Hours => status::minute(now) as u32 | (now.day as u32) << 16,
            Kind::Moni => banner::stamp(),
            Kind::Status => status::link() ^ (foil_shrink_done() as u32) << 16 ^ (games::count() as u32) << 20,
            Kind::Todo => {
                let mut done = 0;
                (ui_todo_count(&mut done) as u32) << 8 | done as u32
            }
            Kind::Days | Kind::Moon | Kind::Year | Kind::Date | Kind::Week | Kind::Weekend => now.day as u32 | (now.month as u32) << 8,
            Kind::Dial | Kind::Ring | Kind::Binary => ui_second() as u32 | (status::minute(now) as u32) << 8,
            Kind::Gauges | Kind::Battery => {
                let mut charging = false;
                status::minute(now) as u32 | (ui_battery_now(&mut charging) as u32) << 16
            }
            Kind::Quick => (foil_settings.volume as u32) << 8 | foil_settings.brightness as u32,
            Kind::Library | Kind::Wall | Kind::Recent => covers(),
            Kind::Poster => bits::poster_stamp() ^ covers() << 8,
            Kind::Coin | Kind::Counter => bits::poke_stamp(kind),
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
            Kind::Music | Kind::Cover => music::widget_stamp(),
            Kind::Radio => radio::widget_stamp(),
            Kind::Record => voice::stamp(),
            Kind::Download => {
                let at = foil_store_getting();
                if at < 0 { u32::MAX } else { (at as u32) << 8 | foil_store_progress() as u32 & 0xff }
            }
            Kind::Resume => covers(),
            Kind::Games => covers(),
            Kind::Storage => (foil_shrink_done() as u32) << 8 ^ games::count() as u32 ^ (port_card() as u32) << 24,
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
    if let Some(n) = kind.foil() {
        return foil(b, w, h, kind, n);
    }
    if let Some(n) = kind.own() {
        return own::value(b, w, h, kind, n);
    }
    if kind.art().is_some() {
        return arts::put(b, kind, w, h);
    }
    match kind {
        Kind::House => house::room_widget(b, w, h),
        Kind::Lamp => house::lamp_widget(b, w, h),
        Kind::Scenes => house::scenes_widget(b, w, h),
        Kind::Photo => own::photo(b, w, h),
        Kind::Desk => own::desk(b, w, h),
        Kind::Scene | Kind::Planets => {
            toys::put(b, kind, w, h);
            if kind == Kind::Scene { airs::opens() } else { act(A_DASH, Do::Still as i32) }
        }
        Kind::Moni => banner::fill(b, w, h),
        Kind::Status => status_line(b, w),
        Kind::Clock => clock(b, w, h),
        Kind::Resume => cards::reel(b, w, h),
        Kind::Fresh if w < 340 => cards::fresh(b, w, h),
        Kind::Games | Kind::Fresh | Kind::Best if is_narrow || h < TALL => opener(b, w, h, kind),
        Kind::Games => shelf(b, w, h),
        Kind::Fresh | Kind::Best => row(b, w, h, kind),
        Kind::Weather => cards::weather(b, w, h),
        Kind::Storage if storage_twice(b, w, h) => go(S_STORAGE),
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
            faces::told(b, w, h, Text::<8>::new().num(full, 1).add(b"%").as_ptr(), c"Storage", theme().ink, theme().quiet);
            go(S_STORAGE)
        }
        Kind::Music | Kind::News if is_narrow && is_line => opener(b, w, h, kind),
        Kind::Music => music::widget(b, w, h),
        Kind::Radio => radio::widget(b, w, h),
        Kind::News => news::widget(b, w, h, key_room()),
        Kind::Days => days(b, w, h),
        Kind::World if is_narrow => opener(b, w, h, kind),
        Kind::World => world(b, w, h),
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
        Kind::Record => voice::widget(b, w, h),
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
        b.text(c"My games", bold(22), t.ink).pos(24 + key_room(), 16);
        b.text(c"See all", plain(), t.quiet).align(LV_ALIGN_TOP_RIGHT, -24, 18);
    }
    if games::count() == 0 {
        b.text(c"No games on this device yet", plain(), t.quiet).align(LV_ALIGN_CENTER, 0, if h < TALL { 0 } else { 14 });
    }
    for (i, g) in (0..grid.count()).zip(games::all()) {
        let (x, y) = grid.at(i);
        if is_editing() {
            games::cover(b, g.at, x, y, grid.size, 54);
        } else {
            holds(g.cover_key(b, x, y, grid.size));
        }
        if grid.has_names {
            b.own_line(g.name(), plain(), t.ink, x, y + grid.size + 6, grid.size);
        }
    }
    go(S_HOME)
}

/// The month, the day and the day of the week.
pub fn date_words(now: &ui_moment_t) -> Text<32> {
    const DAYS: [&CStr; 7] = [c"Sun", c"Mon", c"Tue", c"Wed", c"Thu", c"Fri", c"Sat"];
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
    if w >= 330 {
        return clock_and_sky(b, w, h, &now);
    }
    let size = faces::fit(time.as_ptr(), w - 36, h - 44);
    b.text_at(time.as_ptr(), bold(size), t.ink).align(LV_ALIGN_CENTER, 0, -14);
    let date = date_words(&now);
    let words = if now.set { date.as_ptr() } else if w < NARROW { c"".as_ptr() } else { c"Set once connected".as_ptr() };
    b.text_at(words, plain(), t.quiet).align(LV_ALIGN_CENTER, 0, size * 5 / 8);
    Do::Face.action(0)
}

/// The date, and the day of the week.
pub fn day_parts(now: &ui_moment_t) -> (Text<32>, Text<32>) {
    const DAYS: [&CStr; 7] = [c"Sunday", c"Monday", c"Tuesday", c"Wednesday", c"Thursday", c"Friday", c"Saturday"];
    let day = Text::new().add(word(DAYS.get(now.weekday as usize).copied().unwrap_or(c"")).to_bytes());
    if unsafe { foil_settings.lang } != 0 {
        return (Text::new().num(now.month as i32, 1).add(b".").num(now.day as i32, 2), day);
    }
    (Text::new().num(now.month as i32, 1).add("월 ".as_bytes()).num(now.day as i32, 1).add(&"일 ".as_bytes()[..3]), day)
}
/// The day in full where there is room for it.
pub fn day_words(now: &ui_moment_t) -> Text<48> {
    if unsafe { foil_settings.lang } != 0 {
        return Text::new().add(date_words(now).bytes());
    }
    const DAYS: [&str; 7] = ["일요일", "월요일", "화요일", "수요일", "목요일", "금요일", "토요일"];
    let of = |n: u32, unit: &str, to: Text<48>| to.num(n as i32, 1).add(unit.as_bytes());
    let day = DAYS.get(now.weekday as usize).copied().unwrap_or("");
    of(now.day as u32, "일 ", of(now.month as u32, "월 ", Text::new())).add(day.as_bytes())
}
/// The time and the day; across from them how warm it is and how the next hours will be.
fn clock_and_sky(b: Obj, w: i32, h: i32, now: &ui_moment_t) -> Action {
    let t = theme();
    let time = clock_words(now);
    let is_large = h > 300;
    let left = 20 + key_room();
    let size = if is_large { faces::fit(time.as_ptr(), w - 48, h / 2) } else { faces::fit(time.as_ptr(), w / 2 - left, h - 40) };
    b.text_at(time.as_ptr(), bold(size), t.ink).pos(left, if is_large { 40 } else { 6 });
    let words = day_words(now);
    let words = if now.set { words.as_ptr() } else { c"Set once connected".as_ptr() };
    b.text_at(words, plain(), t.quiet).align(LV_ALIGN_BOTTOM_LEFT, left, -14);
    if let Some(air) = airs::now() {
        let (x, y, wide, tall) = if is_large { (24, h / 2 + 10, w - 48, h / 4) } else { (w / 2 + 40, h / 2 - 24, w / 2 - 62, 44) };
        cards::trend(b, (x, y), wide, tall, &air);
        b.text_at(airs::degrees(air.temp).as_ptr(), bold(if is_large { 64 } else { 28 }), t.ink).align(LV_ALIGN_BOTTOM_RIGHT, -20, -10);
    }
    go(S_CLOCK)
}

/// One line for what else there is to know: the network and the room that is left.
fn status_line(b: Obj, w: i32) -> Action {
    let t = theme();
    let up = unsafe { foil_wifi_state() == FOIL_WIFI_UP };
    let left = 16 + key_room();
    b.icon_small(fixed!(foil_icon_wifi), if up { t.good } else { t.quiet }, left + 12, 0);
    b.text(if up { c"Connected" } else { c"Not connected" }, bold(18), if up { t.good } else { t.quiet }).align(LV_ALIGN_LEFT_MID, left + 32, 0);
    // What is left in the device, and on the card when there is one: a thin bar for each, one over the other.
    let (mut all, mut free, mut card_all, mut card_free) = (0u64, 0u64, 0u64, 0u64);
    let has_card = unsafe {
        ui_storage_now(&mut all, &mut free);
        ui_card_now(&mut card_all, &mut card_free)
    };
    let bar = |y: i32, name: &'static CStr, all: u64, free: u64| {
        let mut size = [0 as c_char; 24];
        unsafe { ui_size_words(free, size.as_mut_ptr(), size.len() as i32) };
        let size = unsafe { CStr::from_ptr(size.as_ptr()) }.to_bytes();
        let words = if has_card { Text::<48>::new().add(word(name).to_bytes()).add(b" ").add(size) } else { Text::<48>::new().form(word(c"%s free"), size) };
        let font = if has_card { bold(16) } else { plain() };
        b.text_at(words.as_ptr(), font, t.quiet).align(LV_ALIGN_RIGHT_MID, -18, y);
        // Each bar begins where the longest words could: so the two stand one under the other.
        let (long, tall) = (84, if has_card { 5 } else { 6 });
        let wide = if has_card { 132 } else { unsafe { ui_text_width(words.as_ptr(), font) } };
        let full = percent_of(all, free);
        let track = b.plate(w - 18 - wide - 12 - long, 0, long, tall, t.line, PILL).align(LV_ALIGN_LEFT_MID, w - 18 - wide - 12 - long, y);
        track.plate(0, 0, (long * full / 100).max(tall), tall, if full >= 90 { ALERT } else { accent() }, PILL);
    };
    if has_card {
        bar(-11, c"Device", all, free);
        bar(11, c"SD card", card_all, card_free);
    } else {
        bar(0, c"Device", all, free);
    }
    go(S_STORAGE)
}

/// A picture, a title and a line under it, and a bar for how full it is.
pub fn fact(b: Obj, w: i32, image: Fixed, title: *const c_char, words: *const c_char, percent: Option<i32>, warn: bool) {
    let t = theme();
    let (badge_y, y) = if percent.is_some() { (18, 14) } else { (31, 28) };
    let x = 20 + key_room();
    b.badge(image, 48).pos(x, badge_y);
    let room = w - x - 78;
    b.own_line(title, plain(), t.quiet, x + 62, y, room);
    b.own_line(words, bold(20), t.ink, x + 62, y + 27, room);
    if let Some(percent) = percent {
        let long = w - 40;
        let track = b.plate(20, 82, long, 10, t.line, PILL);
        track.plate(0, 0, (long * percent.clamp(0, 100) / 100).max(10), 10, if warn { ALERT } else { accent() }, PILL);
    }
}

fn storage_percent() -> i32 {
    let (mut all, mut left) = (0u64, 0u64);
    unsafe { ui_storage_now(&mut all, &mut left) };
    percent_of(all, left)
}
/// How full it is.
fn percent_of(all: u64, left: u64) -> i32 {
    // Counted in 64 KB, a hundred times a card of a terabyte still fits the 32 bits this chip divides by itself.
    let (all, used) = ((all >> 16) as u32, (all.saturating_sub(left) >> 16) as u32);
    if all == 0 { 0 } else { (used * 100 / all) as i32 }
}
// Not among the declarations of c.rs yet: core/ui_kit.h.
extern "C" {
    fn ui_card_now(all: *mut u64, left: *mut u64) -> bool;
}
/// With a card in it: the device and the card, a bar for each, one over the other. False without one.
fn storage_twice(b: Obj, w: i32, h: i32) -> bool {
    let (mut all, mut left, mut card_all, mut card_left) = (0u64, 0u64, 0u64, 0u64);
    if !unsafe { ui_storage_now(&mut all, &mut left); ui_card_now(&mut card_all, &mut card_left) } {
        return false;
    }
    let t = theme();
    let is_large = h >= 190 && w >= 300;
    let (font, thick) = if is_large { (bold(22), 14) } else if w >= 300 { (bold(20), 10) } else { (bold(if w < 150 { 16 } else { 18 }), 8) };
    let side = if w < 150 { 12 } else { 18 };
    let (long, letters) = (w - 2 * side, unsafe { lv_font_get_line_height(font) });
    let one = letters + 6 + thick;
    let pitch = ((h - 2 * one) / 3 + one).min(one + 34);
    let top = (h - pitch - one) / 2;
    for (i, (name, all, left)) in (0..).zip([(c"Built-in", all, left), (c"SD card", card_all, card_left)]) {
        let (y, full) = (top + i * pitch, percent_of(all, left));
        let in_way = if i == 0 { key_room() } else { 0 };
        b.line(name.as_ptr(), font, t.ink, side + in_way, y, long - in_way);
        if w >= 150 {
            let mut size = [0 as c_char; 24];
            unsafe { ui_size_words(left, size.as_mut_ptr(), size.len() as i32) };
            let size = unsafe { CStr::from_ptr(size.as_ptr()) };
            // How much is free where there is room to say so, else how full it is.
            let words = if w >= 300 { Text::<48>::new().form(word(c"%s free"), size.to_bytes()) } else { Text::<48>::new().num(full, 1).add(b"%") };
            let wide = unsafe { ui_text_width(words.as_ptr(), font) };
            b.text_at(words.as_ptr(), font, t.quiet).pos(w - side - wide, y);
        }
        let track = b.plate(side, y + letters + 6, long, thick, t.line, PILL);
        track.plate(0, 0, (long * full / 100).max(thick), thick, if full >= 90 { ALERT } else { accent() }, PILL);
    }
    true
}
fn storage(b: Obj, w: i32) -> Action {
    let (mut all, mut left) = (0u64, 0u64);
    let mut size = [0 as c_char; 24];
    let left_words = unsafe {
        ui_storage_now(&mut all, &mut left);
        ui_size_words(left, size.as_mut_ptr(), size.len() as i32);
        CStr::from_ptr(size.as_ptr())
    };
    let words = Text::<48>::new().form(word(c"%s free"), left_words.to_bytes());
    let percent = storage_percent();
    fact(b, w, fixed!(foil_icon_box), word(c"Storage").as_ptr(), words.as_ptr(), Some(percent), percent >= 90);
    go(S_STORAGE)
}

fn hub(b: Obj, w: i32) -> Action {
    let (up, ready) = unsafe { (foil_wifi_state() == FOIL_WIFI_UP, foil_hub_state() == FOIL_HUB_READY) };
    let title = if up { unsafe { foil_wifi_name() } } else { word(c"Wi-Fi").as_ptr() };
    let words = if !up { c"Not connected" } else if ready { c"Hub connected" } else { c"Hub not connected" };
    fact(b, w, fixed!(foil_icon_link), title, word(words).as_ptr(), None, false);
    go(if up { S_HUB } else { S_WIFI })
}

fn download(b: Obj, w: i32) -> Action {
    let (item, percent) = unsafe {
        let at = foil_store_getting();
        (if at < 0 { None } else { foil_store_item(at).as_ref() }, foil_store_progress())
    };
    let words = item.map_or(word(c"Nothing is downloading").as_ptr(), |it| it.name.as_ptr());
    fact(b, w, fixed!(foil_icon_grid), word(c"Downloads").as_ptr(), words, item.map(|_| percent), false);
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
        b.text(c"Store", plain(), t.quiet).align(LV_ALIGN_TOP_RIGHT, -24, 18);
    }
    let count = unsafe {
        foil_row_want(of);
        foil_row_seen();
        foil_row_count(of)
    };
    if count == 0 {
        let ready = unsafe { foil_hub_state() } == FOIL_HUB_READY;
        let words = if ready { c"Loading new games" } else { c"Connect the hub to see them here" };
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
    const WEEK: [&CStr; 7] = [c"Sun", c"Mon", c"Tue", c"Wed", c"Thu", c"Fri", c"Sat"];
    let (t, now) = (theme(), moment());
    let action = Do::Open.action(Kind::Days as i32);
    if h < 220 || w < NARROW {
        let (day, name) = (Text::<16>::new().num(now.day as i32, 1), WEEK[now.weekday as usize % 7]);
        let ink = if now.weekday == 0 { ALERT } else { t.ink };
        if w > 300 {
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
    let letters = if cell >= 70 && tall >= 60 { 28 } else { 18 };
    let mid = |x: i32| 12 + x * cell + cell / 2 - w / 2;
    for (i, name) in (0..).zip(WEEK) {
        b.text(name, bold(16), if i == 0 { ALERT } else { t.quiet }).align(LV_ALIGN_TOP_MID, mid(i), 14);
    }
    for d in 1..=count {
        let at = first + d - 1;
        let y = 12 + (at / 7 + 1) * tall;
        let is_today = d == now.day as i32;
        if is_today {
            b.plate(0, 0, letters + 14, letters + 10, accent(), PILL).unflag(LV_OBJ_FLAG_CLICKABLE).align(LV_ALIGN_TOP_MID, mid(at % 7), y - 3);
        }
        let ink = if is_today { INK } else if at % 7 == 0 { ALERT } else { t.ink };
        b.text_at(Text::<16>::new().num(d, 1).as_ptr(), bold(letters), ink).align(LV_ALIGN_TOP_MID, mid(at % 7), y);
    }
    action
}

fn world(b: Obj, w: i32, h: i32) -> Action {
    let t = theme();
    let action = Do::Open.action(Kind::World as i32);
    if !moment().set {
        b.badge(fixed!(foil_icon_globe), 48).align(LV_ALIGN_CENTER, 0, -20);
        b.text(c"Set once connected", plain(), t.quiet).align(LV_ALIGN_CENTER, 0, 28);
        return action;
    }
    let rows = ((h - 20) / 42).clamp(1, 5);
    let tall = (h - 24) / rows;
    for i in 0..rows {
        let mut name = core::ptr::null();
        let minute = unsafe { ui_world_minute(i, &mut name) };
        let mid = 12 + i * tall + tall / 2 - h / 2;
        let is_day = (360..1080).contains(&minute);
        let has_sky = w >= 260; // or the name would run into the time
        if has_sky {
            b.icon_small(if is_day { fixed!(foil_icon_sun) } else { fixed!(foil_icon_moon) }, if is_day { GOLD } else { t.quiet }, 34 + key_room(), mid);
        }
        b.text_at(name, plain(), t.ink).align(LV_ALIGN_LEFT_MID, if has_sky { 58 } else { 18 } + key_room(), mid);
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
            fact(b.inner(w, LINE), w, fixed!(foil_icon_dice), word(c"Game of the day").as_ptr(), word(c"No games yet").as_ptr(), None, false);
        }
        return go(S_STORE);
    }
    let day = now.month as i32 * 31 + now.day as i32;
    let Some(g) = games::all().nth((day * 7919 % count) as usize) else { return go(S_HOME) };
    let detail = act(A_DETAIL, g.index);
    cover_tile(b, &g, w, h, c"Game of the day");
    detail
}

fn note(b: Obj, w: i32, h: i32) -> Action {
    let text = unsafe { ui_note_latest() };
    if unsafe { *text } == 0 {
        return opener(b, w, h, Kind::Note);
    }
    let left = 22 + key_room();
    news::lines(b, text, bold(20), theme().ink, (left, 18), w - left - 20, ((h - 30) / 27).max(1));
    Do::Open.action(Kind::Note as i32)
}

fn todo(b: Obj, w: i32, h: i32) -> Action {
    let t = theme();
    let action = Do::Open.action(Kind::Todo as i32);
    let mut done = 0;
    let count = unsafe { ui_todo_count(&mut done) };
    if count == 0 && h < TALL {
        fact(b, w, fixed!(foil_icon_todo), word(c"To-do").as_ptr(), word(c"Nothing yet").as_ptr(), None, false);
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
    // What is left comes first.
    let open = (0..count).filter(|&i| !item(i).1);
    let shut = (0..count).filter(|&i| item(i).1);
    let has_head = h >= 200;
    let top = if has_head { 56 } else { 0 };
    if has_head {
        b.text(c"To-do", bold(22), t.ink).pos(20 + key_room(), 16);
        let of = Text::<24>::new().num(done, 1).add(b" / ").num(count, 1);
        if !is_editing() {
            b.text_at(of.as_ptr(), plain(), t.quiet).align(LV_ALIGN_TOP_RIGHT, -20, 17);
        }
    }
    const ROW: i32 = 48;
    let rows = ((h - top - 12) / ROW).max(1).min(count);
    let y = if has_head { top } else { (h - rows * ROW) / 2 };
    for (n, i) in (0..rows).zip(open.chain(shut)) {
        let (text, is_done) = item(i);
        let wide = w - 16;
        let k = b.plate(8, y + n * ROW + 2, wide, ROW - 4, t.card, 14);
        if is_editing() {
            k.unflag(LV_OBJ_FLAG_CLICKABLE);
        } else {
            holds(k.press(t.line, Do::Tick.action(i)));
        }
        let tick = k.plate(10, 8, 28, 28, if is_done { accent() } else { t.card }, 8).unflag(LV_OBJ_FLAG_CLICKABLE);
        if is_done { tick.icon_small(fixed!(foil_icon_check), INK, 14, 0) } else { tick.outline(t.quiet, 2) };
        news::lines(k, text, plain(), if is_done { t.quiet } else { t.ink }, (52, 10), wide - 68, 1);
        if is_done {
            let long = unsafe { ui_text_width(text, plain()) }.min(wide - 68);
            k.plate(52, 22, long, 2, t.quiet, 0).unflag(LV_OBJ_FLAG_CLICKABLE);
        }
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
    let words = if running { c"Timer running" } else { c"Timer" };
    let percent = (running && whole > 0).then(|| 100 - left / (whole / 100).max(1));
    fact(b, w, fixed!(foil_icon_timer), word(words).as_ptr(), time.as_ptr(), percent, false);
    Do::Open.action(Kind::Timer as i32)
}

/// The ones that only open something, and what the others are while they have nothing to show.
pub fn opener(b: Obj, w: i32, h: i32, kind: Kind) -> Action {
    let (image, name) = face(kind);
    let words = b.text(name, plain(), theme().ink);
    if is_makers_name(kind, name) {
        words.words(name.as_ptr()); // past the dictionary
    }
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
