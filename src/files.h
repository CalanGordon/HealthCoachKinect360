// Whole files beside the .xex. xsdk writes a line in the log for every open that fails, so reading asks first whether
// the file is there. No xsdk call in it.

#ifndef APP_FILES_H
#define APP_FILES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

enum {
	// The longest path taken, with its end.
	FILES_PATH_MAX = 128,
};

bool files_there(const char *path);
// A whole file of 1 to max_bytes bytes, from malloc, or NULL: it isn't there, is empty or larger, or can't be read.
uint8_t *files_read(const char *path, size_t max_bytes, size_t *size_bytes);
// Writes a whole file as path with ".part" after it, then renames that to path, so a file cut short is never read as a
// whole one. False if it wasn't kept.
bool files_keep(const char *path, const void *bytes, size_t size_bytes);
// Flushes a file to the disk and closes it; whether all that was written to it got there.
bool files_finish(FILE *file);
// Copies a file by way of "<to>.part"; false if `to` isn't a whole copy.
bool files_copy(const char *from, const char *to);

#endif
