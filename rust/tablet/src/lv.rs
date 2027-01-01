//! LVGL objects and the parts of core/ui_kit.c, as thin as they can be.
//!
//! Every `unsafe` here rests on the same two facts: the C side calls this crate only on the thread
//! that runs LVGL, and an `Obj` is used only while the screen it was made on stands.

use core::cell::Cell;
use core::ffi::{c_char, c_void, CStr};

use crate::c;
use c::LV_ALIGN_LEFT_MID;

/// What marks the thing in focus, in the tone of the theme, and the same held down. Ink is always readable on it.
pub fn accent() -> u32 {
    unsafe { c::ui_accent }
}
pub fn accent_down() -> u32 {
    unsafe { c::ui_accent_down }
}
/// Stars and the sun, which are this colour in every theme.
pub const GOLD: u32 = 0xffc23d;
pub const INK: u32 = 0x16161a;
pub const ALERT: u32 = 0xd9534f;
pub const WHITE: u32 = 0xffffff;
pub const PILL: i32 = 1000;
/// The corner of a key.
pub const KEY_ROUND: i32 = 14;
/// The corner of a card.
pub const CARD: i32 = 18;
pub const SCALE_ONE: u32 = 256;
/// The stage that makes P() in core/ui_kit.h change nothing.
pub const BASE: i32 = 466;

/// Something kept between calls. There is one thread, so a cell is enough.
pub struct Kept<T>(Cell<T>);
unsafe impl<T> Sync for Kept<T> {}
impl<T: Copy> Kept<T> {
    pub const fn new(v: T) -> Self {
        Kept(Cell::new(v))
    }
    pub fn get(&self) -> T {
        self.0.get()
    }
    pub fn set(&self, v: T) {
        self.0.set(v)
    }
    pub fn replace(&self, v: T) -> T {
        self.0.replace(v)
    }
    /// Where it is kept, for C to fill what is too large to carry about.
    pub fn at(&self) -> *mut T {
        self.0.as_ptr()
    }
}

/// The same for a table that is large and not needed quickly: it lives in the outer memory from its first use on. The
/// inner one is small, and the tablet does not even start when too much of it is set aside.
pub struct Afar<T>(Cell<*mut T>);
unsafe impl<T> Sync for Afar<T> {}
impl<T: Copy> Afar<T> {
    pub const fn new() -> Self {
        Afar(Cell::new(core::ptr::null_mut()))
    }
    /// `first` is what it holds to begin with.
    pub fn at(&self, first: T) -> Option<*mut T> {
        if self.0.get().is_null() {
            let to: *mut T = unsafe { crate::c::foil_big_alloc(core::mem::size_of::<T>()) }.cast();
            if to.is_null() {
                return None;
            }
            unsafe { to.write(first) };
            self.0.set(to);
        }
        Some(self.0.get())
    }
}

/// A picture or an app of the C side: only its address is used.
#[derive(Clone, Copy)]
pub struct Fixed(pub *const c_void);
unsafe impl Sync for Fixed {}
macro_rules! fixed {
    ($name:ident) => {
        $crate::lv::Fixed(&raw const $crate::c::$name)
    };
}
pub(crate) use fixed;

/// What a press asks for (core/ui_kit.h).
#[derive(Clone, Copy)]
#[repr(transparent)]
pub struct Action(pub *mut c_void);
pub const fn act(what: u32, n: i32) -> Action {
    Action((what as i32 + n * 256) as isize as *mut c_void)
}
pub const fn go(to: c::screen_t) -> Action {
    act(c::A_GO, to as i32)
}

