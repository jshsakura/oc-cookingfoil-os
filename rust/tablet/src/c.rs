use core::ffi::c_void;
/* Only ever pointed at. */
pub type lv_obj_t = c_void; pub type lv_event_t = c_void; pub type lv_font_t = c_void; pub type lv_indev_t = c_void;
pub type lv_display_t = c_void; pub type lv_image_dsc_t = c_void; pub type ui_app_t = c_void; pub type lv_event_dsc_t = c_void;

pub const FOIL_ART_SIDE: u32 = 144;
pub const FOIL_ROWS_MAX: u32 = 1024;
pub const UI_HEAD_BACK: u32 = 52;
pub const LV_RESULT_INVALID: lv_result_t = 0;
pub const LV_RESULT_OK: lv_result_t = 1;
pub type lv_result_t = core::ffi::c_uint;
pub type lv_opa_t = u8;
pub type lv_style_prop_t = u8;
pub type lv_anim_enable_t = bool;
#[repr(C)]
#[derive(Debug, Copy, Clone)]
pub struct lv_point_t {
    pub x: i32,
    pub y: i32,
}
#[repr(C)]
#[derive(Debug, Copy, Clone)]
pub struct lv_area_t {
    pub x1: i32,
    pub y1: i32,
    pub x2: i32,
    pub y2: i32,
}
pub const LV_ALIGN_DEFAULT: lv_align_t = 0;
pub const LV_ALIGN_TOP_LEFT: lv_align_t = 1;
pub const LV_ALIGN_TOP_MID: lv_align_t = 2;
pub const LV_ALIGN_TOP_RIGHT: lv_align_t = 3;
pub const LV_ALIGN_BOTTOM_LEFT: lv_align_t = 4;
pub const LV_ALIGN_BOTTOM_MID: lv_align_t = 5;
pub const LV_ALIGN_BOTTOM_RIGHT: lv_align_t = 6;
pub const LV_ALIGN_LEFT_MID: lv_align_t = 7;
pub const LV_ALIGN_RIGHT_MID: lv_align_t = 8;
pub const LV_ALIGN_CENTER: lv_align_t = 9;
pub const LV_ALIGN_OUT_TOP_LEFT: lv_align_t = 10;
pub const LV_ALIGN_OUT_TOP_MID: lv_align_t = 11;
pub const LV_ALIGN_OUT_TOP_RIGHT: lv_align_t = 12;
pub const LV_ALIGN_OUT_BOTTOM_LEFT: lv_align_t = 13;
pub const LV_ALIGN_OUT_BOTTOM_MID: lv_align_t = 14;
pub const LV_ALIGN_OUT_BOTTOM_RIGHT: lv_align_t = 15;
pub const LV_ALIGN_OUT_LEFT_TOP: lv_align_t = 16;
pub const LV_ALIGN_OUT_LEFT_MID: lv_align_t = 17;
pub const LV_ALIGN_OUT_LEFT_BOTTOM: lv_align_t = 18;
pub const LV_ALIGN_OUT_RIGHT_TOP: lv_align_t = 19;
pub const LV_ALIGN_OUT_RIGHT_MID: lv_align_t = 20;
pub const LV_ALIGN_OUT_RIGHT_BOTTOM: lv_align_t = 21;
pub type lv_align_t = core::ffi::c_uint;
pub const LV_DIR_NONE: lv_dir_t = 0;
pub const LV_DIR_LEFT: lv_dir_t = 1;
pub const LV_DIR_RIGHT: lv_dir_t = 2;
pub const LV_DIR_TOP: lv_dir_t = 4;
pub const LV_DIR_BOTTOM: lv_dir_t = 8;
pub const LV_DIR_HOR: lv_dir_t = 3;
pub const LV_DIR_VER: lv_dir_t = 12;
pub const LV_DIR_ALL: lv_dir_t = 15;
pub type lv_dir_t = core::ffi::c_uint;
#[repr(C)]
#[derive(Debug, Copy, Clone)]
pub struct lv_color_t {
    pub blue: u8,
    pub green: u8,
    pub red: u8,
}
pub const LV_TEXT_ALIGN_AUTO: lv_text_align_t = 0;
pub const LV_TEXT_ALIGN_LEFT: lv_text_align_t = 1;
pub const LV_TEXT_ALIGN_CENTER: lv_text_align_t = 2;
pub const LV_TEXT_ALIGN_RIGHT: lv_text_align_t = 3;
pub type lv_text_align_t = core::ffi::c_uint;
#[repr(C)]
#[derive(Copy, Clone)]
pub union lv_style_value_t {
    pub num: i32,
    pub ptr: *const core::ffi::c_void,
    pub color: lv_color_t,
}
pub const LV_STYLE_PROP_INV: _lv_style_id_t = 0;
pub const LV_STYLE_WIDTH: _lv_style_id_t = 1;
pub const LV_STYLE_HEIGHT: _lv_style_id_t = 2;
pub const LV_STYLE_LENGTH: _lv_style_id_t = 3;
pub const LV_STYLE_TRANSFORM_WIDTH: _lv_style_id_t = 4;
pub const LV_STYLE_TRANSFORM_HEIGHT: _lv_style_id_t = 5;
pub const LV_STYLE_MIN_WIDTH: _lv_style_id_t = 8;
pub const LV_STYLE_MAX_WIDTH: _lv_style_id_t = 9;
pub const LV_STYLE_MIN_HEIGHT: _lv_style_id_t = 10;
pub const LV_STYLE_MAX_HEIGHT: _lv_style_id_t = 11;
pub const LV_STYLE_TRANSLATE_X: _lv_style_id_t = 12;
pub const LV_STYLE_TRANSLATE_Y: _lv_style_id_t = 13;
pub const LV_STYLE_RADIAL_OFFSET: _lv_style_id_t = 14;
pub const LV_STYLE_X: _lv_style_id_t = 16;
pub const LV_STYLE_Y: _lv_style_id_t = 17;
pub const LV_STYLE_ALIGN: _lv_style_id_t = 18;
pub const LV_STYLE_PAD_TOP: _lv_style_id_t = 24;
pub const LV_STYLE_PAD_BOTTOM: _lv_style_id_t = 25;
pub const LV_STYLE_PAD_LEFT: _lv_style_id_t = 26;
pub const LV_STYLE_PAD_RIGHT: _lv_style_id_t = 27;
pub const LV_STYLE_PAD_RADIAL: _lv_style_id_t = 28;
pub const LV_STYLE_PAD_ROW: _lv_style_id_t = 29;
pub const LV_STYLE_PAD_COLUMN: _lv_style_id_t = 30;
pub const LV_STYLE_MARGIN_TOP: _lv_style_id_t = 32;
pub const LV_STYLE_MARGIN_BOTTOM: _lv_style_id_t = 33;
pub const LV_STYLE_MARGIN_LEFT: _lv_style_id_t = 34;
pub const LV_STYLE_MARGIN_RIGHT: _lv_style_id_t = 35;
pub const LV_STYLE_BG_GRAD: _lv_style_id_t = 40;
pub const LV_STYLE_BG_GRAD_DIR: _lv_style_id_t = 41;
pub const LV_STYLE_BG_MAIN_OPA: _lv_style_id_t = 42;
pub const LV_STYLE_BG_GRAD_OPA: _lv_style_id_t = 43;
pub const LV_STYLE_BG_GRAD_COLOR: _lv_style_id_t = 44;
pub const LV_STYLE_BG_MAIN_STOP: _lv_style_id_t = 45;
pub const LV_STYLE_BG_GRAD_STOP: _lv_style_id_t = 46;
pub const LV_STYLE_BG_IMAGE_SRC: _lv_style_id_t = 48;
pub const LV_STYLE_BG_IMAGE_OPA: _lv_style_id_t = 49;
pub const LV_STYLE_BG_IMAGE_RECOLOR_OPA: _lv_style_id_t = 50;
pub const LV_STYLE_BG_IMAGE_TILED: _lv_style_id_t = 51;
pub const LV_STYLE_BG_IMAGE_RECOLOR: _lv_style_id_t = 52;
pub const LV_STYLE_BORDER_WIDTH: _lv_style_id_t = 56;
pub const LV_STYLE_BORDER_COLOR: _lv_style_id_t = 57;
pub const LV_STYLE_BORDER_OPA: _lv_style_id_t = 58;
pub const LV_STYLE_BORDER_POST: _lv_style_id_t = 59;
pub const LV_STYLE_BORDER_SIDE: _lv_style_id_t = 60;
pub const LV_STYLE_OUTLINE_WIDTH: _lv_style_id_t = 64;
pub const LV_STYLE_OUTLINE_COLOR: _lv_style_id_t = 65;
pub const LV_STYLE_OUTLINE_OPA: _lv_style_id_t = 66;
pub const LV_STYLE_OUTLINE_PAD: _lv_style_id_t = 67;
pub const LV_STYLE_BG_OPA: _lv_style_id_t = 72;
pub const LV_STYLE_BG_COLOR: _lv_style_id_t = 73;
pub const LV_STYLE_SHADOW_WIDTH: _lv_style_id_t = 74;
pub const LV_STYLE_LINE_WIDTH: _lv_style_id_t = 75;
pub const LV_STYLE_ARC_WIDTH: _lv_style_id_t = 76;
pub const LV_STYLE_TEXT_FONT: _lv_style_id_t = 77;
pub const LV_STYLE_IMAGE_RECOLOR_OPA: _lv_style_id_t = 78;
pub const LV_STYLE_IMAGE_OPA: _lv_style_id_t = 80;
pub const LV_STYLE_SHADOW_OPA: _lv_style_id_t = 81;
pub const LV_STYLE_LINE_OPA: _lv_style_id_t = 82;
pub const LV_STYLE_ARC_OPA: _lv_style_id_t = 83;
pub const LV_STYLE_TEXT_OPA: _lv_style_id_t = 84;
pub const LV_STYLE_SHADOW_COLOR: _lv_style_id_t = 88;
pub const LV_STYLE_IMAGE_RECOLOR: _lv_style_id_t = 89;
pub const LV_STYLE_LINE_COLOR: _lv_style_id_t = 90;
pub const LV_STYLE_ARC_COLOR: _lv_style_id_t = 91;
pub const LV_STYLE_TEXT_COLOR: _lv_style_id_t = 92;
pub const LV_STYLE_ARC_IMAGE_SRC: _lv_style_id_t = 96;
pub const LV_STYLE_SHADOW_OFFSET_X: _lv_style_id_t = 97;
pub const LV_STYLE_SHADOW_OFFSET_Y: _lv_style_id_t = 98;
pub const LV_STYLE_SHADOW_SPREAD: _lv_style_id_t = 99;
pub const LV_STYLE_LINE_DASH_WIDTH: _lv_style_id_t = 100;
pub const LV_STYLE_TEXT_ALIGN: _lv_style_id_t = 101;
pub const LV_STYLE_TEXT_LETTER_SPACE: _lv_style_id_t = 102;
pub const LV_STYLE_TEXT_LINE_SPACE: _lv_style_id_t = 103;
pub const LV_STYLE_LINE_DASH_GAP: _lv_style_id_t = 104;
pub const LV_STYLE_LINE_ROUNDED: _lv_style_id_t = 105;
pub const LV_STYLE_IMAGE_COLORKEY: _lv_style_id_t = 106;
pub const LV_STYLE_TEXT_OUTLINE_STROKE_WIDTH: _lv_style_id_t = 107;
pub const LV_STYLE_TEXT_OUTLINE_STROKE_OPA: _lv_style_id_t = 108;
pub const LV_STYLE_TEXT_OUTLINE_STROKE_COLOR: _lv_style_id_t = 109;
pub const LV_STYLE_TEXT_DECOR: _lv_style_id_t = 110;
pub const LV_STYLE_ARC_ROUNDED: _lv_style_id_t = 111;
pub const LV_STYLE_OPA: _lv_style_id_t = 112;
pub const LV_STYLE_OPA_LAYERED: _lv_style_id_t = 113;
pub const LV_STYLE_COLOR_FILTER_DSC: _lv_style_id_t = 114;
pub const LV_STYLE_COLOR_FILTER_OPA: _lv_style_id_t = 115;
pub const LV_STYLE_ANIM: _lv_style_id_t = 116;
pub const LV_STYLE_ANIM_DURATION: _lv_style_id_t = 117;
pub const LV_STYLE_TRANSITION: _lv_style_id_t = 118;
pub const LV_STYLE_RADIUS: _lv_style_id_t = 120;
pub const LV_STYLE_BITMAP_MASK_SRC: _lv_style_id_t = 121;
pub const LV_STYLE_BLEND_MODE: _lv_style_id_t = 122;
pub const LV_STYLE_ROTARY_SENSITIVITY: _lv_style_id_t = 123;
pub const LV_STYLE_TRANSLATE_RADIAL: _lv_style_id_t = 124;
pub const LV_STYLE_CLIP_CORNER: _lv_style_id_t = 128;
pub const LV_STYLE_BASE_DIR: _lv_style_id_t = 129;
pub const LV_STYLE_RECOLOR: _lv_style_id_t = 130;
pub const LV_STYLE_RECOLOR_OPA: _lv_style_id_t = 131;
pub const LV_STYLE_LAYOUT: _lv_style_id_t = 132;
pub const LV_STYLE_BLUR_RADIUS: _lv_style_id_t = 136;
pub const LV_STYLE_BLUR_BACKDROP: _lv_style_id_t = 137;
pub const LV_STYLE_BLUR_QUALITY: _lv_style_id_t = 138;
pub const LV_STYLE_DROP_SHADOW_RADIUS: _lv_style_id_t = 144;
pub const LV_STYLE_DROP_SHADOW_OFFSET_X: _lv_style_id_t = 145;
pub const LV_STYLE_DROP_SHADOW_OFFSET_Y: _lv_style_id_t = 146;
pub const LV_STYLE_DROP_SHADOW_COLOR: _lv_style_id_t = 147;
pub const LV_STYLE_DROP_SHADOW_OPA: _lv_style_id_t = 148;
pub const LV_STYLE_DROP_SHADOW_QUALITY: _lv_style_id_t = 149;
pub const LV_STYLE_TRANSFORM_SCALE_X: _lv_style_id_t = 152;
pub const LV_STYLE_TRANSFORM_SCALE_Y: _lv_style_id_t = 153;
pub const LV_STYLE_TRANSFORM_PIVOT_X: _lv_style_id_t = 154;
pub const LV_STYLE_TRANSFORM_PIVOT_Y: _lv_style_id_t = 155;
pub const LV_STYLE_TRANSFORM_ROTATION: _lv_style_id_t = 156;
pub const LV_STYLE_TRANSFORM_SKEW_X: _lv_style_id_t = 157;
pub const LV_STYLE_TRANSFORM_SKEW_Y: _lv_style_id_t = 158;
pub const LV_STYLE_FLEX_FLOW: _lv_style_id_t = 160;
pub const LV_STYLE_FLEX_MAIN_PLACE: _lv_style_id_t = 161;
pub const LV_STYLE_FLEX_CROSS_PLACE: _lv_style_id_t = 162;
pub const LV_STYLE_FLEX_TRACK_PLACE: _lv_style_id_t = 163;
pub const LV_STYLE_FLEX_GROW: _lv_style_id_t = 164;
pub const LV_STYLE_GRID_COLUMN_DSC_ARRAY: _lv_style_id_t = 165;
pub const LV_STYLE_GRID_ROW_DSC_ARRAY: _lv_style_id_t = 166;
pub const LV_STYLE_GRID_COLUMN_ALIGN: _lv_style_id_t = 168;
pub const LV_STYLE_GRID_ROW_ALIGN: _lv_style_id_t = 169;
pub const LV_STYLE_GRID_CELL_COLUMN_POS: _lv_style_id_t = 170;
pub const LV_STYLE_GRID_CELL_COLUMN_SPAN: _lv_style_id_t = 171;
pub const LV_STYLE_GRID_CELL_X_ALIGN: _lv_style_id_t = 172;
pub const LV_STYLE_GRID_CELL_ROW_POS: _lv_style_id_t = 173;
pub const LV_STYLE_GRID_CELL_ROW_SPAN: _lv_style_id_t = 174;
pub const LV_STYLE_GRID_CELL_Y_ALIGN: _lv_style_id_t = 175;
pub const LV_STYLE_LAST_BUILT_IN_PROP: _lv_style_id_t = 176;
pub const LV_STYLE_NUM_BUILT_IN_PROPS: _lv_style_id_t = 177;
pub const LV_STYLE_PROP_ANY: _lv_style_id_t = 255;
pub const LV_STYLE_PROP_CONST: _lv_style_id_t = 255;
pub type _lv_style_id_t = core::ffi::c_uint;
pub type lv_event_cb_t = ::core::option::Option<unsafe extern "C" fn(e: *mut lv_event_t)>;
pub const LV_EVENT_ALL: lv_event_code_t = 0;
pub const LV_EVENT_PRESSED: lv_event_code_t = 1;
pub const LV_EVENT_PRESSING: lv_event_code_t = 2;
pub const LV_EVENT_PRESS_LOST: lv_event_code_t = 3;
pub const LV_EVENT_SHORT_CLICKED: lv_event_code_t = 4;
pub const LV_EVENT_SINGLE_CLICKED: lv_event_code_t = 5;
pub const LV_EVENT_DOUBLE_CLICKED: lv_event_code_t = 6;
pub const LV_EVENT_TRIPLE_CLICKED: lv_event_code_t = 7;
pub const LV_EVENT_LONG_PRESSED: lv_event_code_t = 8;
pub const LV_EVENT_LONG_PRESSED_REPEAT: lv_event_code_t = 9;
pub const LV_EVENT_CLICKED: lv_event_code_t = 10;
pub const LV_EVENT_RELEASED: lv_event_code_t = 11;
pub const LV_EVENT_SCROLL_BEGIN: lv_event_code_t = 12;
pub const LV_EVENT_SCROLL_THROW_BEGIN: lv_event_code_t = 13;
pub const LV_EVENT_SCROLL_END: lv_event_code_t = 14;
pub const LV_EVENT_SCROLL: lv_event_code_t = 15;
pub const LV_EVENT_GESTURE: lv_event_code_t = 16;
pub const LV_EVENT_KEY: lv_event_code_t = 17;
pub const LV_EVENT_ROTARY: lv_event_code_t = 18;
pub const LV_EVENT_FOCUSED: lv_event_code_t = 19;
pub const LV_EVENT_DEFOCUSED: lv_event_code_t = 20;
pub const LV_EVENT_LEAVE: lv_event_code_t = 21;
pub const LV_EVENT_HIT_TEST: lv_event_code_t = 22;
pub const LV_EVENT_INDEV_RESET: lv_event_code_t = 23;
pub const LV_EVENT_HOVER_OVER: lv_event_code_t = 24;
pub const LV_EVENT_HOVER_LEAVE: lv_event_code_t = 25;
pub const LV_EVENT_COVER_CHECK: lv_event_code_t = 26;
pub const LV_EVENT_REFR_EXT_DRAW_SIZE: lv_event_code_t = 27;
pub const LV_EVENT_DRAW_MAIN_BEGIN: lv_event_code_t = 28;
pub const LV_EVENT_DRAW_MAIN: lv_event_code_t = 29;
pub const LV_EVENT_DRAW_MAIN_END: lv_event_code_t = 30;
pub const LV_EVENT_DRAW_POST_BEGIN: lv_event_code_t = 31;
pub const LV_EVENT_DRAW_POST: lv_event_code_t = 32;
pub const LV_EVENT_DRAW_POST_END: lv_event_code_t = 33;
pub const LV_EVENT_DRAW_TASK_ADDED: lv_event_code_t = 34;
pub const LV_EVENT_VALUE_CHANGED: lv_event_code_t = 35;
pub const LV_EVENT_INSERT: lv_event_code_t = 36;
pub const LV_EVENT_REFRESH: lv_event_code_t = 37;
pub const LV_EVENT_READY: lv_event_code_t = 38;
pub const LV_EVENT_CANCEL: lv_event_code_t = 39;
pub const LV_EVENT_STATE_CHANGED: lv_event_code_t = 40;
pub const LV_EVENT_CREATE: lv_event_code_t = 41;
pub const LV_EVENT_DELETE: lv_event_code_t = 42;
pub const LV_EVENT_CHILD_CHANGED: lv_event_code_t = 43;
pub const LV_EVENT_CHILD_CREATED: lv_event_code_t = 44;
pub const LV_EVENT_CHILD_DELETED: lv_event_code_t = 45;
pub const LV_EVENT_SCREEN_UNLOAD_START: lv_event_code_t = 46;
pub const LV_EVENT_SCREEN_LOAD_START: lv_event_code_t = 47;
pub const LV_EVENT_SCREEN_LOADED: lv_event_code_t = 48;
pub const LV_EVENT_SCREEN_UNLOADED: lv_event_code_t = 49;
pub const LV_EVENT_SIZE_CHANGED: lv_event_code_t = 50;
pub const LV_EVENT_STYLE_CHANGED: lv_event_code_t = 51;
pub const LV_EVENT_LAYOUT_CHANGED: lv_event_code_t = 52;
pub const LV_EVENT_GET_SELF_SIZE: lv_event_code_t = 53;
pub const LV_EVENT_INVALIDATE_AREA: lv_event_code_t = 54;
pub const LV_EVENT_RESOLUTION_CHANGED: lv_event_code_t = 55;
pub const LV_EVENT_COLOR_FORMAT_CHANGED: lv_event_code_t = 56;
pub const LV_EVENT_REFR_REQUEST: lv_event_code_t = 57;
pub const LV_EVENT_REFR_START: lv_event_code_t = 58;
pub const LV_EVENT_REFR_READY: lv_event_code_t = 59;
pub const LV_EVENT_RENDER_START: lv_event_code_t = 60;
pub const LV_EVENT_RENDER_READY: lv_event_code_t = 61;
pub const LV_EVENT_FLUSH_START: lv_event_code_t = 62;
pub const LV_EVENT_FLUSH_FINISH: lv_event_code_t = 63;
pub const LV_EVENT_FLUSH_WAIT_START: lv_event_code_t = 64;
pub const LV_EVENT_FLUSH_WAIT_FINISH: lv_event_code_t = 65;
pub const LV_EVENT_UPDATE_LAYOUT_COMPLETED: lv_event_code_t = 66;
pub const LV_EVENT_VSYNC: lv_event_code_t = 67;
pub const LV_EVENT_VSYNC_REQUEST: lv_event_code_t = 68;
pub const LV_EVENT_LAST: lv_event_code_t = 69;
pub const LV_EVENT_PREPROCESS: lv_event_code_t = 32768;
pub const LV_EVENT_MARKED_DELETING: lv_event_code_t = 65536;
pub type lv_event_code_t = core::ffi::c_uint;
pub const LV_SCROLLBAR_MODE_OFF: lv_scrollbar_mode_t = 0;
pub const LV_SCROLLBAR_MODE_ON: lv_scrollbar_mode_t = 1;
pub const LV_SCROLLBAR_MODE_ACTIVE: lv_scrollbar_mode_t = 2;
pub const LV_SCROLLBAR_MODE_AUTO: lv_scrollbar_mode_t = 3;
pub type lv_scrollbar_mode_t = core::ffi::c_uint;
pub const LV_SCROLL_SNAP_NONE: lv_scroll_snap_t = 0;
pub const LV_SCROLL_SNAP_START: lv_scroll_snap_t = 1;
pub const LV_SCROLL_SNAP_END: lv_scroll_snap_t = 2;
pub const LV_SCROLL_SNAP_CENTER: lv_scroll_snap_t = 3;
pub type lv_scroll_snap_t = core::ffi::c_uint;
pub const LV_PART_MAIN: lv_part_t = 0;
pub const LV_PART_SCROLLBAR: lv_part_t = 65536;
pub const LV_PART_INDICATOR: lv_part_t = 131072;
pub const LV_PART_KNOB: lv_part_t = 196608;
pub const LV_PART_SELECTED: lv_part_t = 262144;
pub const LV_PART_ITEMS: lv_part_t = 327680;
pub const LV_PART_CURSOR: lv_part_t = 393216;
pub const LV_PART_CUSTOM_FIRST: lv_part_t = 524288;
pub const LV_PART_ANY: lv_part_t = 983040;
pub type lv_part_t = core::ffi::c_uint;
pub type lv_style_selector_t = u32;
pub const LV_INDEV_STATE_RELEASED: lv_indev_state_t = 0;
pub const LV_INDEV_STATE_PRESSED: lv_indev_state_t = 1;
pub type lv_indev_state_t = core::ffi::c_uint;
pub const LV_OBJ_FLAG_HIDDEN: lv_obj_flag_t = 1;
pub const LV_OBJ_FLAG_CLICKABLE: lv_obj_flag_t = 2;
pub const LV_OBJ_FLAG_CLICK_FOCUSABLE: lv_obj_flag_t = 4;
pub const LV_OBJ_FLAG_CHECKABLE: lv_obj_flag_t = 8;
pub const LV_OBJ_FLAG_SCROLLABLE: lv_obj_flag_t = 16;
pub const LV_OBJ_FLAG_SCROLL_ELASTIC: lv_obj_flag_t = 32;
pub const LV_OBJ_FLAG_SCROLL_MOMENTUM: lv_obj_flag_t = 64;
pub const LV_OBJ_FLAG_SCROLL_ONE: lv_obj_flag_t = 128;
pub const LV_OBJ_FLAG_SCROLL_CHAIN_HOR: lv_obj_flag_t = 256;
pub const LV_OBJ_FLAG_SCROLL_CHAIN_VER: lv_obj_flag_t = 512;
pub const LV_OBJ_FLAG_SCROLL_CHAIN: lv_obj_flag_t = 768;
pub const LV_OBJ_FLAG_SCROLL_ON_FOCUS: lv_obj_flag_t = 1024;
pub const LV_OBJ_FLAG_SCROLL_WITH_ARROW: lv_obj_flag_t = 2048;
pub const LV_OBJ_FLAG_SNAPPABLE: lv_obj_flag_t = 4096;
pub const LV_OBJ_FLAG_PRESS_LOCK: lv_obj_flag_t = 8192;
pub const LV_OBJ_FLAG_EVENT_BUBBLE: lv_obj_flag_t = 16384;
pub const LV_OBJ_FLAG_GESTURE_BUBBLE: lv_obj_flag_t = 32768;
pub const LV_OBJ_FLAG_ADV_HITTEST: lv_obj_flag_t = 65536;
pub const LV_OBJ_FLAG_IGNORE_LAYOUT: lv_obj_flag_t = 131072;
pub const LV_OBJ_FLAG_FLOATING: lv_obj_flag_t = 262144;
pub const LV_OBJ_FLAG_SEND_DRAW_TASK_EVENTS: lv_obj_flag_t = 524288;
pub const LV_OBJ_FLAG_OVERFLOW_VISIBLE: lv_obj_flag_t = 1048576;
pub const LV_OBJ_FLAG_EVENT_TRICKLE: lv_obj_flag_t = 2097152;
pub const LV_OBJ_FLAG_STATE_TRICKLE: lv_obj_flag_t = 4194304;
pub const LV_OBJ_FLAG_LAYOUT_1: lv_obj_flag_t = 8388608;
pub const LV_OBJ_FLAG_LAYOUT_2: lv_obj_flag_t = 16777216;
pub const LV_OBJ_FLAG_FLEX_IN_NEW_TRACK: lv_obj_flag_t = 8388608;
pub const LV_OBJ_FLAG_WIDGET_1: lv_obj_flag_t = 33554432;
pub const LV_OBJ_FLAG_WIDGET_2: lv_obj_flag_t = 67108864;
pub const LV_OBJ_FLAG_USER_1: lv_obj_flag_t = 134217728;
pub const LV_OBJ_FLAG_USER_2: lv_obj_flag_t = 268435456;
pub const LV_OBJ_FLAG_USER_3: lv_obj_flag_t = 536870912;
pub const LV_OBJ_FLAG_USER_4: lv_obj_flag_t = 1073741824;
pub type lv_obj_flag_t = core::ffi::c_uint;
pub const LV_IMAGE_ALIGN_DEFAULT: lv_image_align_t = 0;
pub const LV_IMAGE_ALIGN_TOP_LEFT: lv_image_align_t = 1;
pub const LV_IMAGE_ALIGN_TOP_MID: lv_image_align_t = 2;
pub const LV_IMAGE_ALIGN_TOP_RIGHT: lv_image_align_t = 3;
pub const LV_IMAGE_ALIGN_BOTTOM_LEFT: lv_image_align_t = 4;
pub const LV_IMAGE_ALIGN_BOTTOM_MID: lv_image_align_t = 5;
pub const LV_IMAGE_ALIGN_BOTTOM_RIGHT: lv_image_align_t = 6;
pub const LV_IMAGE_ALIGN_LEFT_MID: lv_image_align_t = 7;
pub const LV_IMAGE_ALIGN_RIGHT_MID: lv_image_align_t = 8;
pub const LV_IMAGE_ALIGN_CENTER: lv_image_align_t = 9;
pub const _LV_IMAGE_ALIGN_AUTO_TRANSFORM: lv_image_align_t = 10;
pub const LV_IMAGE_ALIGN_STRETCH: lv_image_align_t = 11;
pub const LV_IMAGE_ALIGN_TILE: lv_image_align_t = 12;
pub const LV_IMAGE_ALIGN_CONTAIN: lv_image_align_t = 13;
pub const LV_IMAGE_ALIGN_COVER: lv_image_align_t = 14;
pub type lv_image_align_t = core::ffi::c_uint;
pub const LV_LABEL_LONG_MODE_WRAP: lv_label_long_mode_t = 0;
pub const LV_LABEL_LONG_MODE_DOTS: lv_label_long_mode_t = 1;
pub const LV_LABEL_LONG_MODE_SCROLL: lv_label_long_mode_t = 2;
pub const LV_LABEL_LONG_MODE_SCROLL_CIRCULAR: lv_label_long_mode_t = 3;
pub const LV_LABEL_LONG_MODE_CLIP: lv_label_long_mode_t = 4;
pub type lv_label_long_mode_t = core::ffi::c_uint;
pub const MONI_FACE: _bindgen_ty_1 = 0;
pub const MONI_EYES_OPEN: _bindgen_ty_1 = 1;
pub const MONI_EYES_HALF: _bindgen_ty_1 = 2;
pub const MONI_EYES_SHUT: _bindgen_ty_1 = 3;
pub const MONI_MOUTH_SHUT: _bindgen_ty_1 = 4;
pub const MONI_MOUTH_HALF: _bindgen_ty_1 = 5;
pub const MONI_MOUTH_OPEN: _bindgen_ty_1 = 6;
pub const MONI_PARTS: _bindgen_ty_1 = 7;
pub type _bindgen_ty_1 = core::ffi::c_uint;
#[repr(C)]
#[derive(Debug, Copy, Clone)]
pub struct foil_part_t {
    pub webp: *const u8,
    pub size: usize,
    pub x: i16,
    pub y: i16,
    pub w: i16,
    pub h: i16,
}
pub const BANNER_MONI: _bindgen_ty_2 = 0;
pub const BANNER_SHUT: _bindgen_ty_2 = 1;
pub const BANNER_TALK: _bindgen_ty_2 = 2;
pub const BANNER_GREET: _bindgen_ty_2 = 3;
pub const BANNER_LINE: _bindgen_ty_2 = 9;
pub const BANNER_PARTS: _bindgen_ty_2 = 16;
pub type _bindgen_ty_2 = core::ffi::c_uint;
pub const CHIME_TAP: foil_chime_t = 0;
pub const CHIME_OPEN: foil_chime_t = 1;
pub const CHIME_BACK: foil_chime_t = 2;
pub const CHIME_ON: foil_chime_t = 3;
pub const CHIME_OFF: foil_chime_t = 4;
pub const CHIME_KEY: foil_chime_t = 5;
pub const CHIME_ERASE: foil_chime_t = 6;
pub const CHIME_PAGE: foil_chime_t = 7;
pub const CHIME_LIFT: foil_chime_t = 8;
pub const CHIME_DROP: foil_chime_t = 9;
pub const CHIME_ADD: foil_chime_t = 10;
pub const CHIME_REMOVE: foil_chime_t = 11;
pub const CHIME_POKE: foil_chime_t = 12;
pub const CHIME_SEND: foil_chime_t = 13;
pub const CHIME_REPLY: foil_chime_t = 14;
pub const CHIME_FAIL: foil_chime_t = 15;
pub const CHIME_UNLOCK: foil_chime_t = 16;
pub const CHIME_DONE: foil_chime_t = 17;
pub const CHIME_PLUG: foil_chime_t = 18;
pub const CHIME_LEVEL: foil_chime_t = 19;
pub const CHIME_CALL: foil_chime_t = 20;
pub const CHIMES: foil_chime_t = 21;
pub type foil_chime_t = core::ffi::c_uint;
pub const FOIL_TONE_BELL: _bindgen_ty_3 = 0;
pub const FOIL_TONE_WOOD: _bindgen_ty_3 = 1;
pub const FOIL_TONE_WATER: _bindgen_ty_3 = 2;
pub const FOIL_TONE_GAME: _bindgen_ty_3 = 3;
pub const FOIL_TONE_BOX: _bindgen_ty_3 = 4;
pub const FOIL_TONES: _bindgen_ty_3 = 5;
pub type _bindgen_ty_3 = core::ffi::c_uint;
pub const FOIL_PAD_UP: _bindgen_ty_4 = 1;
pub const FOIL_PAD_DOWN: _bindgen_ty_4 = 2;
pub const FOIL_PAD_LEFT: _bindgen_ty_4 = 4;
pub const FOIL_PAD_RIGHT: _bindgen_ty_4 = 8;
pub const FOIL_PAD_A: _bindgen_ty_4 = 16;
pub const FOIL_PAD_B: _bindgen_ty_4 = 32;
pub const FOIL_PAD_START: _bindgen_ty_4 = 64;
pub const FOIL_PAD_SELECT: _bindgen_ty_4 = 128;
pub const FOIL_PAD_L: _bindgen_ty_4 = 256;
pub const FOIL_PAD_R: _bindgen_ty_4 = 512;
pub const FOIL_PAD_X: _bindgen_ty_4 = 1024;
pub const FOIL_PAD_Y: _bindgen_ty_4 = 2048;
pub type _bindgen_ty_4 = core::ffi::c_uint;
pub const FOIL_GB_PALETTES: _bindgen_ty_5 = 8;
pub type _bindgen_ty_5 = core::ffi::c_uint;
pub const FOIL_FEEDS: _bindgen_ty_6 = 8;
pub const FOIL_FEED_STORIES: _bindgen_ty_6 = 10;
pub type _bindgen_ty_6 = core::ffi::c_uint;
pub const FOIL_FEED_WAITING: foil_feed_state_t = 0;
pub const FOIL_FEED_READY: foil_feed_state_t = 1;
pub const FOIL_FEED_NOT_ONE: foil_feed_state_t = 2;
pub const FOIL_FEED_AWAY: foil_feed_state_t = 3;
pub type foil_feed_state_t = core::ffi::c_uint;
#[repr(C)]
#[derive(Debug, Copy, Clone)]
pub struct foil_feed_t {
    pub url: [core::ffi::c_char; 300usize],
    pub name: [core::ffi::c_char; 64usize],
    pub state: foil_feed_state_t,
}
#[repr(C)]
#[derive(Debug, Copy, Clone)]
pub struct foil_story_t {
    pub title: *const core::ffi::c_char,
    pub text: *const core::ffi::c_char,
    pub link: *const core::ffi::c_char,
    pub art: *const core::ffi::c_char,
    pub when: i64,
    pub feed: core::ffi::c_int,
}
pub const FOIL_WIFI_NONE: foil_wifi_state_t = 0;
pub const FOIL_WIFI_SETUP: foil_wifi_state_t = 1;
pub const FOIL_WIFI_JOINING: foil_wifi_state_t = 2;
pub const FOIL_WIFI_UP: foil_wifi_state_t = 3;
pub const FOIL_WIFI_FAILED: foil_wifi_state_t = 4;
pub const FOIL_WIFI_ASLEEP: foil_wifi_state_t = 5;
pub const FOIL_WIFI_OFF: foil_wifi_state_t = 6;
pub type foil_wifi_state_t = core::ffi::c_uint;
pub const FOIL_HUB_NONE: foil_hub_state_t = 0;
pub const FOIL_HUB_ASKING: foil_hub_state_t = 1;
pub const FOIL_HUB_WAITING: foil_hub_state_t = 2;
pub const FOIL_HUB_READY: foil_hub_state_t = 3;
pub const FOIL_HUB_DENIED: foil_hub_state_t = 4;
pub const FOIL_HUB_UNREACHABLE: foil_hub_state_t = 5;
pub type foil_hub_state_t = core::ffi::c_uint;
pub const FOIL_STORE_IDLE: foil_store_state_t = 0;
pub const FOIL_STORE_LOADING: foil_store_state_t = 1;
pub const FOIL_STORE_READY: foil_store_state_t = 2;
pub const FOIL_STORE_FAILED: foil_store_state_t = 3;
pub type foil_store_state_t = core::ffi::c_uint;
pub const FOIL_KIND_GAME: foil_kind_t = 0;
pub const FOIL_KIND_HOMEBREW: foil_kind_t = 1;
pub const FOIL_KIND_SONG: foil_kind_t = 2;
pub type foil_kind_t = core::ffi::c_uint;
#[repr(C)]
#[derive(Debug, Copy, Clone)]
pub struct foil_store_item_t {
    pub id: [core::ffi::c_char; 48usize],
    pub name: [core::ffi::c_char; 72usize],
    pub system: [core::ffi::c_char; 8usize],
    pub file: [core::ffi::c_char; 112usize],
    pub size: u32,
    pub have: bool,
    pub newer: bool,
    pub year: u16,
    pub players: u8,
    pub rating: u8,
    pub kind: u8,
    pub shelf: u8,
    pub sha: [u8; 32usize],
}
pub const FOIL_SPOTS: _bindgen_ty_7 = 5;
pub type _bindgen_ty_7 = core::ffi::c_uint;
pub const FOIL_BY_NAME: foil_order_t = 0;
pub const FOIL_BY_RATING: foil_order_t = 1;
pub const FOIL_BY_AGE: foil_order_t = 2;
pub type foil_order_t = core::ffi::c_uint;
pub const FOIL_ROW_NEW: foil_row_t = 0;
pub const FOIL_ROW_BEST: foil_row_t = 1;
pub const FOIL_ROWS: foil_row_t = 2;
pub type foil_row_t = core::ffi::c_uint;
pub const FOIL_ROW_GAMES: _bindgen_ty_8 = 9;
pub type _bindgen_ty_8 = core::ffi::c_uint;
pub const FOIL_HA_THINGS: _bindgen_ty_9 = 160;
pub const FOIL_HA_ROOMS: _bindgen_ty_9 = 24;
pub type _bindgen_ty_9 = core::ffi::c_uint;
pub const FOIL_HA_LIGHT: foil_ha_kind_t = 0;
pub const FOIL_HA_CLIMATE: foil_ha_kind_t = 1;
pub const FOIL_HA_COVER: foil_ha_kind_t = 2;
pub const FOIL_HA_FAN: foil_ha_kind_t = 3;
pub const FOIL_HA_SWITCH: foil_ha_kind_t = 4;
pub const FOIL_HA_MEDIA: foil_ha_kind_t = 5;
pub const FOIL_HA_LOCK: foil_ha_kind_t = 6;
pub const FOIL_HA_VACUUM: foil_ha_kind_t = 7;
pub const FOIL_HA_SCENE: foil_ha_kind_t = 8;
pub const FOIL_HA_SENSOR: foil_ha_kind_t = 9;
pub const FOIL_HA_CONTACT: foil_ha_kind_t = 10;
pub const FOIL_HA_KINDS: foil_ha_kind_t = 11;
pub type foil_ha_kind_t = core::ffi::c_uint;
pub const FOIL_HA_UNSET: foil_ha_state_t = 0;
pub const FOIL_HA_WAITING: foil_ha_state_t = 1;
pub const FOIL_HA_READY: foil_ha_state_t = 2;
pub const FOIL_HA_REFUSED: foil_ha_state_t = 3;
pub const FOIL_HA_AWAY: foil_ha_state_t = 4;
pub type foil_ha_state_t = core::ffi::c_uint;
#[repr(C)]
#[derive(Debug, Copy, Clone)]
pub struct foil_ha_thing_t {
    pub id: [core::ffi::c_char; 72usize],
    pub name: [core::ffi::c_char; 48usize],
    pub state: [core::ffi::c_char; 24usize],
    pub unit: [core::ffi::c_char; 12usize],
    pub type_: [core::ffi::c_char; 20usize],
    pub kind: foil_ha_kind_t,
    pub room: core::ffi::c_int,
    pub on: bool,
    pub there: bool,
    pub has_level: bool,
    pub level: core::ffi::c_int,
    pub want: f32,
    pub now: f32,
    pub least: f32,
    pub most: f32,
    pub step: f32,
}
#[repr(C)]
#[derive(Debug, Copy, Clone)]
pub struct foil_about_t {
    pub developer: [core::ffi::c_char; 48usize],
    pub genres: [core::ffi::c_char; 72usize],
    pub text: [core::ffi::c_char; 1400usize],
    pub version: [core::ffi::c_char; 33usize],
    pub chip: [core::ffi::c_char; 26usize],
    pub released: core::ffi::c_int,
    pub players: core::ffi::c_int,
    pub rating: core::ffi::c_int,
}
#[repr(C)]
#[derive(Debug, Copy, Clone)]
pub struct foil_song_t {
    pub id: [core::ffi::c_char; 24usize],
    pub title: [core::ffi::c_char; 120usize],
    pub artist: [core::ffi::c_char; 80usize],
    pub seconds: core::ffi::c_int,
    pub cover: bool,
    pub kind: u8,
    pub grain: u8,
    pub head: u32,
    pub a_second: u32,
}
#[repr(C)]
#[derive(Debug, Copy, Clone)]
pub struct foil_music_now_t {
    pub song: foil_song_t,
    pub playing: bool,
    pub waiting: bool,
    pub failed: bool,
    pub ms: core::ffi::c_int,
    pub at: core::ffi::c_int,
    pub count: core::ffi::c_int,
    pub held: bool,
    pub speed: f32,
    pub pitch: f32,
}
pub const FOIL_MUSIC_NEWS: _bindgen_ty_10 = 1;
pub const FOIL_MUSIC_ART: _bindgen_ty_10 = 2;
pub type _bindgen_ty_10 = core::ffi::c_uint;
pub const FOIL_SLEEVE: _bindgen_ty_11 = 141;
pub const FOIL_LABEL: _bindgen_ty_11 = 116;
pub type _bindgen_ty_11 = core::ffi::c_uint;
pub const FOIL_DISC: _bindgen_ty_12 = 224;
pub type _bindgen_ty_12 = core::ffi::c_uint;
pub const FOIL_OWNS: _bindgen_ty_13 = 12;
pub const FOIL_OWN_PAST: _bindgen_ty_13 = 48;
pub type _bindgen_ty_13 = core::ffi::c_uint;
pub const FOIL_OWN_URL: foil_own_field_t = 0;
pub const FOIL_OWN_PATH: foil_own_field_t = 1;
pub const FOIL_OWN_NAME: foil_own_field_t = 2;
pub const FOIL_OWN_UNIT: foil_own_field_t = 3;
pub const FOIL_OWN_TOKEN: foil_own_field_t = 4;
pub const FOIL_OWN_FIELDS: foil_own_field_t = 5;
pub type foil_own_field_t = core::ffi::c_uint;
pub const FOIL_OWN_UNSET: foil_own_state_t = 0;
pub const FOIL_OWN_WAITING: foil_own_state_t = 1;
pub const FOIL_OWN_READY: foil_own_state_t = 2;
pub const FOIL_OWN_NO_VALUE: foil_own_state_t = 3;
pub const FOIL_OWN_REFUSED: foil_own_state_t = 4;
pub const FOIL_OWN_AWAY: foil_own_state_t = 5;
pub type foil_own_state_t = core::ffi::c_uint;
#[repr(C)]
#[derive(Debug, Copy, Clone)]
pub struct foil_station_t {
    pub key: *const core::ffi::c_char,
    pub maker: *const core::ffi::c_char,
    pub name: *const core::ffi::c_char,
    pub mhz: core::ffi::c_int,
}
pub const FOIL_DIAL_FROM: _bindgen_ty_14 = 880;
pub const FOIL_DIAL_TO: _bindgen_ty_14 = 1080;
pub type _bindgen_ty_14 = core::ffi::c_uint;
#[repr(C)]
#[derive(Debug, Copy, Clone)]
pub struct foil_radio_now_t {
    pub at: core::ffi::c_int,
    pub playing: bool,
    pub waiting: bool,
    pub failed: bool,
    pub level: core::ffi::c_int,
    pub stars: u32,
}
pub const PORT_PAD_NONE: port_pad_state_t = 0;
pub const PORT_PAD_OFF: port_pad_state_t = 1;
pub const PORT_PAD_BROKEN: port_pad_state_t = 2;
pub const PORT_PAD_WAITING: port_pad_state_t = 3;
pub const PORT_PAD_SEARCHING: port_pad_state_t = 4;
pub const PORT_PAD_JOINING: port_pad_state_t = 5;
pub const PORT_PAD_FAILED: port_pad_state_t = 6;
pub const PORT_PAD_ON: port_pad_state_t = 7;
pub type port_pad_state_t = core::ffi::c_uint;
pub const FOIL_SHARE_ADDRESS: _bindgen_ty_15 = 200;
pub const FOIL_SHARE_TOKEN: _bindgen_ty_15 = 400;
pub type _bindgen_ty_15 = core::ffi::c_uint;
pub const FOIL_MENU: _bindgen_ty_16 = 5;
pub const FOIL_APPS: _bindgen_ty_16 = 10;
pub type _bindgen_ty_16 = core::ffi::c_uint;
#[repr(C)]
#[derive(Debug, Copy, Clone)]
pub struct foil_game_t {
    pub name: [core::ffi::c_char; 72usize],
    pub file: [core::ffi::c_char; 112usize],
    pub system: [core::ffi::c_char; 8usize],
    pub size: u32,
    pub card: bool,
    pub tool: bool,
    pub shelf: u8,
}
pub const FOIL_LOOK: _bindgen_ty_17 = 10;
pub type _bindgen_ty_17 = core::ffi::c_uint;
#[repr(C)]
#[derive(Debug, Copy, Clone)]
pub struct foil_settings_t {
    pub theme: core::ffi::c_int,
    pub pad: bool,
    pub big: bool,
    pub brightness: core::ffi::c_int,
    pub volume: core::ffi::c_int,
    pub effects: bool,
    pub tone: core::ffi::c_int,
    pub rest_clock: bool,
    pub dark: core::ffi::c_int,
    pub stay: core::ffi::c_int,
    pub off: core::ffi::c_int,
    pub lock: core::ffi::c_int,
    pub face: core::ffi::c_int,
    pub look: [u8; 10usize],
    pub gif: [core::ffi::c_char; 64usize],
    pub ampm: bool,
    pub date: bool,
    pub sky: bool,
    pub palette: core::ffi::c_int,
    pub city: core::ffi::c_int,
    pub lang: core::ffi::c_int,
    pub ahead: core::ffi::c_long,
    pub touch: [core::ffi::c_int; 4usize],
    pub wifi: core::ffi::c_int,
    pub turn: core::ffi::c_int,
    pub charge: core::ffi::c_int,
    pub blue: bool,
    pub place: core::ffi::c_int,
    pub menu: [u8; 5usize],
    pub apps: [u8; 10usize],
    pub last: [core::ffi::c_char; 112usize],
}
pub const FOIL_CHARGE_AUTO: _bindgen_ty_18 = 0;
pub const FOIL_CHARGE_SHOWN: _bindgen_ty_18 = 1;
pub const FOIL_CHARGE_HIDDEN: _bindgen_ty_18 = 2;
pub const FOIL_CHARGE_MODES: _bindgen_ty_18 = 3;
pub type _bindgen_ty_18 = core::ffi::c_uint;
pub const FOIL_WIFI_SAVES: _bindgen_ty_19 = 0;
pub const FOIL_WIFI_STAYS: _bindgen_ty_19 = 1;
pub const FOIL_WIFI_NEVER: _bindgen_ty_19 = 2;
pub const FOIL_WIFI_MODES: _bindgen_ty_19 = 3;
pub type _bindgen_ty_19 = core::ffi::c_uint;
pub const FOIL_PLAY_IDLE: foil_play_state_t = 0;
pub const FOIL_PLAY_RUNNING: foil_play_state_t = 1;
pub const FOIL_PLAY_PAUSED: foil_play_state_t = 2;
pub const FOIL_PLAY_FAILED: foil_play_state_t = 3;
pub type foil_play_state_t = core::ffi::c_uint;
pub const PORT_CARD_NO_SLOT: port_card_t = 0;
pub const PORT_CARD_NONE: port_card_t = 1;
pub const PORT_CARD_LOOKING: port_card_t = 2;
pub const PORT_CARD_UNREADABLE: port_card_t = 3;
pub const PORT_CARD_IN: port_card_t = 4;
pub type port_card_t = core::ffi::c_uint;
pub const FOIL_ZOOM: _bindgen_ty_20 = 20;
pub type _bindgen_ty_20 = core::ffi::c_uint;
#[repr(C)]
#[derive(Debug, Copy, Clone)]
pub struct theme_t {
    pub paper: u32,
    pub card: u32,
    pub ink: u32,
    pub quiet: u32,
    pub line: u32,
    pub pill: u32,
    pub pill_text: u32,
    pub good: u32,
}
pub const THEME_RADAR: _bindgen_ty_21 = 6;
pub const THEME_CAT: _bindgen_ty_21 = 7;
pub type _bindgen_ty_21 = core::ffi::c_uint;
pub const S_NONE: screen_t = 0;
pub const S_HOME: screen_t = 1;
pub const S_MENU: screen_t = 2;
pub const S_STORE: screen_t = 3;
pub const S_DETAIL: screen_t = 4;
pub const S_PLAY: screen_t = 5;
pub const S_PAUSE: screen_t = 6;
pub const S_SAVES: screen_t = 7;
pub const S_SET: screen_t = 8;
pub const S_MESSAGE: screen_t = 9;
pub const S_CLOCK: screen_t = 10;
pub const S_STORAGE: screen_t = 11;
pub const S_WIFI: screen_t = 12;
pub const S_HUB: screen_t = 13;
pub const S_TOUCH: screen_t = 14;
pub const S_APPS: screen_t = 15;
pub const S_APP: screen_t = 16;
pub const S_SHOP: screen_t = 17;
pub const S_KEYS: screen_t = 18;
pub const S_ITEM: screen_t = 19;
pub const S_PICKS: screen_t = 20;
pub const S_CLEAN: screen_t = 21;
pub const S_BLUE: screen_t = 22;
pub const S_VERSION: screen_t = 23;
pub const S_PLACE: screen_t = 24;
pub const S_SPOTS: screen_t = 25;
pub const S_SPOT: screen_t = 26;
pub const S_GROUP: screen_t = 27;
pub const S_SEND: screen_t = 28;
pub const S_SLOW: screen_t = 29;
pub type screen_t = core::ffi::c_uint;
pub const SCREENS: _bindgen_ty_22 = 30;
pub type _bindgen_ty_22 = core::ffi::c_uint;
pub const A_GO: _bindgen_ty_23 = 0;
pub const A_PICK: _bindgen_ty_23 = 1;
pub const A_DETAIL: _bindgen_ty_23 = 2;
pub const A_PLAY: _bindgen_ty_23 = 3;
pub const A_DELETE: _bindgen_ty_23 = 4;
pub const A_THEME: _bindgen_ty_23 = 5;
pub const A_PAD: _bindgen_ty_23 = 6;
pub const A_BRIGHT: _bindgen_ty_23 = 7;
pub const A_VOLUME: _bindgen_ty_23 = 8;
pub const A_QUIT: _bindgen_ty_23 = 9;
pub const A_REST: _bindgen_ty_23 = 10;
pub const A_LANG: _bindgen_ty_23 = 11;
pub const A_RING: _bindgen_ty_23 = 12;
pub const A_WIFI_SETUP: _bindgen_ty_23 = 13;
pub const A_WIFI_FORGET: _bindgen_ty_23 = 14;
pub const A_PAIR: _bindgen_ty_23 = 15;
pub const A_HUB_FORGET: _bindgen_ty_23 = 16;
pub const A_HUB_ADDRESS: _bindgen_ty_23 = 17;
pub const A_GET: _bindgen_ty_23 = 18;
pub const A_CANCEL: _bindgen_ty_23 = 19;
pub const A_REFRESH: _bindgen_ty_23 = 20;
pub const A_TRIM: _bindgen_ty_23 = 21;
pub const A_BACK: _bindgen_ty_23 = 22;
pub const A_APP: _bindgen_ty_23 = 23;
pub const A_TOOL: _bindgen_ty_23 = 24;
pub const A_SHOP: _bindgen_ty_23 = 25;
pub const A_FIND: _bindgen_ty_23 = 26;
pub const A_KEY: _bindgen_ty_23 = 27;
pub const A_PAGE: _bindgen_ty_23 = 28;
pub const A_SHOW: _bindgen_ty_23 = 29;
pub const A_ITEM: _bindgen_ty_23 = 30;
pub const A_ERASE: _bindgen_ty_23 = 31;
pub const A_SHELF: _bindgen_ty_23 = 32;
pub const A_PALETTE: _bindgen_ty_23 = 33;
pub const A_LOCK: _bindgen_ty_23 = 34;
pub const A_FACE: _bindgen_ty_23 = 35;
pub const A_CLOCK: _bindgen_ty_23 = 36;
pub const A_MARK: _bindgen_ty_23 = 37;
pub const A_TICK: _bindgen_ty_23 = 38;
pub const A_CLEAN: _bindgen_ty_23 = 39;
pub const A_SWEEP: _bindgen_ty_23 = 40;
pub const A_BLUE: _bindgen_ty_23 = 41;
pub const A_OTA_CHECK: _bindgen_ty_23 = 42;
pub const A_OTA_GO: _bindgen_ty_23 = 43;
pub const A_PLACE: _bindgen_ty_23 = 44;
pub const A_CARD: _bindgen_ty_23 = 45;
pub const A_RADIO: _bindgen_ty_23 = 46;
pub const A_DASH: _bindgen_ty_23 = 47;
pub const A_UP: _bindgen_ty_23 = 48;
pub const A_TURN: _bindgen_ty_23 = 49;
pub const A_SPOT: _bindgen_ty_23 = 50;
pub const A_SPOT_USE: _bindgen_ty_23 = 51;
pub const A_SPOT_DROP: _bindgen_ty_23 = 52;
pub const A_EFFECTS: _bindgen_ty_23 = 53;
pub const A_NOTICE: _bindgen_ty_23 = 54;
pub const A_CHARGE: _bindgen_ty_23 = 55;
pub const A_CORES: _bindgen_ty_23 = 56;
pub const A_SONG: _bindgen_ty_23 = 57;
pub const A_ARRANGE: _bindgen_ty_23 = 58;
pub const A_OWN: _bindgen_ty_23 = 59;
pub const A_NEWS: _bindgen_ty_23 = 60;
pub const A_STAY: _bindgen_ty_23 = 61;
pub const A_HOUSE: _bindgen_ty_23 = 62;
pub const A_LISTEN: _bindgen_ty_23 = 63;
pub const A_CARRY: _bindgen_ty_23 = 64;
pub const A_PUT: _bindgen_ty_23 = 65;
pub const A_UPGRADE: _bindgen_ty_23 = 66;
pub const A_POWER: _bindgen_ty_23 = 67;
pub type _bindgen_ty_23 = core::ffi::c_uint;
pub const UI_ALL_APPS: _bindgen_ty_24 = 9999;
pub type _bindgen_ty_24 = core::ffi::c_uint;
#[repr(C)]
#[derive(Debug, Copy, Clone)]
pub struct ui_t {
    pub T: *const theme_t,
    pub stage: core::ffi::c_int,
    pub x: core::ffi::c_int,
    pub y: core::ffi::c_int,
    pub wide: bool,
    pub page_x: core::ffi::c_int,
    pub page_w: core::ffi::c_int,
    pub page_h: core::ffi::c_int,
    pub top: bool,
    pub root: *mut lv_obj_t,
}
pub const RING_PLACES: _bindgen_ty_25 = 11;
pub type _bindgen_ty_25 = core::ffi::c_uint;
#[repr(C)]
#[derive(Debug, Copy, Clone)]
pub struct ui_moment_t {
    pub set: bool,
    pub month: u8,
    pub day: u8,
    pub weekday: u8,
    pub hour: u8,
    pub minute: u8,
}
pub const UI_PAD_POWER: _bindgen_ty_26 = 0;
pub const UI_PAD_SEARCH: _bindgen_ty_26 = 1;
pub const UI_PAD_FORGET: _bindgen_ty_26 = 2;
pub const UI_PAD_KEYS: _bindgen_ty_26 = 3;
pub const UI_PAD_KEYS_BACK: _bindgen_ty_26 = 4;
pub const UI_PAD_PICK: _bindgen_ty_26 = 5;
pub const UI_PAD_KEY: _bindgen_ty_26 = 64;
pub type _bindgen_ty_26 = core::ffi::c_uint;
pub const BLUE_PAIR: _bindgen_ty_27 = 0;
pub const BLUE_ASK: _bindgen_ty_27 = 1;
pub const BLUE_STOP: _bindgen_ty_27 = 2;
pub const BLUE_FORGET: _bindgen_ty_27 = 3;
pub type _bindgen_ty_27 = core::ffi::c_uint;
pub type ui_rows_t = ::core::option::Option<
    unsafe extern "C" fn(
        ctx: *const core::ffi::c_void,
        to: *mut u16,
        stride: core::ffi::c_int,
        part: *const lv_area_t,
        w: core::ffi::c_int,
        h: core::ffi::c_int,
    ),
