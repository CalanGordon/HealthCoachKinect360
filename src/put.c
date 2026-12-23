#include "put.h"

#include <stdarg.h>
#include <stdio.h>

static size_t kept(int written, size_t bytes)
{
	if (written < 0 || bytes == 0)
		return 0;
	return (size_t)written < bytes ? (size_t)written : bytes - 1;
}

size_t put(char *text, size_t bytes, const char *format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	const int written = vsnprintf(text, bytes, format, arguments);
	va_end(arguments);
	return kept(written, bytes);
}

size_t put_more(char *text, size_t bytes, size_t used, const char *format, ...)
{
	if (used >= bytes)
		return used;
	va_list arguments;
	va_start(arguments, format);
	const int written = vsnprintf(text + used, bytes - used, format, arguments);
	va_end(arguments);
	return used + kept(written, bytes - used);
}
