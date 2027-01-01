//! The settings: all of them on one page, in cards of what belongs together.

use core::ffi::{c_char, c_void, CStr};
use core::sync::atomic::{AtomicBool, AtomicU8, Ordering::Relaxed};

use crate::c::*;
use crate::frame::{is_tall, page_stage, EDGE, TOP};
use crate::lv::*;
use crate::parts::{self, Look};
use crate::text::Text;

pub const GAP: i32 = 12;

/// One card with rows in it, a hair between two.
pub struct Card {
    on: Obj,
    wide: i32,
    /// How far down the next row begins, and how much more it is given than the others.
    y: i32,
    more: i32,
    row: i32,
}
impl Card {
    pub fn new(on: Obj, x: i32, y: i32, wide: i32, rows: i32, row: i32) -> Card {
        Card { on: on.plate(x, y, wide, rows * row, theme().card, CARD), wide, y: 0, more: 0, row }
    }
    /// The next row has so much room under what it says.
    fn below(&mut self, more: i32) -> &mut Card {
        self.more = more;
        self
    }
    fn row(&mut self, icon: Fixed, name: &CStr, action: Option<Action>) -> Obj {
        let t = theme();
        let (y, more) = (self.y, core::mem::take(&mut self.more));
        let whole = self.on.plate(0, y, self.wide, self.row + more, t.card, CARD);
        if let Some(a) = action {
            whole.press(t.line, a);
        }
        if y > 0 {
            self.on.plate(62, y, self.wide - 80, 1, t.line, 0);
        }
        self.y += self.row + more;
        // What it says keeps to the upper part, where a row that is no taller has all of it.
        let r = if more > 0 { whole.plate(0, 0, self.wide, self.row, t.card, CARD).opacity(0).unflag(LV_OBJ_FLAG_CLICKABLE) } else { whole };
        r.icon_duo_small(icon, 26, 34, 0);
        r.text(name, bold(20), t.ink).align(LV_ALIGN_LEFT_MID, 62, 0);
        r
    }
    /// What it is now, and an arrow where another page opens.
    pub fn value(&mut self, icon: Fixed, name: &CStr, value: *const c_char, action: Action, opens: bool) -> Obj {
        // ui_word() only reads a C string, which `value` is, and what it gives back stays.
        self.shown(icon, name, unsafe { ui_word(value) }, action, opens)
    }
    /// The same with a value that is shown as it is.
    fn shown(&mut self, icon: Fixed, name: &CStr, value: *const c_char, action: Action, opens: bool) -> Obj {
        let t = theme();
        let r = self.row(icon, name, Some(action));
        let right = if opens { 46 } else { 22 };
        let l = r.own_text(value, plain(), t.quiet);
        // A name as long as the row would run into its title.
        let most = self.wide - 230;
        unsafe {
            if ui_text_width(value, plain()) > most {
                lv_label_set_long_mode(l.0, LV_LABEL_LONG_MODE_DOTS);
                lv_obj_set_size(l.0, most, lv_font_get_line_height(plain()));
            }
        }
        l.align(LV_ALIGN_RIGHT_MID, -right, 0);
        if opens {
            r.icon(fixed!(foil_icon_next), t.quiet).align(LV_ALIGN_RIGHT_MID, -16, 0);
        }
        r
    }
    /// A bar the finger pulls. `idle` when the device chooses for itself: any pull takes it over.
    pub fn slider(&mut self, icon: Fixed, name: &CStr, percent: i32, is_idle: bool, is_sound: bool) {
        let t = theme();
        let r = self.row(icon, name, None);
        // The track is taller than what is seen of it, for the finger.
        let k = r.plate(self.wide - 24 - BAR, (self.row - TRACK) / 2, BAR, TRACK, t.card, 0).opacity(0);
        k.flag(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_USER_4).unflag(LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_SCROLL_CHAIN);
        unsafe { lv_obj_set_ext_click_area(k.0, 10) };
        k.plate(0, (TRACK - 8) / 2, BAR, 8, t.line, PILL);
        k.plate(0, (TRACK - 8) / 2, 8, 8, if is_idle { t.quiet } else { accent() }, PILL);
        k.plate(0, (TRACK - KNOB) / 2, KNOB, KNOB, if is_idle { t.quiet } else { accent() }, PILL);
        lay(k, percent);
        for code in [LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST] {
            k.on(code, pulled, is_sound as usize);
        }
    }
    fn switch(&mut self, place_of: usize, icon: Fixed, name: &CStr, is_on: bool, action: Action) {
        let t = theme();
        let r = self.row(icon, name, Some(action));
        let track = r.plate(0, 0, 56, 32, if is_on { accent() } else { t.line }, PILL).align(LV_ALIGN_RIGHT_MID, -20, 0);
        let place = |on: bool| if on { 27 } else { 3 };
        let knob = track.plate(place(is_on), 3, 26, 26, if is_on { INK } else { t.card }, PILL);
        // It goes over when it was pressed, not when the page is opened.
        static LAST: [AtomicU8; 2] = [AtomicU8::new(0), AtomicU8::new(0)];
        let was = LAST[place_of].swap(1 + is_on as u8, Relaxed);
        if was != 0 && (was == 2) != is_on {
            unsafe { ui_slide_x(knob.0, place(!is_on), place(is_on), 180) };
        }
    }
    /// All there is to choose from, next to the name: the one that is on is filled.
    fn choice(&mut self, icon: Fixed, name: &CStr, all: &[Pick]) {
        let r = self.row(icon, name, None);
        let wide: i32 = all.iter().map(|p| p.wide() + KEY_GAP).sum();
        lay_picks(r, all, self.wide - 20 - wide + KEY_GAP, (self.row - KEY) / 2, self.wide);
    }
}

