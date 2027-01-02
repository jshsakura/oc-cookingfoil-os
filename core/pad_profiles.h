#pragma once
#include <stdbool.h>
#include <stddef.h>
#include "../tools/foil/pad_profile.h"

void profiles_connect(int bus, const void *key, size_t size, const void *extra, size_t count, const char *name, bool shared);
void profiles_disconnect(int bus);
void profiles_input(int bus, uint32_t raw);
uint32_t profiles_apply(int bus, uint32_t fallback);
unsigned profiles_deadzone(int bus);
void profiles_tick(void);
void profiles_game(const char *game);
int profiles_scoped(int op, foil_profile_t *p, const char *game);
void profiles_editing(bool on);
int profiles_request(int op, foil_profile_t *data);
bool profiles_trusted(const uint8_t *program, size_t size);
bool viewer_trusted(const uint8_t *program, size_t size);
