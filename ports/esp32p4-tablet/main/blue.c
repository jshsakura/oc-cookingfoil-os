/* Bluetooth is on the radio's own chip and not reached yet, so the board says it has none. */
#include "port_blue.h"

bool port_blue_has(void) { return false; }
const char *port_blue_name(void) { return "CookingFoil"; }
bool port_blue_paired(void) { return false; }
void port_blue_forget(void) {}
bool port_blue_begin(bool pairing) { (void) pairing; return false; }
void port_blue_end(void) {}
bool port_blue_on(void) { return false; }
bool port_blue_time(port_blue_time_t *out) { (void) out; return false; }
