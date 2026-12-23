// Text into a buffer that always ends in a zero, cut where it doesn't fit. snprintf through a va_list, so GCC's
// truncation warnings, errors here, have nothing to measure.

#ifndef APP_PUT_H
#define APP_PUT_H

#include <stddef.h>

// The length kept, without the zero.
size_t put(char *text, size_t bytes, const char *format, ...) __attribute__((format(printf, 3, 4)));
// The same after the first `used` characters; returns the whole length.
size_t put_more(char *text, size_t bytes, size_t used, const char *format, ...) __attribute__((format(printf, 4, 5)));

#endif