>;
pub const UI_DISK_KINDS: _bindgen_ty_28 = 6;
pub const UI_DISK_WHATS: _bindgen_ty_28 = 8;
pub type _bindgen_ty_28 = core::ffi::c_uint;
#[repr(C)]
#[derive(Debug, Copy, Clone)]
pub struct ui_disk_part_t {
    pub name: *const core::ffi::c_char,
    pub size: u64,
    pub color: u32,
}
#[repr(C)]
#[derive(Debug, Copy, Clone)]
pub struct ui_disk_t {
    pub all: u64,
    pub left: u64,
    pub card_all: u64,
    pub card_left: u64,
    pub freed: u64,
    pub card: port_card_t,
    pub on_card: bool,
    pub formats: bool,
    pub games: core::ffi::c_int,
    pub cores: core::ffi::c_int,
    pub kind: [ui_disk_part_t; 6usize],
    pub clean: [ui_disk_part_t; 8usize],
}
#[repr(C)]
#[derive(Debug, Copy, Clone)]
pub struct ui_set_t {
    pub wifi: *const core::ffi::c_char,
    pub blue: *const core::ffi::c_char,
    pub hub: *const core::ffi::c_char,
    pub room: *const core::ffi::c_char,
    pub version: *const core::ffi::c_char,
    pub newer: *const core::ffi::c_char,
    pub about: *const core::ffi::c_char,
    pub key: *const core::ffi::c_char,
    pub action: *mut core::ffi::c_void,
    pub progress: core::ffi::c_int,
    pub place: core::ffi::c_int,
    pub light: core::ffi::c_int,
    pub volume: core::ffi::c_int,
    pub full: core::ffi::c_int,
    pub theme: core::ffi::c_int,
    pub turned: core::ffi::c_int,
    pub paper: [u32; 8usize],
    pub mark: [u32; 8usize],
    pub light_by_itself: bool,
    pub power: core::ffi::c_int,
}
pub const UI_CLOCK_QUIET: ui_clock_said_t = 0;
pub const UI_CLOCK_ASKING: ui_clock_said_t = 1;
pub const UI_CLOCK_BY_NET: ui_clock_said_t = 2;
pub const UI_CLOCK_NO_ANSWER: ui_clock_said_t = 3;
pub const UI_CLOCK_NO_NET: ui_clock_said_t = 4;
pub const UI_CLOCK_PAIRING: ui_clock_said_t = 5;
pub const UI_CLOCK_CALLING: ui_clock_said_t = 6;
pub const UI_CLOCK_BY_PHONE: ui_clock_said_t = 7;
pub const UI_CLOCK_NO_PHONE: ui_clock_said_t = 8;
pub const UI_CLOCK_NO_BLUE: ui_clock_said_t = 9;
pub type ui_clock_said_t = core::ffi::c_uint;
pub const UI_CLOCK_NET: _bindgen_ty_29 = 0;
pub const UI_CLOCK_PHONE: _bindgen_ty_29 = 1;
pub const UI_CLOCK_FORGET: _bindgen_ty_29 = 2;
pub const UI_CLOCK_STOP: _bindgen_ty_29 = 3;
pub const UI_CLOCK_HOURS: _bindgen_ty_29 = 4;
pub type _bindgen_ty_29 = core::ffi::c_uint;
#[repr(C)]
#[derive(Debug, Copy, Clone)]
pub struct ui_clock_t {
    pub said: ui_clock_said_t,
    pub is_known: bool,
    pub is_by_hand: bool,
    pub has_phone: bool,
    pub phone_finds: *const core::ffi::c_char,
}
pub const UI_RADIO_FIND: _bindgen_ty_30 = 1900;
pub type _bindgen_ty_30 = core::ffi::c_uint;
pub const UI_ARRANGED: _bindgen_ty_31 = 99;
pub type _bindgen_ty_31 = core::ffi::c_uint;
pub const ART_ORBS: _bindgen_ty_32 = 0;
pub const ART_CORE: _bindgen_ty_32 = 1;
pub const ART_CELLS: _bindgen_ty_32 = 2;
pub const ART_SONAR: _bindgen_ty_32 = 3;
pub const ART_GLOW: _bindgen_ty_32 = 4;
pub const ART_STONE: _bindgen_ty_32 = 5;
pub const ART_CAPSULE: _bindgen_ty_32 = 6;
pub const ART_PLANE: _bindgen_ty_32 = 7;
pub const ART_COMPASS: _bindgen_ty_32 = 8;
pub const ART_SCOPE: _bindgen_ty_32 = 9;
pub const ART_MAP: _bindgen_ty_32 = 10;
pub const ART_TAPE: _bindgen_ty_32 = 11;
pub const ART_RECORD: _bindgen_ty_32 = 12;
pub const ART_MEDAL: _bindgen_ty_32 = 13;
pub const ART_SKY: _bindgen_ty_32 = 14;
pub const ART_COUNT: _bindgen_ty_32 = 15;
pub type _bindgen_ty_32 = core::ffi::c_uint;
pub const UI_FACE_ART: _bindgen_ty_33 = 8;
pub type _bindgen_ty_33 = core::ffi::c_uint;
#[repr(C)]
#[derive(Debug, Copy, Clone)]
pub struct ui_art_words_t {
    pub size: i16,
    pub y: i16,
    pub day: i16,
    pub ink: u32,
    pub second: u32,
    pub quiet: u32,
}
pub const SKY_CLEAR: foil_sky_t = 0;
pub const SKY_NIGHT: foil_sky_t = 1;
pub const SKY_PARTLY: foil_sky_t = 2;
pub const SKY_CLOUDY: foil_sky_t = 3;
pub const SKY_FOG: foil_sky_t = 4;
pub const SKY_RAIN: foil_sky_t = 5;
pub const SKY_SNOW: foil_sky_t = 6;
pub const SKY_STORM: foil_sky_t = 7;
pub type foil_sky_t = core::ffi::c_uint;
pub const FOIL_HOURS: _bindgen_ty_34 = 4;
pub const FOIL_CITIES: _bindgen_ty_34 = 12;
pub const FOIL_DAY_HOURS: _bindgen_ty_34 = 24;
pub const FOIL_DAYS: _bindgen_ty_34 = 7;
pub type _bindgen_ty_34 = core::ffi::c_uint;
#[repr(C)]
#[derive(Debug, Copy, Clone)]
pub struct foil_weather_hour_t {
    pub hour: core::ffi::c_int,
    pub temp: core::ffi::c_int,
    pub rain: core::ffi::c_int,
    pub sky: foil_sky_t,
}
#[repr(C)]
#[derive(Debug, Copy, Clone)]
pub struct foil_weather_day_t {
    pub weekday: core::ffi::c_int,
    pub high: core::ffi::c_int,
    pub low: core::ffi::c_int,
    pub rain: core::ffi::c_int,
    pub sky: foil_sky_t,
}
#[repr(C)]
#[derive(Debug, Copy, Clone)]
pub struct foil_weather_t {
    pub temp: core::ffi::c_int,
    pub feels: core::ffi::c_int,
    pub humidity: core::ffi::c_int,
    pub wind: core::ffi::c_int,
    pub high: core::ffi::c_int,
    pub low: core::ffi::c_int,
    pub rain: core::ffi::c_int,
    pub sky: foil_sky_t,
    pub next: [foil_weather_t__bindgen_ty_1; 4usize],
    pub hours: core::ffi::c_int,
    pub days: core::ffi::c_int,
    pub hour: [foil_weather_hour_t; 24usize],
    pub day: [foil_weather_day_t; 7usize],
    pub sunrise: core::ffi::c_int,
    pub sunset: core::ffi::c_int,
}
#[repr(C)]
#[derive(Debug, Copy, Clone)]
pub struct foil_weather_t__bindgen_ty_1 {
    pub hour: core::ffi::c_int,
    pub temp: core::ffi::c_int,
    pub sky: foil_sky_t,
}
#[repr(C)]
#[derive(Debug, Copy, Clone)]
pub struct foil_city_t {
    pub name: *const core::ffi::c_char,
    pub lat: core::ffi::c_int,
    pub lon: core::ffi::c_int,
}
unsafe extern "C" {
    pub fn lv_tick_get() -> u32;
    pub fn lv_color_hex(c: u32) -> lv_color_t;
    pub fn lv_font_get_line_height(font: *const lv_font_t) -> i32;
    pub fn lv_event_get_target(e: *mut lv_event_t) -> *mut core::ffi::c_void;
    pub fn lv_event_get_code(e: *mut lv_event_t) -> lv_event_code_t;
    pub fn lv_event_get_user_data(e: *mut lv_event_t) -> *mut core::ffi::c_void;
    pub fn lv_display_get_horizontal_resolution(disp: *const lv_display_t) -> i32;
    pub fn lv_display_get_vertical_resolution(disp: *const lv_display_t) -> i32;
    pub fn lv_display_enable_invalidation(disp: *mut lv_display_t, en: bool);
    pub fn lv_obj_delete(obj: *mut lv_obj_t);
    pub fn lv_obj_move_to_index(obj: *mut lv_obj_t, index: i32);
    pub fn lv_obj_get_parent(obj: *const lv_obj_t) -> *mut lv_obj_t;
    pub fn lv_obj_get_child(obj: *const lv_obj_t, idx: i32) -> *mut lv_obj_t;
    pub fn lv_obj_get_child_count(obj: *const lv_obj_t) -> u32;
    pub fn lv_obj_get_index(obj: *const lv_obj_t) -> i32;
    pub fn lv_obj_set_pos(obj: *mut lv_obj_t, x: i32, y: i32);
    pub fn lv_obj_set_x(obj: *mut lv_obj_t, x: i32);
    pub fn lv_obj_set_size(obj: *mut lv_obj_t, w: i32, h: i32);
    pub fn lv_obj_set_width(obj: *mut lv_obj_t, w: i32);
    pub fn lv_obj_set_height(obj: *mut lv_obj_t, h: i32);
    pub fn lv_obj_update_layout(obj: *const lv_obj_t);
    pub fn lv_obj_align(obj: *mut lv_obj_t, align: lv_align_t, x_ofs: i32, y_ofs: i32);
    pub fn lv_obj_center(obj: *mut lv_obj_t);
    pub fn lv_obj_get_coords(obj: *const lv_obj_t, coords: *mut lv_area_t);
    pub fn lv_obj_get_x_aligned(obj: *const lv_obj_t) -> i32;
    pub fn lv_obj_get_y_aligned(obj: *const lv_obj_t) -> i32;
    pub fn lv_obj_get_width(obj: *const lv_obj_t) -> i32;
    pub fn lv_obj_get_height(obj: *const lv_obj_t) -> i32;
    pub fn lv_obj_invalidate_area(obj: *const lv_obj_t, area: *const lv_area_t) -> lv_result_t;
    pub fn lv_obj_invalidate(obj: *const lv_obj_t) -> lv_result_t;
    pub fn lv_obj_set_ext_click_area(obj: *mut lv_obj_t, size: i32);
    pub fn lv_obj_set_scrollbar_mode(obj: *mut lv_obj_t, mode: lv_scrollbar_mode_t);
    pub fn lv_obj_set_scroll_dir(obj: *mut lv_obj_t, dir: lv_dir_t);
    pub fn lv_obj_set_scroll_snap_x(obj: *mut lv_obj_t, align: lv_scroll_snap_t);
    pub fn lv_obj_set_scroll_snap_y(obj: *mut lv_obj_t, align: lv_scroll_snap_t);
    pub fn lv_obj_get_scroll_x(obj: *const lv_obj_t) -> i32;
    pub fn lv_obj_get_scroll_y(obj: *const lv_obj_t) -> i32;
    pub fn lv_obj_get_scroll_bottom(obj: *const lv_obj_t) -> i32;
    pub fn lv_obj_scroll_by(obj: *mut lv_obj_t, dx: i32, dy: i32, anim_en: lv_anim_enable_t);
    pub fn lv_obj_scroll_to_x(obj: *mut lv_obj_t, x: i32, anim_en: lv_anim_enable_t);
    pub fn lv_obj_scroll_to_y(obj: *mut lv_obj_t, y: i32, anim_en: lv_anim_enable_t);
    pub fn lv_obj_get_style_prop(
        obj: *const lv_obj_t,
        part: lv_part_t,
        prop: lv_style_prop_t,
    ) -> lv_style_value_t;
    pub fn lv_obj_set_style_translate_y(
        obj: *mut lv_obj_t,
        value: i32,
        selector: lv_style_selector_t,
    );
    pub fn lv_obj_set_style_pad_bottom(
        obj: *mut lv_obj_t,
        value: i32,
        selector: lv_style_selector_t,
    );
    pub fn lv_obj_set_style_pad_left(obj: *mut lv_obj_t, value: i32, selector: lv_style_selector_t);
    pub fn lv_obj_set_style_pad_right(
        obj: *mut lv_obj_t,
        value: i32,
        selector: lv_style_selector_t,
    );
    pub fn lv_obj_set_style_bg_color(
        obj: *mut lv_obj_t,
        value: lv_color_t,
        selector: lv_style_selector_t,
    );
    pub fn lv_obj_set_style_bg_opa(
        obj: *mut lv_obj_t,
        value: lv_opa_t,
        selector: lv_style_selector_t,
    );
    pub fn lv_obj_set_style_border_color(
        obj: *mut lv_obj_t,
        value: lv_color_t,
        selector: lv_style_selector_t,
    );
    pub fn lv_obj_set_style_border_width(
        obj: *mut lv_obj_t,
        value: i32,
        selector: lv_style_selector_t,
    );
    pub fn lv_obj_set_style_border_post(
        obj: *mut lv_obj_t,
        value: bool,
        selector: lv_style_selector_t,
    );
    pub fn lv_obj_set_style_image_recolor(
        obj: *mut lv_obj_t,
        value: lv_color_t,
        selector: lv_style_selector_t,
    );
    pub fn lv_obj_set_style_text_color(
        obj: *mut lv_obj_t,
        value: lv_color_t,
        selector: lv_style_selector_t,
    );
    pub fn lv_obj_set_style_text_line_space(
        obj: *mut lv_obj_t,
        value: i32,
        selector: lv_style_selector_t,
    );
    pub fn lv_obj_set_style_text_align(
        obj: *mut lv_obj_t,
        value: lv_text_align_t,
        selector: lv_style_selector_t,
    );
    pub fn lv_obj_set_style_radius(obj: *mut lv_obj_t, value: i32, selector: lv_style_selector_t);
    pub fn lv_indev_get_next(indev: *mut lv_indev_t) -> *mut lv_indev_t;
    pub fn lv_indev_active() -> *mut lv_indev_t;
    pub fn lv_indev_get_state(indev: *const lv_indev_t) -> lv_indev_state_t;
    pub fn lv_indev_get_point(indev: *const lv_indev_t, point: *mut lv_point_t);
    pub fn lv_indev_get_vect(indev: *const lv_indev_t, point: *mut lv_point_t);
    pub fn lv_indev_wait_release(indev: *mut lv_indev_t);
    pub fn lv_obj_add_event_cb(
        obj: *mut lv_obj_t,
        event_cb: lv_event_cb_t,
        filter: lv_event_code_t,
        user_data: *mut core::ffi::c_void,
    ) -> *mut lv_event_dsc_t;
    pub fn lv_obj_add_flag(obj: *mut lv_obj_t, f: lv_obj_flag_t);
    pub fn lv_obj_remove_flag(obj: *mut lv_obj_t, f: lv_obj_flag_t);
    pub fn lv_obj_has_flag(obj: *const lv_obj_t, f: lv_obj_flag_t) -> bool;
    pub fn lv_image_create(parent: *mut lv_obj_t) -> *mut lv_obj_t;
    pub fn lv_image_set_src(obj: *mut lv_obj_t, src: *const core::ffi::c_void);
    pub fn lv_image_set_rotation(obj: *mut lv_obj_t, angle: i32);
    pub fn ui_shrink(image: *mut lv_obj_t, scale: u32);
    pub fn lv_image_set_scale(obj: *mut lv_obj_t, zoom: u32);
    pub fn lv_image_set_inner_align(obj: *mut lv_obj_t, align: lv_image_align_t);
    pub fn lv_image_get_src_width(obj: *mut lv_obj_t) -> i32;
    pub fn lv_image_get_src_height(obj: *mut lv_obj_t) -> i32;
    pub fn lv_label_set_text(obj: *mut lv_obj_t, text: *const core::ffi::c_char);
    pub fn lv_label_set_long_mode(obj: *mut lv_obj_t, long_mode: lv_label_long_mode_t);
    pub fn foil_art(key: *const core::ffi::c_char) -> *const lv_image_dsc_t;
    pub fn foil_art_has(key: *const core::ffi::c_char) -> bool;
    pub static foil_banner_parts: [foil_part_t; 16usize];
    pub fn foil_banner(part: core::ffi::c_int) -> *const lv_image_dsc_t;
    pub fn foil_banner_at(part: core::ffi::c_int, side: core::ffi::c_int, x: *mut core::ffi::c_int, y: *mut core::ffi::c_int) -> *const lv_image_dsc_t;
    pub fn foil_chime(which: foil_chime_t);
    pub fn foil_chime_step(which: foil_chime_t, step: core::ffi::c_int);
    pub fn foil_read_file(path: *const core::ffi::c_char, max: usize, size: *mut usize) -> *mut u8;
    pub fn foil_write_file(
        path: *const core::ffi::c_char,
        data: *const core::ffi::c_void,
        size: usize,
    ) -> bool;
    pub fn foil_write_apart(
        path: *const core::ffi::c_char,
        data: *const core::ffi::c_void,
        size: usize,
    );
    pub fn foil_big_alloc(size: usize) -> *mut core::ffi::c_void;
    pub fn foil_big_free(p: *mut core::ffi::c_void);
    pub fn foil_feed_open();
    pub fn foil_feed_count() -> core::ffi::c_int;
    pub fn foil_feed(index: core::ffi::c_int) -> *const foil_feed_t;
    pub fn foil_feed_add(address: *const core::ffi::c_char) -> bool;
    pub fn foil_feed_remove(index: core::ffi::c_int);
    pub fn foil_feed_refresh();
    pub fn foil_story_count() -> core::ffi::c_int;
    pub fn foil_story(index: core::ffi::c_int, out: *mut foil_story_t) -> bool;
    pub fn foil_story_art_want(index: core::ffi::c_int);
    pub fn foil_story_art_waiting(art: *const core::ffi::c_char) -> bool;
    pub fn foil_feed_tick() -> bool;
    pub fn foil_feed_seen() -> core::ffi::c_int;
    pub fn foil_net_use();
    pub fn foil_wifi_state() -> foil_wifi_state_t;
    pub fn foil_wifi_name() -> *const core::ffi::c_char;
    pub fn foil_hub_state() -> foil_hub_state_t;
    pub fn foil_hub_address() -> *const core::ffi::c_char;
    pub fn foil_hub_error() -> *const core::ffi::c_char;
    pub fn foil_store_refresh();
    pub fn foil_store_open(system: *const core::ffi::c_char, query: *const core::ffi::c_char);
    pub fn foil_store_shelf(system: *const core::ffi::c_char, order: foil_order_t);
    pub fn foil_store_order() -> foil_order_t;
    pub fn foil_store_repair() -> bool;
    pub fn foil_store_total() -> core::ffi::c_int;
    pub fn foil_store_system() -> *const core::ffi::c_char;
    pub fn foil_store_query() -> *const core::ffi::c_char;
    pub fn foil_store_state() -> foil_store_state_t;
    pub fn foil_store_count() -> core::ffi::c_int;
    pub fn foil_store_item(index: core::ffi::c_int) -> *const foil_store_item_t;
    pub fn foil_store_next_newer(from: core::ffi::c_int) -> core::ffi::c_int;
    pub fn foil_store_app_newer(file: *const core::ffi::c_char) -> bool;
    pub fn foil_store_getting() -> core::ffi::c_int;
    pub fn foil_store_progress() -> core::ffi::c_int;
    pub fn foil_row_want(row: foil_row_t);
    pub fn foil_row_count(row: foil_row_t) -> core::ffi::c_int;
    pub fn foil_row_item(row: foil_row_t, index: core::ffi::c_int) -> *const foil_store_item_t;
    pub fn foil_row_seen() -> core::ffi::c_int;
    pub fn foil_row_lay(row: foil_row_t) -> bool;
    pub fn foil_gif_count(look: bool) -> core::ffi::c_int;
    pub fn foil_gif_name(i: core::ffi::c_int) -> *const core::ffi::c_char;
    pub fn foil_gif_want(name: *const core::ffi::c_char);
    pub fn foil_gif(size: *mut usize) -> *const u8;
    pub fn foil_gif_failed() -> bool;
    pub fn foil_gif_drop(i: core::ffi::c_int) -> bool;
    pub fn foil_ha_address() -> *const core::ffi::c_char;
    pub fn foil_ha_has_token() -> bool;
    pub fn foil_ha_set_address(text: *const core::ffi::c_char) -> bool;
    pub fn foil_ha_set_token(text: *const core::ffi::c_char) -> bool;
    pub fn foil_ha_forget();
    pub fn foil_ha_want();
    pub fn foil_ha_tick();
    pub fn foil_ha_state() -> foil_ha_state_t;
    pub fn foil_ha_seen() -> core::ffi::c_int;
    pub fn foil_ha_rooms() -> core::ffi::c_int;
    pub fn foil_ha_room(room: core::ffi::c_int) -> *const core::ffi::c_char;
    pub fn foil_ha_count() -> core::ffi::c_int;
    pub fn foil_ha_thing(i: core::ffi::c_int) -> *const foil_ha_thing_t;
    pub fn foil_ha_press(i: core::ffi::c_int);
    pub fn foil_ha_level(i: core::ffi::c_int, percent: core::ffi::c_int);
    pub fn foil_ha_warmth(i: core::ffi::c_int, degrees: f32);
    pub fn foil_ha_read(text: *mut core::ffi::c_char) -> core::ffi::c_int;
    pub fn foil_about_open(
        file: *const core::ffi::c_char,
        id: *const core::ffi::c_char,
        name: *const core::ffi::c_char,
    );
    pub fn foil_about_read(out: *mut foil_about_t) -> bool;
    pub fn foil_about_seen() -> core::ffi::c_int;
    pub fn foil_art_want(key: *const core::ffi::c_char, game_id: *const core::ffi::c_char);
    pub fn foil_art_arrivals() -> core::ffi::c_int;
    pub fn foil_shrink_done() -> core::ffi::c_int;
    pub fn foil_music_open();
    pub fn foil_music_refresh();
    pub fn foil_music_ready() -> bool;
    pub fn foil_music_tick() -> core::ffi::c_int;
    pub fn foil_music_count() -> core::ffi::c_int;
    pub fn foil_music_song(index: core::ffi::c_int) -> *const foil_song_t;
    pub fn foil_music_find(file: *const core::ffi::c_char) -> core::ffi::c_int;
    pub fn foil_music_cover(id: *const core::ffi::c_char) -> *const lv_image_dsc_t;
    pub fn foil_music_whole(id: *const core::ffi::c_char) -> *const u16;
    pub fn foil_music_label(id: *const core::ffi::c_char) -> *const lv_image_dsc_t;
    pub fn foil_music_disc(id: *const core::ffi::c_char) -> *const u16;
    pub fn foil_music_bare(id: *const core::ffi::c_char) -> bool;
    pub fn foil_music_play(index: core::ffi::c_int);
    pub fn foil_music_toggle();
    pub fn foil_music_step(by: core::ffi::c_int);
    pub fn foil_music_seek(ms: core::ffi::c_int);
    pub fn foil_music_now(out: *mut foil_music_now_t);
    pub fn foil_music_grab() -> bool;
    pub fn foil_music_turn(seconds: f32, speed: f32);
    pub fn foil_music_let_go(speed: f32);
    pub fn foil_music_pitch(pitch: f32);
    pub fn foil_music_lift(lifted: bool);
    pub static mut foil_music_comes: ::core::option::Option<unsafe extern "C" fn()>;
    pub fn foil_music_quiet();
    pub fn foil_music_drop();
    pub fn foil_own_get(
        index: core::ffi::c_int,
        field: foil_own_field_t,
    ) -> *const core::ffi::c_char;
    pub fn foil_own_set(
        index: core::ffi::c_int,
        field: foil_own_field_t,
        text: *const core::ffi::c_char,
    ) -> bool;
    pub fn foil_own_clear(index: core::ffi::c_int);
    pub fn foil_own_ready(
        n: core::ffi::c_int,
        group: *mut *const core::ffi::c_char,
        from: *mut core::ffi::c_char,
        from_size: usize,
    ) -> *const core::ffi::c_char;
    pub fn foil_own_want(index: core::ffi::c_int);
    pub fn foil_own_ask(index: core::ffi::c_int);
    pub fn foil_own_state(index: core::ffi::c_int) -> foil_own_state_t;
    pub fn foil_own_value(index: core::ffi::c_int) -> *const core::ffi::c_char;
    pub fn foil_own_past(
        index: core::ffi::c_int,
        out: *mut f32,
        most: core::ffi::c_int,
    ) -> core::ffi::c_int;
    pub fn foil_own_choice(
        index: core::ffi::c_int,
        n: core::ffi::c_int,
        path: *mut core::ffi::c_char,
        path_size: usize,
        value: *mut core::ffi::c_char,
        value_size: usize,
    ) -> bool;
    pub fn foil_own_seen() -> core::ffi::c_int;
    pub fn foil_own_tick();
    pub fn foil_own_find(
        text: *const core::ffi::c_char,
        path: *const core::ffi::c_char,
        out: *mut core::ffi::c_char,
        size: usize,
    ) -> bool;
    pub fn foil_own_nth(
        text: *const core::ffi::c_char,
        n: core::ffi::c_int,
        path: *mut core::ffi::c_char,
        path_size: usize,
        value: *mut core::ffi::c_char,
        value_size: usize,
    ) -> bool;
    pub fn foil_photo_want(w: core::ffi::c_int, h: core::ffi::c_int);
    pub fn foil_photo(w: core::ffi::c_int, h: core::ffi::c_int) -> *const u16;
    pub fn foil_photo_count() -> core::ffi::c_int;
    pub fn foil_photo_next();
    pub fn foil_photo_seen() -> core::ffi::c_int;
    pub fn foil_photo_tick();
    pub fn foil_photo_unpack(
        data: *const u8,
        size: usize,
        w: core::ffi::c_int,
        h: core::ffi::c_int,
        out: *mut u16,
    ) -> bool;
    pub fn foil_station_count() -> core::ffi::c_int;
    pub fn foil_station(index: core::ffi::c_int) -> *const foil_station_t;
    pub fn foil_radio_now(out: *mut foil_radio_now_t);
    pub fn foil_radio_known() -> bool;
    pub fn foil_radio_play(index: core::ffi::c_int);
    pub fn foil_radio_found(url: *mut core::ffi::c_char, size: usize) -> bool;
    pub fn foil_radio_toggle();
    pub fn foil_radio_step(by: core::ffi::c_int);
    pub fn foil_radio_star(index: core::ffi::c_int);
    pub fn foil_radio_tune(index: core::ffi::c_int);
    pub fn foil_radio_between(off: core::ffi::c_int);
    pub fn foil_radio_notch();
    pub fn foil_radio_quiet();
    pub fn port_pad_state() -> port_pad_state_t;
    pub fn port_pad_power(on: bool);
    pub fn port_pad_search(on: bool);
    pub fn port_pad_found(i: core::ffi::c_int) -> *const core::ffi::c_char;
    pub fn port_pad_pick(i: core::ffi::c_int);
    pub fn port_pad_name() -> *const core::ffi::c_char;
    pub fn port_pad_forget();
    pub fn port_pad_battery() -> core::ffi::c_int;
    pub fn port_pad_held() -> u32;
    pub fn port_pad_says(code: *mut u16) -> u32;
    pub fn port_pad_assign(code: u16, held: u32);
    pub fn port_pad_assigned(held: u32) -> u16;
    pub fn foil_share_open() -> bool;
    pub fn foil_share_close();
    pub fn foil_share_is_open() -> bool;
    pub fn foil_share_address() -> *const core::ffi::c_char;
    pub fn foil_share_count() -> core::ffi::c_int;
    pub fn foil_share_last() -> *const core::ffi::c_char;
    pub fn foil_share_ask() -> bool;
    pub fn foil_share_told(address: *mut core::ffi::c_char, token: *mut core::ffi::c_char) -> bool;
    pub fn foil_share_reply(how: core::ffi::c_char);
    pub static mut foil_settings: foil_settings_t;
    pub fn foil_settings_save();
    pub static mut foil_games: [foil_game_t; 96usize];
    pub static mut foil_game_count: core::ffi::c_int;
    pub static mut foil_tool_count: core::ffi::c_int;
    pub fn foil_game_has_save(game: *const foil_game_t) -> bool;
    pub fn foil_play_state() -> foil_play_state_t;
    pub fn foil_play_picture(w: *mut core::ffi::c_int, h: *mut core::ffi::c_int) -> *const u16;
    pub fn port_data_dir() -> *const core::ffi::c_char;
    pub fn port_card() -> port_card_t;
    pub fn port_revealing() -> bool;
    pub fn port_glass_hold(x: core::ffi::c_int, y: core::ffi::c_int) -> *mut u16;
    pub fn port_glass_free(y: core::ffi::c_int, h: core::ffi::c_int);
    pub fn port_both(
        work: ::core::option::Option<unsafe extern "C" fn(arg1: *mut core::ffi::c_void)>,
        ctx: *mut core::ffi::c_void,
    );
    pub fn port_brightness(percent: core::ffi::c_int);
    pub static mut ui_accent: u32;
    pub static mut ui_accent_down: u32;
    pub fn ui_page_card();
    pub fn ui_on_card();
    pub fn ui_at_place() -> bool;
    pub fn ui_newer() -> bool;
    pub fn ui_item_place() -> core::ffi::c_int;
    pub static mut ui: ui_t;
    pub static foil_text_20: lv_font_t;
    pub static foil_word_20: lv_font_t;
    pub static foil_mark: lv_image_dsc_t;
    pub static foil_icon_home: lv_image_dsc_t;
    pub static foil_icon_games: lv_image_dsc_t;
    pub static foil_icon_media: lv_image_dsc_t;
    pub static foil_icon_music: lv_image_dsc_t;
    pub static foil_icon_large: lv_image_dsc_t;
    pub static foil_icon_move: lv_image_dsc_t;
    pub static foil_icon_size: lv_image_dsc_t;
    pub static foil_icon_apps: lv_image_dsc_t;
    pub static foil_icon_search: lv_image_dsc_t;
    pub static foil_icon_calc: lv_image_dsc_t;
    pub static foil_icon_watch: lv_image_dsc_t;
    pub static foil_icon_timer: lv_image_dsc_t;
    pub static foil_icon_tomato: lv_image_dsc_t;
    pub static foil_icon_count: lv_image_dsc_t;
    pub static foil_icon_light: lv_image_dsc_t;
    pub static foil_icon_term: lv_image_dsc_t;
    pub static foil_icon_talk: lv_image_dsc_t;
    pub static foil_icon_chat: lv_image_dsc_t;
    pub static foil_icon_mic: lv_image_dsc_t;
    pub static foil_icon_keys: lv_image_dsc_t;
    pub static foil_icon_grid: lv_image_dsc_t;
    pub static foil_icon_save: lv_image_dsc_t;
    pub static foil_icon_slide: lv_image_dsc_t;
    pub static foil_icon_back: lv_image_dsc_t;
    pub static foil_icon_next: lv_image_dsc_t;
    pub static foil_icon_check: lv_image_dsc_t;
    pub static foil_icon_down: lv_image_dsc_t;
    pub static foil_icon_wifi: lv_image_dsc_t;
    pub static foil_icon_cut: lv_image_dsc_t;
    pub static foil_icon_signal: lv_image_dsc_t;
    pub static foil_icon_bolt: lv_image_dsc_t;
    pub static foil_icon_power: lv_image_dsc_t;
    pub static foil_icon_up: lv_image_dsc_t;
    pub static foil_icon_low: lv_image_dsc_t;
    pub static foil_icon_store: lv_image_dsc_t;
    pub static foil_icon_net: lv_image_dsc_t;
    pub static foil_icon_paint: lv_image_dsc_t;
    pub static foil_icon_sun: lv_image_dsc_t;
    pub static foil_icon_clock: lv_image_dsc_t;
    pub static foil_icon_pad: lv_image_dsc_t;
    pub static foil_icon_sound: lv_image_dsc_t;
    pub static foil_icon_link: lv_image_dsc_t;
    pub static foil_icon_box: lv_image_dsc_t;
    pub static foil_icon_aim: lv_image_dsc_t;
    pub static foil_icon_spin: lv_image_dsc_t;
    pub static foil_icon_info: lv_image_dsc_t;
    pub static foil_icon_blue: lv_image_dsc_t;
    pub static foil_icon_play: lv_image_dsc_t;
    pub static foil_icon_trash: lv_image_dsc_t;
    pub static foil_icon_leave: lv_image_dsc_t;
    pub static foil_icon_phone: lv_image_dsc_t;
    pub static foil_icon_again: lv_image_dsc_t;
    pub static foil_icon_stop: lv_image_dsc_t;
    pub static foil_icon_tap: lv_image_dsc_t;
    pub static foil_icon_bars: lv_image_dsc_t;
    pub static foil_icon_ring: lv_image_dsc_t;
    pub static foil_icon_begin: lv_image_dsc_t;
    pub static foil_icon_pick: lv_image_dsc_t;
    pub static foil_icon_view: lv_image_dsc_t;
    pub static foil_icon_globe: lv_image_dsc_t;
    pub static foil_icon_weave: lv_image_dsc_t;
    pub static foil_sys_gb: lv_image_dsc_t;
    pub static foil_sys_gbc: lv_image_dsc_t;
    pub static foil_sys_nes: lv_image_dsc_t;
    pub static foil_sys_w4: lv_image_dsc_t;
    pub static foil_sys_music: lv_image_dsc_t;
    pub static foil_sys_apps: lv_image_dsc_t;
    pub static foil_sys_gba: lv_image_dsc_t;
    pub static foil_sys_snes: lv_image_dsc_t;
    pub static foil_sys_sms: lv_image_dsc_t;
    pub static foil_sys_gg: lv_image_dsc_t;
    pub static foil_sys_pce: lv_image_dsc_t;
    pub static foil_sys_lynx: lv_image_dsc_t;
    pub static foil_icon_sky: lv_image_dsc_t;
    pub static foil_icon_star: lv_image_dsc_t;
    pub static foil_icon_note: lv_image_dsc_t;
    pub static foil_icon_wave: lv_image_dsc_t;
    pub static foil_icon_radio: lv_image_dsc_t;
    pub static foil_icon_todo: lv_image_dsc_t;
    pub static foil_icon_cal: lv_image_dsc_t;
    pub static foil_icon_alarm: lv_image_dsc_t;
    pub static foil_icon_world: lv_image_dsc_t;
    pub static foil_icon_dice: lv_image_dsc_t;
    pub static foil_icon_plus: lv_image_dsc_t;
    pub static foil_icon_moon: lv_image_dsc_t;
    pub static foil_icon_shop: lv_image_dsc_t;
    pub static foil_icon_open: lv_image_dsc_t;
    pub static foil_icon_warm: lv_image_dsc_t;
    pub static foil_icon_rain: lv_image_dsc_t;
    pub static foil_icon_drop: lv_image_dsc_t;
    pub static foil_icon_wind: lv_image_dsc_t;
    pub static foil_icon_house: lv_image_dsc_t;
    pub static foil_icon_lamp: lv_image_dsc_t;
    pub static foil_icon_cool: lv_image_dsc_t;
    pub static foil_icon_blind: lv_image_dsc_t;
    pub static foil_icon_plug: lv_image_dsc_t;
    pub static foil_icon_tv: lv_image_dsc_t;
    pub static foil_icon_lock: lv_image_dsc_t;
    pub static foil_icon_fan: lv_image_dsc_t;
    pub static foil_icon_robot: lv_image_dsc_t;
    pub static foil_icon_scene: lv_image_dsc_t;
    pub fn ui_font(size: core::ffi::c_int) -> *mut lv_font_t;
    pub fn ui_box(
        parent: *mut lv_obj_t,
        x: core::ffi::c_int,
        y: core::ffi::c_int,
        w: core::ffi::c_int,
        h: core::ffi::c_int,
        color: u32,
        radius: core::ffi::c_int,
    ) -> *mut lv_obj_t;
    pub fn ui_group(parent: *mut lv_obj_t, gap: core::ffi::c_int) -> *mut lv_obj_t;
    pub fn ui_text(
        parent: *mut lv_obj_t,
        words: *const core::ffi::c_char,
        font: *const lv_font_t,
        color: u32,
    ) -> *mut lv_obj_t;
    pub fn ui_icon(
        parent: *mut lv_obj_t,
        image: *const lv_image_dsc_t,
        color: u32,
    ) -> *mut lv_obj_t;
    pub fn ui_icon_duo(parent: *mut lv_obj_t, image: *const lv_image_dsc_t) -> *mut lv_obj_t;
    pub fn ui_press(o: *mut lv_obj_t, pressed_color: u32, action: *mut core::ffi::c_void);
    pub fn ui_shade(color: u32, keep: core::ffi::c_int) -> u32;
    pub fn ui_lead(image: *const lv_image_dsc_t);
    pub fn ui_word(en: *const core::ffi::c_char) -> *const core::ffi::c_char;
    pub fn ui_chip(
        parent: *mut lv_obj_t,
        words: *const core::ffi::c_char,
        ground: u32,
        color: u32,
    ) -> *mut lv_obj_t;
    pub fn ui_tile(
        parent: *mut lv_obj_t,
        game: *const foil_game_t,
        x: core::ffi::c_int,
        y: core::ffi::c_int,
        size: core::ffi::c_int,
        letter: core::ffi::c_int,
    ) -> *mut lv_obj_t;
    pub fn ui_picture(parent: *mut lv_obj_t, image: *const lv_image_dsc_t) -> *mut lv_obj_t;
    pub fn ui_tile_art(tile: *mut lv_obj_t, key: *const core::ffi::c_char) -> bool;
    pub fn ui_tile_color(name: *const core::ffi::c_char) -> u32;
    pub fn ui_battery(
        parent: *mut lv_obj_t,
        percent: core::ffi::c_int,
        charging: bool,
        color: u32,
    ) -> *mut lv_obj_t;
    pub fn ui_spinner(
        x: core::ffi::c_int,
        y: core::ffi::c_int,
        size: core::ffi::c_int,
    ) -> *mut lv_obj_t;
    pub fn ui_button_in(
        parent: *mut lv_obj_t,
        x: core::ffi::c_int,
        y: core::ffi::c_int,
        w: core::ffi::c_int,
        h: core::ffi::c_int,
        words: *const core::ffi::c_char,
        action: *mut core::ffi::c_void,
    ) -> *mut lv_obj_t;
    pub fn ui_size_words(bytes: u64, out: *mut core::ffi::c_char, size: core::ffi::c_int);
    pub fn ui_system_words(game: *const foil_game_t) -> *const core::ffi::c_char;
    pub fn ui_plays(file: *const core::ffi::c_char) -> bool;
    pub fn ui_is_like(game: *const foil_game_t, file: *const core::ffi::c_char) -> bool;
    pub fn ui_go(s: screen_t);
    pub fn ui_do(action: *mut core::ffi::c_void);
    pub fn ui_sleep();
    pub fn ui_again();
    pub fn ui_on_action(e: *mut lv_event_t);
    pub fn ui_now() -> screen_t;
    pub fn ui_moment(out: *mut ui_moment_t);
    pub fn ui_battery_now(charging: *mut bool) -> core::ffi::c_int;
    pub fn ui_frozen() -> bool;
    pub fn ui_item_pick(index: core::ffi::c_int);
    pub fn ui_storage_now(all: *mut u64, left: *mut u64);
    pub fn ui_face_name(which: core::ffi::c_int) -> *const core::ffi::c_char;
    pub fn ui_sky(sky: core::ffi::c_int, small: bool) -> *const lv_image_dsc_t;
    pub fn ui_sky_words(sky: core::ffi::c_int) -> *const core::ffi::c_char;
    pub fn ui_keys_begin(
        title: *const core::ffi::c_char,
        initial: *const core::ffi::c_char,
        done: ::core::option::Option<unsafe extern "C" fn(text: *const core::ffi::c_char)>,
    );
    pub fn ui_keys_begin_long(
        title: *const core::ffi::c_char,
        initial: *const core::ffi::c_char,
        done: ::core::option::Option<unsafe extern "C" fn(text: *const core::ffi::c_char)>,
    );
    pub fn ui_keys_english();
    pub fn ui_wifi_screen(head: *const core::ffi::c_char);
    pub fn ui_hub_screen();
    pub fn ui_pad_on_keys() -> bool;
    pub fn ui_pad_waits() -> core::ffi::c_int;
    pub fn ui_pad_key(n: core::ffi::c_int) -> *const core::ffi::c_char;
    pub fn ui_pad_key_now(n: core::ffi::c_int) -> *const core::ffi::c_char;
    pub fn ui_slide(
        o: *mut lv_obj_t,
        from: core::ffi::c_int,
        to: core::ffi::c_int,
        ms: core::ffi::c_int,
    );
    pub fn ui_slide_x(
        o: *mut lv_obj_t,
        from: core::ffi::c_int,
        to: core::ffi::c_int,
        ms: core::ffi::c_int,
    );
    pub fn ui_letter(
        pixels: *mut u16,
        side: core::ffi::c_int,
        name: *const core::ffi::c_char,
        color: u32,
        ink: u32,
    );
    pub fn ui_text_width(
        text: *const core::ffi::c_char,
        font: *const lv_font_t,
    ) -> core::ffi::c_int;
    pub fn ui_dot_shape() -> core::ffi::c_int;
    pub fn ui_play_game(index: core::ffi::c_int, waits: bool);
    pub fn ui_show_game(index: core::ffi::c_int);
    pub fn ui_tail(
        parent: *mut lv_obj_t,
        x: core::ffi::c_int,
        y: core::ffi::c_int,
        w: core::ffi::c_int,
        h: core::ffi::c_int,
        color: u32,
    ) -> *mut lv_obj_t;
    pub fn ui_canvas(
        parent: *mut lv_obj_t,
        pixels: *const u16,
        w: core::ffi::c_int,
        h: core::ffi::c_int,
    ) -> *mut lv_obj_t;
    pub fn ui_image_pixels(image: *const lv_image_dsc_t) -> *const u16;
    pub fn ui_head_back() -> bool;
    pub fn ui_look(o: *mut lv_obj_t, w: core::ffi::c_int, h: core::ffi::c_int) -> *mut u32;
    pub fn ui_look_rows(
        o: *mut lv_obj_t,
        pixels: *mut u32,
        w: core::ffi::c_int,
        h: core::ffi::c_int,
        from: core::ffi::c_int,
        rows: core::ffi::c_int,
    );
    pub fn ui_rows(
        parent: *mut lv_obj_t,
        w: core::ffi::c_int,
        h: core::ffi::c_int,
        draw: ui_rows_t,
        ctx: *const core::ffi::c_void,
    ) -> *mut lv_obj_t;
    pub fn ui_rows_cover(rows: *mut lv_obj_t);
    pub fn ui_spin(image: *mut lv_obj_t);
    pub fn ui_art_now(now: bool);
    pub fn ui_art_here(only: bool);
    pub fn ui_art_comes(in_: *const lv_obj_t) -> bool;
    pub fn ui_art_tick();
    pub fn ui_net_seen();
    pub fn ui_steady(key: *mut lv_obj_t);
    pub fn ui_code(
        parent: *mut lv_obj_t,
        data: *const core::ffi::c_char,
        size: core::ffi::c_int,
    ) -> *mut lv_obj_t;
    pub fn ui_note_latest() -> *const core::ffi::c_char;
    pub fn ui_todo_count(done: *mut core::ffi::c_int) -> core::ffi::c_int;
    pub fn ui_todo_item(index: core::ffi::c_int, done: *mut bool) -> *const core::ffi::c_char;
    pub fn ui_todo_tick(index: core::ffi::c_int);
    pub fn ui_timer_left(whole: *mut core::ffi::c_int, running: *mut bool) -> core::ffi::c_int;
    pub fn ui_timer_toggle();
    pub fn ui_world_minute(
        zone: core::ffi::c_int,
        name: *mut *const core::ffi::c_char,
    ) -> core::ffi::c_int;
    pub fn ui_month(days: *mut core::ffi::c_int) -> core::ffi::c_int;
    pub fn ui_since(when: i64, out: *mut core::ffi::c_char, size: usize);
    pub fn ui_turn();
    pub fn ui_push_watch(page: *mut lv_obj_t, top: core::ffi::c_int, foot: core::ffi::c_int);
    pub fn ui_push_tick();
    pub fn ui_sinks(key: *mut lv_obj_t);
    pub fn ui_app_playing() -> bool;
    pub fn ui_sheet(
        parent: *mut lv_obj_t,
        w: core::ffi::c_int,
        h: core::ffi::c_int,
        pixels: *mut *mut u16,
    ) -> *mut lv_obj_t;
    pub fn ui_home_dir() -> *const core::ffi::c_char;
    pub fn ui_year() -> core::ffi::c_int;
    pub fn ui_second() -> core::ffi::c_int;
    pub fn ui_face_font(which: core::ffi::c_int, size: core::ffi::c_int) -> *mut lv_font_t;
    pub fn ui_digit_box(
        font: *const lv_font_t,
        top: *mut core::ffi::c_int,
        tall: *mut core::ffi::c_int,
    );
    pub fn ui_app_setting() -> bool;
    pub fn ui_clock_wheel(
        on: *mut lv_obj_t,
        which: core::ffi::c_int,
        x: core::ffi::c_int,
        y: core::ffi::c_int,
        w: core::ffi::c_int,
        h: core::ffi::c_int,
    );
    pub fn ui_tab_piece(
        on: *mut lv_obj_t,
        ring: core::ffi::c_int,
        thick: core::ffi::c_int,
        from: core::ffi::c_int,
        to: core::ffi::c_int,
        color: u32,
    );
    pub fn ui_app_talking() -> bool;
    pub fn ui_app_housing() -> bool;
    pub fn ui_chat_open() -> bool;
    pub fn ui_chat_begin();
    pub fn ui_chat_speak();
    pub fn ui_detail_tool() -> bool;
    pub fn ui_played_tool() -> bool;
    pub static ui_app_calc: ui_app_t;
    pub static ui_app_watch: ui_app_t;
    pub static ui_app_timer: ui_app_t;
    pub static ui_app_pomo: ui_app_t;
    pub static ui_app_term: ui_app_t;
    pub static ui_app_chat: ui_app_t;
    pub static ui_app_weather: ui_app_t;
    pub static ui_app_note: ui_app_t;
    pub static ui_app_rec: ui_app_t;
    pub static ui_app_todo: ui_app_t;
    pub static ui_app_days: ui_app_t;
    pub static ui_app_alarm: ui_app_t;
    pub static ui_app_world: ui_app_t;
    pub static ui_app_dice: ui_app_t;
    pub static ui_app_music: ui_app_t;
    pub static ui_app_news: ui_app_t;
    pub static ui_app_paint: ui_app_t;
    pub static ui_app_piano: ui_app_t;
    pub static ui_app_radio: ui_app_t;
    pub static ui_app_house: ui_app_t;
    pub fn ui_own_show(index: core::ffi::c_int);
    pub fn ui_news_any() -> bool;
    pub fn ui_app_show(app: *const ui_app_t);
    pub fn ui_lit() -> core::ffi::c_int;
    pub fn ui_art_words(kind: core::ffi::c_int) -> *const ui_art_words_t;
    pub fn ui_art_paint(kind: core::ffi::c_int, dots: *mut u16, seconds: f32);
    pub static foil_cities: [foil_city_t; 12usize];
    pub fn foil_weather(out: *mut foil_weather_t) -> bool;
    pub fn foil_weather_seen() -> core::ffi::c_int;
    pub fn foil_weather_drop();
    pub fn foil_widget_here(n: core::ffi::c_int) -> bool;
    pub fn foil_widget_name(n: core::ffi::c_int) -> *const core::ffi::c_char;
    pub fn foil_widget_game(n: core::ffi::c_int) -> core::ffi::c_int;
    pub fn foil_widget_size(n: core::ffi::c_int, w: core::ffi::c_int, h: core::ffi::c_int);
    pub fn foil_widget_look(n: core::ffi::c_int) -> u32;
    pub fn foil_widget_picture(
        n: core::ffi::c_int,
        px: *mut u16,
        w: core::ffi::c_int,
        h: core::ffi::c_int,
    ) -> bool;
    pub fn foil_widget_failed(n: core::ffi::c_int) -> bool;
    pub fn foil_widget_opens(file: *const core::ffi::c_char);
    pub fn foil_carry_percent() -> core::ffi::c_int;
    pub fn foil_carry_is(file: *const core::ffi::c_char) -> bool;
}
