/* What a plugin is: a shared library with these two functions. */
#ifndef EFFECT_EFFECT_H
#define EFFECT_EFFECT_H

#include <stddef.h>

#ifdef _WIN32
#define EFFECT_EXPORT __declspec(dllexport)
#else
#define EFFECT_EXPORT __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

EFFECT_EXPORT const char* effect_name(void);

/* Writes the changed text to `out`, which has room for `size` characters and the zero at the end. */
EFFECT_EXPORT void effect_apply(const char* text, char* out, size_t size);

#ifdef __cplusplus
}
#endif

#endif