/// One of a few to choose from.
struct Pick {
    name: Text<32>,
    is_on: bool,
    action: Action,
}
const KEY: i32 = 34;
const KEY_GAP: i32 = 4;
impl Pick {
    fn new(name: &'static CStr, is_on: bool, action: Action) -> Pick {
        Pick { name: Text::new().add(word(name).to_bytes()), is_on, action }
    }
    fn minutes(n: i32, now: i32, action: Action) -> Pick {
        Pick { name: Text::new().form(word(c"%dm"), Text::<8>::new().num(n, 1).bytes()), is_on: n == now, action }
    }
    fn wide(&self) -> i32 {
        unsafe { ui_text_width(self.name.as_ptr(), bold(18)) + 20 }.max(48)
    }
}
/// One after the other from `x`, and on the next line when the edge is reached. How many lines it took.
fn lay_picks(on: Obj, all: &[Pick], x: i32, y: i32, edge: i32) -> i32 {
    let (mut at, mut line) = (x, 0);
    for p in all {
        let w = p.wide();
        if at + w > edge && at > x {
            (at, line) = (x, line + 1);
        }
        if !on.is_none() {
            let k = on.plate(at, y + line * KEY_LINE, w, KEY, if p.is_on { accent() } else { theme().line }, PILL);
            k.own_text(p.name.as_ptr(), bold(18), if p.is_on { INK } else { theme().ink }).center();
            unsafe { lv_obj_set_ext_click_area(k.0, 2) };
            if !p.is_on {
                k.press(theme().paper, p.action);
            }
        }
        at += w + KEY_GAP;
    }
    line + 1
}
const KEY_LINE: i32 = KEY + 8;

const BAR: i32 = 230;
const KNOB: i32 = 22;
const TRACK: i32 = 46;
fn lay(k: Obj, percent: i32) {
    let x = (BAR - KNOB) * percent.clamp(0, 100) / 100;
    unsafe {
        lv_obj_set_size(lv_obj_get_child(k.0, 1), x + KNOB / 2, 8);
        Obj(lv_obj_get_child(k.0, 2)).pos(x, (TRACK - KNOB) / 2);
    }
}
unsafe extern "C" fn pulled(e: *mut c_void) {
    let (k, is_sound) = (Obj(lv_event_get_target(e)), lv_event_get_user_data(e) as usize == 1);
    let code = lv_event_get_code(e);
    if code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST {
        foil_settings_save();
        if is_sound {
            foil_chime(CHIME_LEVEL); // how loud that is can only be heard
        }
        return again();
    }
    let (mut at, mut area) = (lv_point_t { x: 0, y: 0 }, lv_area_t { x1: 0, y1: 0, x2: 0, y2: 0 });
    lv_indev_get_point(lv_indev_active(), &mut at);
    lv_obj_get_coords(k.0, &mut area);
    let percent = ((at.x - area.x1 - KNOB / 2) * 100 / (BAR - KNOB)).clamp(0, 100);
    if is_sound {
        foil_settings.volume = percent;
    } else {
        foil_settings.brightness = percent.max(10);
        port_brightness(foil_settings.brightness);
    }
    lay(k, percent);
}

