#include "lvgl.h"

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
