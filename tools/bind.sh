#!/bin/sh
# Writes rust/tablet/src/c.rs, the C declarations the tablet's screens use, from the headers themselves.
# Run it after a change to one of them. Needs bindgen (cargo install bindgen-cli) and tools/fetch.sh.
# LVGL=<checkout> BINDGEN=<program> sh tools/bind.sh
set -e
cd "$(dirname "$0")/.."
out=${1:-rust/tablet/src/c.rs}
[ $# -gt 0 ] && shift
names='ui|UI_HEAD_BACK|ui_(head_back|look|look_rows|rows|rows_cover|steady|spin|art_now|art_here|art_comes|art_tick|net_seen)|lv_obj_get_scroll_x|lv_obj_set_style_translate_y|ui_app_setting|lv_display_enable_invalidation|ui_(dot_shape|accent|accent_down|letter|text_width|home_dir|lit|sheet|year|second|play_game|show_game|on_action|box|group|text|icon|icon_duo|press|shade|font|word|chip|tile|tile_art|tile_color|picture|sky|tail|slide|slide_x|canvas|image_pixels|turn|code|note_latest|todo_(count|item|tick)|timer_(left|toggle)|world_minute|month|since|keys_english|item_pick|battery|spinner|battery_now|lead|button_in'
names="$names|clock_wheel|face_font|digit_box|code|storage_now|size_words|system_words|is_like|plays|go|do|sleep|sky_words|again|now|moment|frozen|keys_begin|keys_begin_long|wifi_screen|hub_screen|app_show|app_talking|chat_open|chat_begin|chat_speak|push_watch|push_tick|app_playing|app_housing|at_place|newer|on_card|page_card|sinks|tab_piece)|LV_TEXT_ALIGN_CENTER|foil_weather_drop|ui_app_(house|weather|chat|note|todo|timer|days|music|news|world|alarm|dice|calc|pomo|watch|rec|term|paint|piano|radio)"
names="$names|foil_(net_use|chime|text_20|word_20|mark|icon_[a-z]+|sys_[a-z0-9]+|games|game_count|tool_count|settings|settings_save|cities|weather|weather_seen|art_arrivals|shrink_done|wifi_state|wifi_name|hub_state|game_has_save|play_state|play_picture)"
names="$names|foil_(art|carry_(percent|is)|store_(app_newer|next_newer|item|getting|progress|open|shelf|order|system|query|state|count|total|repair|refresh)|hub_error|art_(want|has)|about_(open|read|seen)|read_file|write_file|write_apart|big_free|big_alloc)|ui_item_place|port_card|port_(data_dir|brightness|revealing|glass_hold|glass_free|both)|CHIME_[A-Z]+|FOIL_ART_SIDE|foil_banner(_parts)?|BANNER_[A-Z]+|foil_hub_address"
names="$names|foil_(feed|story|row|widget)[a-z_]*|FOIL_(FEED|ROW)[A-Z_]*|foil_music_[a-z_]+|foil_radio_[a-z]+|foil_station(_count)?|FOIL_DIAL_[A-Z]+|foil_gif[a-z_]*|foil_share[a-z_]*|foil_ha_[a-z_]+|FOIL_(HA|SHARE)_[A-Z]+|foil_chime_step|foil_own_[a-z]+|foil_photo_?[a-z]*|FOIL_OWN_[A-Z]+|ui_own_show|FOIL_(SLEEVE|LABEL|MUSIC_[A-Z]+)"
names="$names|FOIL_KIND_SONG|port_pad_[a-z]+|PORT_PAD_[A-Z]+|UI_PAD_[A-Z]+|UI_CLOCK_[A-Z_]+|ui_art_(paint|words)|ui_face_name|UI_FACE_ART|ART_SKY"
names="$names|LV_SCROLL_SNAP_START|lv_(image_set_rotation|color_hex|font_get_line_height|image_create|image_set_src|image_set_scale|image_get_src_width|image_get_src_height|image_set_inner_align|label_set_text|label_set_long_mode)"
names="$names|lv_(tick_get|event_get_target|event_get_code|event_get_user_data|indev_active|indev_get_vect|indev_get_point|indev_get_next|indev_get_state|indev_wait_release)"
names="$names|lv_obj_(update_layout|get_width|get_height|get_coords|invalidate|invalidate_area|set_width|set_scroll_dir|set_scrollbar_mode|get_scroll_y|get_scroll_bottom|scroll_to_y|scroll_to_x|scroll_by|set_scroll_snap_x|set_scroll_snap_y|set_style_(text_line_space|pad_bottom))"
names="$names|ui_news_any|ui_(detail|played)_tool|ui_pad_(on_keys|waits|key|key_now)"
names="$names|lv_display_get_(horizontal|vertical)_resolution"
names="$names|lv_obj_(align|center|set_pos|set_size|set_x|set_height|add_flag|has_flag|remove_flag|add_event_cb|set_ext_click_area|move_to_index|get_index"
names="$names|delete|get_child|get_child_count|get_parent|get_x_aligned|get_y_aligned|get_style_prop"
names="$names|set_style_(text_align|bg_color|bg_opa|pad_left|pad_right|radius|text_color|image_recolor|border_color|border_width|border_post))"
${BINDGEN:-bindgen} rust/tablet/c.h -o "$out" --use-core --no-layout-tests --no-doc-comments --no-prepend-enum-name \
  --default-enum-style consts --merge-extern-blocks --no-recursive-allowlist --disable-header-comment --ctypes-prefix core::ffi --rust-target 1.82 \
  --allowlist-function "$names" --allowlist-var "$names" --allowlist-item 'ui_rows_t|ui_art_words_t|ui_clock_t|ui_clock_said_t|ui_set_t|ui_disk_t|ui_disk_part_t|port_card_t|foil_chime_t|foil_weather_day_t|foil_weather_hour_t|lv_text_align_t|foil_own_(state_t|field_t)|foil_(ha_state_t|ha_thing_t|ha_kind_t|part_t|feed_t|feed_state_t|story_t|row_t|song_t|music_now_t|station_t|radio_now_t)|ui_t|theme_t|ui_moment_t|port_pad_state_t|foil_(game_t|settings_t|weather_t|weather_t__.*|city_t|sky_t|store_item_t|store_state_t|order_t|kind_t|about_t|wifi_state_t|hub_state_t|play_state_t)|screen_t|lv_(anim_enable_t|result_t|area_t|color_t|point_t|style_value_t|event_code_t|event_cb_t|align_t|part_t|style_prop_t|opa_t|style_selector_t|indev_state_t|obj_flag_t|image_align_t|label_long_mode_t|dir_t|scrollbar_mode_t|scroll_snap_t)|_lv_style_id_t|_bindgen_ty_[0-9]+' \
  --raw-line 'use core::ffi::c_void;' \
  --raw-line '/* Only ever pointed at. */' \
  --raw-line 'pub type lv_obj_t = c_void; pub type lv_event_t = c_void; pub type lv_font_t = c_void; pub type lv_indev_t = c_void;' \
  --raw-line 'pub type lv_display_t = c_void; pub type lv_image_dsc_t = c_void; pub type ui_app_t = c_void; pub type lv_event_dsc_t = c_void;' \
  -- -I core -I ports/host -I "${LVGL:-.deps/lvgl}" -I "$(gcc -print-file-name=include)" -DLV_CONF_INCLUDE_SIMPLE -DFOIL_TABLET=1 "$@"
