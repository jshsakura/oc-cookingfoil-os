//! The settings: all of them on one page, in cards of what belongs together.

use core::ffi::{c_char, c_void, CStr};
use core::sync::atomic::{AtomicU8, Ordering::Relaxed};

use crate::c::*;
use crate::frame::{is_tall, page_stage, EDGE, TOP};
use crate::lv::*;
use crate::text::Text;

pub const GAP: i32 = 12;

/// One card with rows in it, a hair between two.
pub struct Card {
    on: Obj,
    wide: i32,
    rows: i32,
    row: i32,
}
impl Card {
    pub fn new(on: Obj, x: i32, y: i32, wide: i32, rows: i32, row: i32) -> Card {
        Card { on: on.plate(x, y, wide, rows * row, theme().card, CARD), wide, rows: 0, row }
    }
    fn row(&mut self, icon: Fixed, name: &CStr, action: Option<Action>) -> Obj {
        let t = theme();
        let y = self.rows * self.row;
        let r = self.on.plate(0, y, self.wide, self.row, t.card, CARD);
        if let Some(a) = action {
            r.press(t.line, a);
        }
        if self.rows > 0 {
            self.on.plate(62, y, self.wide - 80, 1, t.line, 0);
        }
        self.rows += 1;
        r.icon_duo_small(icon, 26, 34, 0);
        r.text(name, bold(20), t.ink).align(LV_ALIGN_LEFT_MID, 62, 0);
        r
    }
    /// What it is now, and an arrow where another page opens.
    pub fn value(&mut self, icon: Fixed, name: &CStr, value: *const c_char, action: Action, opens: bool) {
        // ui_word() only reads a C string, which `value` is, and what it gives back stays.
        self.shown(icon, name, unsafe { ui_word(value) }, action, opens)
    }
    /// The same with a value that is shown as it is.
    fn shown(&mut self, icon: Fixed, name: &CStr, value: *const c_char, action: Action, opens: bool) {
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
}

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
}
impl Column {
    fn group(&mut self, name: &CStr, rows: i32) -> Card {
        self.on.text(name, bold(18), theme().quiet).pos(self.x + 10, self.y + 10);
        let c = Card::new(self.on, self.x, self.y + NAME, self.wide, rows, ROW);
        self.y += NAME + rows * ROW + GAP;
        c
    }
}
/// So many minutes, or what it says instead of none.
fn minutes(n: i32, none: &'static CStr) -> Text<48> {
    if n == 0 { Text::new().add(word(none).to_bytes()) } else { Text::new().form(word(c"After %d min"), Text::<8>::new().num(n, 1).bytes()) }
}