/// Where the next screen is drawn. A copy: the C side changes its own at any call.
pub fn stage() -> c::ui_t {
    unsafe { (&raw const c::ui).read() }
}
pub fn set_stage(s: c::ui_t) {
    unsafe { (&raw mut c::ui).write(s) }
}
pub fn theme() -> &'static c::theme_t {
    unsafe { &*stage().T }
}
pub fn screen_size() -> (i32, i32) {
    unsafe { (c::lv_display_get_horizontal_resolution(core::ptr::null()), c::lv_display_get_vertical_resolution(core::ptr::null())) }
}
/// The words in the language the device is set to.
pub fn word(en: &'static CStr) -> &'static CStr {
    unsafe { CStr::from_ptr(c::ui_word(en.as_ptr())) }
}
pub fn bold(size: i32) -> *const c_void {
    unsafe { c::ui_font(size) }
}
pub fn plain() -> *const c_void {
    &raw const c::foil_text_20
}
pub fn shade(color: u32, keep: i32) -> u32 {
    unsafe { c::ui_shade(color, keep) }
}
/// So many parts in a hundred of `over` on `color`.
pub fn mix(color: u32, over: u32, part: u32) -> u32 {
    [16, 8, 0].iter().fold(0, |all, at| {
        let of = |c: u32| c >> at & 255;
        all | ((of(color) * (100 - part) + of(over) * part) / 100) << at
    })
}
pub fn moment() -> c::ui_moment_t {
    let mut m = c::ui_moment_t { set: false, month: 0, day: 0, weekday: 0, hour: 0, minute: 0 };
    unsafe { c::ui_moment(&mut m) };
    m
}
/// Another page of the same screen: it opens as another screen would.
pub fn turn() {
    unsafe { c::ui_turn() }
}
pub fn again() {
    unsafe { c::ui_again() }
}

fn color(rgb: u32) -> c::lv_color_t {
    c::lv_color_t { red: (rgb >> 16) as u8, green: (rgb >> 8) as u8, blue: rgb as u8 }
}

#[derive(Clone, Copy, PartialEq)]
pub struct Obj(pub *mut c_void);

impl Obj {
    pub const NONE: Obj = Obj(core::ptr::null_mut());
    pub fn is_none(self) -> bool {
        self.0.is_null()
    }
    pub fn root() -> Obj {
        Obj(stage().root)
    }

    pub fn plate(self, x: i32, y: i32, w: i32, h: i32, rgb: u32, radius: i32) -> Obj {
        Obj(unsafe { c::ui_box(self.0, x, y, w, h, rgb, radius) })
    }
    /// A box as large as what is put in it, side by side.
    pub fn row(self, gap: i32) -> Obj {
        Obj(unsafe { c::ui_group(self.0, gap) })
    }
    pub fn text(self, words: &CStr, font: *const c_void, rgb: u32) -> Obj {
        self.text_at(words.as_ptr(), font, rgb)
    }
    pub fn text_at(self, words: *const c_char, font: *const c_void, rgb: u32) -> Obj {
        Obj(unsafe { c::ui_text(self.0, words, font, rgb) })
    }
    /// One line that ends in dots where the room ends.
    pub fn line(self, words: *const c_char, font: *const c_void, rgb: u32, x: i32, y: i32, width: i32) -> Obj {
        let l = self.text_at(words, font, rgb);
        unsafe {
            c::lv_label_set_long_mode(l.0, c::LV_LABEL_LONG_MODE_DOTS);
            c::lv_obj_set_size(l.0, width, c::lv_font_get_line_height(font));
        }
        l.pos(x, y)
    }
    /// text() and line() for a person's or a stranger's words (a name, a title): never looked up in the dictionary.
    pub fn own_text(self, words: *const c_char, font: *const c_void, rgb: u32) -> Obj {
        let l = self.text(c"", font, rgb);
        l.words(words);
        l
    }
    pub fn own_line(self, words: *const c_char, font: *const c_void, rgb: u32, x: i32, y: i32, width: i32) -> Obj {
        let l = self.line(c"".as_ptr(), font, rgb, x, y, width);
        l.words(words);
        l
    }
    pub fn icon(self, image: Fixed, rgb: u32) -> Obj {
        Obj(unsafe { c::ui_icon(self.0, image.0, rgb) })
    }
    pub fn icon_duo(self, image: Fixed) -> Obj {
        Obj(unsafe { c::ui_icon_duo(self.0, image.0) })
    }
    /// The same in two tones, `tall` high.
    pub fn icon_duo_small(self, image: Fixed, tall: i32, middle_x: i32, y: i32) -> Obj {
        let i = self.icon_duo(image);
        let w = unsafe { c::lv_image_get_src_width(i.0) };
        let scale = SCALE_ONE * tall as u32 / w as u32;
        // The butter half is a picture of its own on the ink one, and is not scaled with it.
        let spot = unsafe { c::lv_obj_get_child(i.0, 0) };
        if !spot.is_null() {
            Obj(spot).shrink(scale);
        }
        i.shrink(scale).align(LV_ALIGN_LEFT_MID, middle_x - w / 2, y)
    }
    /// Other colours for a picture in two tones: it stands on butter.
    pub fn tint(self, ink: u32, spot: u32) {
        unsafe {
            c::lv_obj_set_style_image_recolor(self.0, color(ink), 0);
            let on = c::lv_obj_get_child(self.0, 0);
            if !on.is_null() {
                c::lv_obj_set_style_image_recolor(on, color(spot), 0);
            }
        }
    }
    /// The pictures come in several sizes; in a row of them they are drawn no larger than the smallest.
    pub fn icon_small(self, image: Fixed, rgb: u32, middle_x: i32, y: i32) -> Obj {
        const TALL: i32 = 24;
        let i = self.icon(image, rgb);
        let (w, h) = unsafe { (c::lv_image_get_src_width(i.0), c::lv_image_get_src_height(i.0)) };
        let large = w.max(h);
        if large > TALL {
            i.shrink(SCALE_ONE * TALL as u32 / large as u32);
        }
        i.align(LV_ALIGN_LEFT_MID, middle_x - w / 2, y)
    }
    /// A picture in its own colours.
    pub fn picture(self, image: Fixed) -> Obj {
        Obj(unsafe { c::ui_picture(self.0, image.0) })
    }
    /// A small tile with a two-tone picture in it.
    pub fn badge(self, image: Fixed, size: i32) -> Obj {
        let b = self.plate(0, 0, size, size, theme().paper, size * 3 / 10);
        b.icon_duo(image).center();
        b
    }

    pub fn align(self, to: c::lv_align_t, x: i32, y: i32) -> Obj {
        unsafe { c::lv_obj_align(self.0, to, x, y) };
        self
    }
    pub fn center(self) -> Obj {
        unsafe { c::lv_obj_center(self.0) };
        self
    }
    pub fn pos(self, x: i32, y: i32) -> Obj {
        unsafe { c::lv_obj_set_pos(self.0, x, y) };
        self
    }
    /// Smaller than it is: each size is worked out once. What grows or turns has to be scaled.
    pub fn shrink(self, scale: u32) -> Obj {
        unsafe { c::ui_shrink(self.0, scale) };
        self
    }
    pub fn scale(self, scale: u32) -> Obj {
        unsafe { c::lv_image_set_scale(self.0, scale) };
        self
    }
    pub fn ground(self, rgb: u32) -> Obj {
        unsafe { c::lv_obj_set_style_bg_color(self.0, color(rgb), 0) };
        self
    }
    pub fn opacity(self, opa: u8) -> Obj {
        unsafe { c::lv_obj_set_style_bg_opa(self.0, opa, 0) };
        self
    }
    pub fn ink(self, rgb: u32) -> Obj {
        unsafe { c::lv_obj_set_style_text_color(self.0, color(rgb), 0) };
        self
    }
    pub fn outline(self, rgb: u32, width: i32) -> Obj {
        unsafe {
            c::lv_obj_set_style_border_color(self.0, color(rgb), 0);
            c::lv_obj_set_style_border_width(self.0, width, 0);
            c::lv_obj_set_style_border_post(self.0, true, 0);
        }
        self
    }
    pub fn words(self, words: *const c_char) {
        unsafe { c::lv_label_set_text(self.0, words) }
    }
    /// Too small to give way under a finger as large keys do: it only changes its colour.
    pub fn steady(self) -> Obj {
        unsafe { c::ui_steady(self.0) };
        self
    }
    pub fn press(self, down: u32, action: Action) -> Obj {
        unsafe { c::ui_press(self.0, down, action.0) };
        self
    }
    pub fn flag(self, flag: c::lv_obj_flag_t) -> Obj {
        unsafe { c::lv_obj_add_flag(self.0, flag) };
        self
    }
    pub fn unflag(self, flag: c::lv_obj_flag_t) -> Obj {
        unsafe { c::lv_obj_remove_flag(self.0, flag) };
        self
    }
    pub fn on(self, event: c::lv_event_code_t, call: unsafe extern "C" fn(*mut c_void), data: usize) -> Obj {
        unsafe { c::lv_obj_add_event_cb(self.0, Some(call), event, data as *mut c_void) };
        self
    }
}

/// A picture of its own in `b`, to be drawn on. It goes when its object does.
pub fn sheet(b: Obj, w: i32, h: i32) -> Option<(Obj, &'static mut [u16])> {
    if w < 1 || h < 1 {
        return None;
    }
    let mut px = core::ptr::null_mut();
    let o = unsafe { c::ui_sheet(b.0, w, h, &mut px) };
    // Whoever keeps the pixels longer than the object does so at their peril: toys.rs forgets them in time.
    (!px.is_null()).then(|| (Obj(o).unflag(c::LV_OBJ_FLAG_CLICKABLE), unsafe { core::slice::from_raw_parts_mut(px, (w * h) as usize) }))
}
impl Obj {
    /// Room for something of a fixed size in the middle of a larger widget.
    pub fn inner(self, w: i32, h: i32) -> Obj {
        self.plate(0, 0, w, h, 0, 0).opacity(0).center()
    }
}
