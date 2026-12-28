/*
 * Just enough JSON to read the hub's answers, in place and without allocating. A value
 * is a pointer to its first character inside the text; NULL means it is not there.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

const char *foil_json_member(const char *object, const char *key);
const char *foil_json_first(const char *array);
const char *foil_json_next(const char *element);
/* The bytes of the value as it stands in the text, 0 when it does not end. */
size_t foil_json_size(const char *value);
/* False, and "" in out, when the value is not a string. A long one is cut between characters. */
bool foil_json_string(const char *value, char *out, size_t size);
long long foil_json_number(const char *value);
bool foil_json_true(const char *value);
