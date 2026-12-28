/* News among the apps. Only the tablet has it; its pages are in rust/tablet/src/news.rs. */
#ifdef FOIL_TABLET

#include "ui_kit.h"

const ui_app_t ui_app_news = {.image = &foil_icon_world, .name = "News", .screen = ui_tab_news, .key = ui_tab_news_key,
    .tick = ui_tab_news_tick, .back = ui_tab_news_back};

#endif
