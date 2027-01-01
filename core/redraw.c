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