/// # Safety
/// `s` and its words live while this is drawn; `blue` may be null.
#[no_mangle]
unsafe extern "C" fn ui_tab_settings(s: *const ui_set_t) {
    let s = &*s;
    page_stage();
    let page = stage();
    let has_blue = !s.blue.is_null();
    // Two columns that are pushed up and down together, or one after the other on a glass that stands.
    let on = Obj::root().plate(0, 0, page.page_w, page.page_h, theme().paper, 0).flag(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_scroll_dir(on.0, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(on.0, LV_SCROLLBAR_MODE_OFF);
    let tall = is_tall();
    let all = page.page_w - 2 * EDGE;
    let wide = if tall { all } else { (all - GAP) / 2 };
    let mut col = Column { on, x: EDGE, y: TOP - 8, wide };

    let mut c = col.group(c"Display", 4);
    c.slider(fixed!(foil_icon_sun), c"Brightness", s.light, s.light_by_itself, false);
    c.switch(1, fixed!(foil_icon_light), c"Auto brightness", s.light_by_itself, act(A_BRIGHT, 2));
    let r = c.row(fixed!(foil_icon_paint), c"Theme", None);
    for (i, (&paper, &mark)) in (0..).zip(s.paper.iter().zip(&s.mark)) {
        const SIDE: i32 = 28;
        let is_on = i == s.theme;
        let k = r.plate(wide - 20 - (8 - i) * (SIDE + 6) + 6, (ROW - SIDE) / 2, SIDE, SIDE, paper, PILL).outline(if is_on { accent() } else { theme().line }, if is_on { 3 } else { 2 });
        k.plate(0, 0, 10, 10, mark, PILL).center();
        lv_obj_set_ext_click_area(k.0, 4);
        k.press(paper, act(A_THEME, i + 1));
    }
    let r = c.row(fixed!(foil_icon_again), c"Rotation", None);
    for (i, name) in (0..).zip([c"0°", c"90°", c"180°", c"270°"]) {
        const KEY: (i32, i32, i32) = (58, 34, 4); // wide, high, and the gap to the next
        let is_on = i == s.turned;
        let k = r.plate(wide - 20 - (4 - i) * (KEY.0 + KEY.2) + KEY.2, (ROW - KEY.1) / 2, KEY.0, KEY.1, if is_on { accent() } else { theme().line }, PILL);
        k.own_text(name.as_ptr(), bold(18), if is_on { INK } else { theme().ink }).center();
        lv_obj_set_ext_click_area(k.0, 2);
        if !is_on {
            k.press(theme().paper, act(A_TURN, i + 1));
        }
    }

    let mut c = col.group(c"When nobody uses it", 3);
    c.value(fixed!(foil_icon_clock), c"Clock screen", crate::locks::name().as_ptr(), act(A_REST, 0), true);
    c.shown(fixed!(foil_icon_watch), c"Clock comes on", minutes(foil_settings.dark, c"Never").as_ptr(), act(A_REST, 1), false);
    c.shown(fixed!(foil_icon_moon), c"Screen off", minutes(foil_settings.off, c"Stays on").as_ptr(), act(A_REST, 2), false);

    let mut c = col.group(c"Sound", 2);
    c.slider(fixed!(foil_icon_sound), c"Volume", s.volume, false, true);
    c.value(fixed!(foil_icon_media), c"Sound effects", s.sounds, act(A_EFFECTS, 1), false);

    if !tall {
        (col.x, col.y) = (EDGE + wide + GAP, TOP - 8);
    }
    let mut c = col.group(c"Connections", if has_blue { 3 } else { 2 });
    if foil_wifi_state() == FOIL_WIFI_UP {
        c.shown(fixed!(foil_icon_net), c"Wi-Fi", s.wifi, go(S_WIFI), true); // the network's own name
    } else {
        c.value(fixed!(foil_icon_net), c"Wi-Fi", s.wifi, go(S_WIFI), true);
    }
    if has_blue {
        c.value(fixed!(foil_icon_blue), c"Bluetooth", s.blue, go(S_BLUE), true);
    }
    c.value(fixed!(foil_icon_link), c"Hub", s.hub, go(S_HUB), true);

    let mut c = col.group(c"Time and place", 4);
    c.value(fixed!(foil_icon_cal), c"Date and time", if foil_settings.ahead != 0 { c"By hand" } else if moment().set { c"Auto" } else { c"Not set yet" }.as_ptr(), act(A_CLOCK, 0), true);
    c.value(fixed!(foil_icon_clock), c"Hours", if foil_settings.ampm { c"AM and PM" } else { c"24 hours" }.as_ptr(), act(A_MARK, 0), false);
    c.value(fixed!(foil_icon_sky), c"Weather for", crate::sky::place().as_ptr(), act(A_REST, 3), true);
    c.value(fixed!(foil_icon_globe), c"Language", s.language, act(A_LANG, 0), false);

    let mut c = col.group(c"Device", 4);
    c.value(fixed!(foil_icon_box), c"Storage", s.room, go(S_STORAGE), true);
    c.value(fixed!(foil_icon_power), c"Battery icon", s.charge, act(A_CHARGE, 0), false);
    c.value(fixed!(foil_icon_aim), c"Touch calibration", c"".as_ptr(), go(S_TOUCH), true);
    let newer = Text::<48>::new().form(word(c"New: %s"), CStr::from_ptr(s.newer).to_bytes());
    c.value(fixed!(foil_icon_info), c"Version", if *s.newer != 0 { newer.as_ptr() } else { s.version }, go(S_VERSION), true);
    // Room under the last card.
    on.plate(0, col.y.max(page.page_h), 10, 6, theme().paper, 0);
}