const ROW: i32 = 66;
/// The name of a group over its card.
const NAME: i32 = 40;

/// The cards of one column, one under the other, each with what it is about over it.
struct Column {
    on: Obj,
    x: i32,
    y: i32,
    wide: i32,
    row: i32,
}
impl Column {
    /// `more`: what its rows are given beyond that, together.
    fn group(&mut self, name: &CStr, rows: i32, more: i32) -> Card {
        self.on.text(name, bold(18), theme().quiet).pos(self.x + 10, self.y + 10);
        let mut c = Card::new(self.on, self.x, self.y + NAME, self.wide, rows, self.row);
        let high = rows * self.row + more;
        unsafe { lv_obj_set_height(c.on.0, high) };
        c.y = 0;
        self.y += NAME + high + GAP;
        c
    }
}

/// The storage has a bar under it, and the version what is said about it.
const FILLED: i32 = 18;
const SAID: i32 = 40;

/// # Safety
/// `s` and its words live while this is drawn; `blue` may be null.
#[no_mangle]
unsafe extern "C" fn ui_tab_settings(s: *const ui_set_t) {
    let s = &*s;
    page_stage();
    let page = stage();
    // Two columns that are pushed up and down together, or one after the other on a glass that stands.
    let on = Obj::root().plate(0, 0, page.page_w, page.page_h, theme().paper, 0).flag(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_scroll_dir(on.0, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(on.0, LV_SCROLLBAR_MODE_OFF);
    let tall = is_tall();
    let all = page.page_w - 2 * EDGE;
    let wide = if tall { all } else { (all - GAP) / 2 };

    // Nothing is one press after another: all there is to choose lies open.
    let (is_heard, chosen) = (foil_settings.effects, foil_settings.tone);
    let tone = |i: i32, name| Pick::new(name, is_heard && chosen == i, act(A_EFFECTS, i + 2));
    let tones = [Pick::new(c"Off", !is_heard, act(A_EFFECTS, 1)), tone(0, c"Bell"), tone(1, c"Wood"), tone(2, c"Water drop"), tone(3, c"Game console"), tone(4, c"Music box")];
    let heard = lay_picks(Obj::NONE, &tones, PICKS_AT, 0, wide - 16) * KEY_LINE + 6;

    // Both columns end on the same line: the rows of the shorter one are a little taller.
    let rows = (10, 12 + !s.blue.is_null() as i32);
    let (left, right) = (rows.0 * ROW + heard, rows.1 * ROW + FILLED + SAID);
    let high = if tall { 0 } else { left.max(right) };
    let mut col = Column { on, x: EDGE, y: TOP - 8, wide, row: ROW + (high - left).max(0) / rows.0 };
    let mut other = Column { on, x: EDGE + wide + GAP, y: TOP - 8, wide, row: ROW + (high - right).max(0) / rows.1 };
    // What asks to be done comes first.
    let is_new = *s.newer != 0 && !IS_OPEN.load(Relaxed) || IS_FIRST.load(Relaxed);
    IS_OPEN.store(true, Relaxed);
    IS_FIRST.store(is_new, Relaxed);
    if tall && is_new {
        device(&mut col, s);
    }
    display(&mut col, s);
    idle(&mut col);
    let mut c = col.group(c"Sound", 2, heard);
    c.slider(fixed!(foil_icon_sound), c"Volume", s.volume, false, true);
    let r = c.below(heard).row(fixed!(foil_icon_media), c"Sound effects", None);
    lay_picks(Obj(lv_obj_get_parent(r.0)), &tones, PICKS_AT, col.row - 6, wide - 16);

    let col = if tall { &mut col } else { &mut other };
    if !tall && is_new {
        device(col, s);
    }
    connections(col, s);
    time(col);
    if !is_new {
        device(col, s);
    }
    // Room under the last card.
    on.plate(0, col.y.max(page.page_h), 10, 6, theme().paper, 0);
}
const PICKS_AT: i32 = 20;

/// The page is being looked at, and the device's card was first when it opened: it stays where it is
/// until then, for whoever asks for a new version there reads the answer there.
static IS_OPEN: AtomicBool = AtomicBool::new(false);
static IS_FIRST: AtomicBool = AtomicBool::new(false);
pub fn left() {
    IS_OPEN.store(false, Relaxed);
    IS_FIRST.store(false, Relaxed);
}

unsafe fn display(col: &mut Column, s: &ui_set_t) {
    let wide = col.wide;
    let mut c = col.group(c"Display", 5, 0);
    c.slider(fixed!(foil_icon_sun), c"Brightness", s.light, s.light_by_itself, false);
    c.switch(1, fixed!(foil_icon_light), c"Auto brightness", s.light_by_itself, act(A_BRIGHT, 2));
    let r = c.row(fixed!(foil_icon_paint), c"Theme", None);
    for (i, (&paper, &mark)) in (0..).zip(s.paper.iter().zip(&s.mark)) {
        const SIDE: i32 = 28;
        let is_on = i == s.theme;
        let k = r.plate(wide - 20 - (8 - i) * (SIDE + 6) + 6, (c.row - SIDE) / 2, SIDE, SIDE, paper, PILL).outline(if is_on { accent() } else { theme().line }, if is_on { 3 } else { 2 });
        k.plate(0, 0, 10, 10, mark, PILL).center();
        lv_obj_set_ext_click_area(k.0, 4);
        k.press(paper, act(A_THEME, i + 1));
    }
    let turn = |i: i32, name| Pick::new(name, s.turned == i, act(A_TURN, i + 1));
    c.choice(fixed!(foil_icon_again), c"Rotation", &[turn(0, c"0°"), turn(1, c"90°"), turn(2, c"180°"), turn(3, c"270°")]);
    let charge = |i: i32, name| Pick::new(name, foil_settings.charge == i, act(A_CHARGE, i + 1));
    c.choice(fixed!(foil_icon_power), c"Battery icon", &[charge(0, c"Auto"), charge(1, c"Always"), charge(2, c"Hidden")]);
}

unsafe fn idle(col: &mut Column) {
    let mut c = col.group(c"When nobody uses it", 3, 0);
    c.value(fixed!(foil_icon_clock), c"Clock screen", crate::locks::name().as_ptr(), act(A_REST, 0), true);
    let (dark, off) = (foil_settings.dark, foil_settings.off);
    let after = |n: i32| Pick::minutes(n, dark, act(A_REST, 100 + n));
    c.choice(fixed!(foil_icon_watch), c"Show clock", &[after(1), after(5), after(30), Pick::new(c"Off", dark == 0, act(A_REST, 100))]);
    let after = |n: i32| Pick::minutes(n, off, act(A_REST, 200 + n));
    c.choice(fixed!(foil_icon_moon), c"Screen off", &[after(10), after(30), after(60), Pick::new(c"Never", off == 0, act(A_REST, 200))]);
}

unsafe fn connections(col: &mut Column, s: &ui_set_t) {
    let mut c = col.group(c"Connections", if s.blue.is_null() { 3 } else { 4 }, 0);
    if foil_wifi_state() == FOIL_WIFI_UP {
        c.shown(fixed!(foil_icon_net), c"Wi-Fi", s.wifi, go(S_WIFI), true); // the network's own name
    } else {
        c.value(fixed!(foil_icon_net), c"Wi-Fi", s.wifi, go(S_WIFI), true);
    }
    if !s.blue.is_null() {
        c.value(fixed!(foil_icon_blue), c"Bluetooth", s.blue, go(S_BLUE), true);
    }
    c.value(fixed!(foil_icon_link), c"Hub", s.hub, go(S_HUB), true);
    c.value(fixed!(foil_icon_house), c"Home Assistant", crate::house::link_words().as_ptr(), crate::house::to_link(), true);
}

unsafe fn time(col: &mut Column) {
    let mut c = col.group(c"Time and place", 4, 0);
    c.value(fixed!(foil_icon_cal), c"Date and time", if foil_settings.ahead != 0 { c"By hand" } else if moment().set { c"Auto" } else { c"Not set yet" }.as_ptr(), act(A_CLOCK, 0), true);
    // Both turn it over, and the one that is on cannot be pressed.
    let hours = |name, is_on| Pick::new(name, is_on, act(A_MARK, 0));
    c.choice(fixed!(foil_icon_clock), c"Hours", &[hours(c"AM and PM", foil_settings.ampm), hours(c"24 hours", !foil_settings.ampm)]);
    c.value(fixed!(foil_icon_sky), c"Weather for", crate::sky::place().as_ptr(), act(A_REST, 3), true);
    let is_english = foil_settings.lang != 0;
    c.choice(fixed!(foil_icon_globe), c"Language", &[Pick::new(c"한국어", !is_english, act(A_LANG, 1)), Pick::new(c"English", is_english, act(A_LANG, 2))]);
}

unsafe fn device(col: &mut Column, s: &ui_set_t) {
    let (t, wide, row) = (theme(), col.wide, col.row);
    let mut c = col.group(c"Device", 5, FILLED + SAID);
    let r = Obj(lv_obj_get_parent(c.below(FILLED).value(fixed!(foil_icon_box), c"Storage", s.room, go(S_STORAGE), true).0));
    let long = wide - 62 - 22;
    let bar = r.plate(62, row - 8, long, 8, t.line, PILL).unflag(LV_OBJ_FLAG_CLICKABLE);
    bar.plate(0, 0, (long * s.full / 100).max(8), 8, if s.full > 95 { ALERT } else { accent() }, PILL).unflag(LV_OBJ_FLAG_CLICKABLE);
    let place = |n: i32, name| Pick::new(name, s.place == n, act(A_PLACE, n));
    c.choice(fixed!(foil_icon_down), c"New apps go to", &[place(1, c"Built-in"), place(2, c"SD card")]);
    c.value(fixed!(foil_icon_aim), c"Touch calibration", c"".as_ptr(), go(S_TOUCH), true);

    let head = c.below(SAID).row(fixed!(foil_icon_info), c"Version", None);
    let r = Obj(lv_obj_get_parent(head.0));
    let mut runs = Text::<48>::new().add(CStr::from_ptr(s.version).to_bytes());
    if *s.newer != 0 {
        runs = runs.add(b" > ").add(CStr::from_ptr(s.newer).to_bytes());
    }
    head.own_text(runs.as_ptr(), plain(), t.quiet).align(LV_ALIGN_LEFT_MID, 72 + ui_text_width(word(c"Version").as_ptr(), bold(20)), 0);
    r.line(s.about, plain(), t.quiet, 62, row - 6, long);
    let ask = |n: i32, name| Pick::new(if s.power == n { c"Press again" } else { name }, false, act(A_POWER, n));
    c.choice(fixed!(foil_icon_power), c"Power", &[ask(1, c"Restart"), ask(2, c"Power off")]);
    if s.progress >= 0 {
        head.own_text(Text::<8>::new().num(s.progress, 1).add(b"%").as_ptr(), bold(20), t.ink).align(LV_ALIGN_RIGHT_MID, -22, 0);
        r.plate(62, row + SAID - 14, long, 6, t.line, PILL).plate(0, 0, (long * s.progress / 100).max(6), 6, accent(), PILL);
        return;
    }
    let keys = head.row(0);
    if ui_news_any() {
        parts::round(keys, fixed!(foil_icon_info), Some(act(A_NEWS, 0)));
    }
    if s.key.is_null() {
        parts::busy_pill(keys, c"Checking");
    } else {
        parts::pill(keys, None, CStr::from_ptr(s.key), if *s.newer != 0 { Look::Main } else { Look::Raised }, Action(s.action));
    }
    keys.align(LV_ALIGN_RIGHT_MID, -14, 0);
}
