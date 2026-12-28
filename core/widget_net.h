/* The requests of widgets, one after another on a thread of their own. */
#pragma once

/* Lets widgets reach the network (foil_app_net()). Safe to call again. */
void foil_widget_net_start(void);
#include "foil_app.h"
/* The same for the system's own widgets (own.h). */
const foil_app_net_t *foil_widget_net(void);
