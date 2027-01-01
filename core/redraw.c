#include "lvgl.h"
#include "src/core/lv_obj_private.h"

/* LVGL asks for a redraw on every change of size or style, and walks every handler the display has
 * to do it. A page being built has one for each label, so the cost grew with the square of the page.
 * Nobody but LVGL's own handler listens, and all it does is wake the redraw timer. */
lv_result_t __real_lv_display_send_event(lv_display_t *display, lv_event_code_t code, void *param);
lv_result_t __wrap_lv_display_send_event(lv_display_t *display, lv_event_code_t code, void *param);

lv_result_t __wrap_lv_display_send_event(lv_display_t *display, lv_event_code_t code, void *param) {
  if (code != LV_EVENT_REFR_REQUEST || !display) return __real_lv_display_send_event(display, code, param);
  lv_timer_t *timer = lv_display_get_refr_timer(display);
  if (timer) lv_timer_resume(timer);
  return LV_RESULT_OK;
}

/* Scaling a picture lays the whole page out first, to know what to paint over. One that has no size yet is not on the
 * glass, and made smaller it needs no room beyond its own: it is laid out once, with the page it stands on. */
void __real_lv_image_set_scale(lv_obj_t *image, uint32_t scale);
void __wrap_lv_image_set_scale(lv_obj_t *image, uint32_t scale);
void __real_lv_obj_update_layout(const lv_obj_t *of);
void __wrap_lv_obj_update_layout(const lv_obj_t *of);
static bool no_layout;

void __wrap_lv_obj_update_layout(const lv_obj_t *of) {
  if (!no_layout) __real_lv_obj_update_layout(of);
}

void __wrap_lv_image_set_scale(lv_obj_t *image, uint32_t scale) {
  no_layout = scale <= LV_SCALE_NONE && !lv_obj_get_width(image) && !lv_image_get_rotation(image);
  __real_lv_image_set_scale(image, scale);
  no_layout = false;
}

/* After every change LVGL looks through the whole page for something blurred or with a drop shadow over it. Nothing of
 * ours has either: lv_obj_pos.c, and only that, is built to call this in place of lv_obj_tree_walk. Whoever wants a
 * blur takes the name out of the CMakeLists.txt of every port. */
void foil_no_blur(lv_obj_t *from, lv_obj_tree_walk_cb_t look, void *data);
void foil_no_blur(lv_obj_t *from, lv_obj_tree_walk_cb_t look, void *data) {
  (void) from, (void) look, (void) data;
}

/* What is not pushed anywhere cannot be pushed too far, and finding that out looks at every child. */
void __real_lv_obj_readjust_scroll(lv_obj_t *of, lv_anim_enable_t anim);
void __wrap_lv_obj_readjust_scroll(lv_obj_t *of, lv_anim_enable_t anim);

void __wrap_lv_obj_readjust_scroll(lv_obj_t *of, lv_anim_enable_t anim) {
  if (lv_obj_get_scroll_x(of) || lv_obj_get_scroll_y(of)) __real_lv_obj_readjust_scroll(of, anim);
}

/* All it does is ask for a redraw, after it measured the page for it. */
void __real_lv_obj_scrollbar_invalidate(lv_obj_t *of);
void __wrap_lv_obj_scrollbar_invalidate(lv_obj_t *of);

void __wrap_lv_obj_scrollbar_invalidate(lv_obj_t *of) {
  if (lv_display_is_invalidation_enabled(NULL)) __real_lv_obj_scrollbar_invalidate(of);
}

lv_style_value_t __real_lv_obj_get_style_prop(const lv_obj_t *of, lv_part_t part, lv_style_prop_t what);
lv_style_value_t __wrap_lv_obj_get_style_prop(const lv_obj_t *of, lv_part_t part, lv_style_prop_t what);

/* A quarter of the work of a page is asking for the looks of its parts, and most of them were never given the one that
 * is asked for. Those are answered here with the usual one; the others as before. */
lv_style_value_t __wrap_lv_obj_get_style_prop(const lv_obj_t *of, lv_part_t part, lv_style_prop_t what) {
#if LV_OBJ_STYLE_CACHE
  enum { PROPS = LV_STYLE_LAST_BUILT_IN_PROP + 1 };
  static lv_style_value_t usual[PROPS];
  static uint8_t known[PROPS]; /* 1: none of its own means the usual one, 2: it may be its parent's or its kind's */
  /* The bits are those of STYLE_PROP_SHIFTED in lv_obj_style.c. */
  if (part == LV_PART_MAIN && what < PROPS && !(of->style_main_prop_is_set & (uint32_t) 1 << (what >> 3))) {
    if (!known[what]) {
      const bool asks_on = lv_style_prop_has_flag(what, LV_STYLE_PROP_FLAG_INHERITABLE) || what == LV_STYLE_WIDTH || what == LV_STYLE_HEIGHT;
      usual[what] = lv_style_prop_get_default(what);
      known[what] = asks_on ? 2 : 1;
    }
    if (known[what] == 1) return usual[what];
  }
#endif
  return __real_lv_obj_get_style_prop(of, part, what);
}
