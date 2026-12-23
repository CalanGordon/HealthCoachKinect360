// A new build that arrives over the live link: written beside the running one, checked against the size and the
// SHA-256 it was announced with, and put in its place. xsdk's own store updates itself this way while it runs
// (xsdk:docs/HARDWARE.md, "Launching, and the store updating itself, milestone 63"). The build that was running stays
// as previous.xex, for the guard to go back to (src/guard_watch.h).

#ifndef APP_UPDATE_H
#define APP_UPDATE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "sha256.h"

enum {
	UPDATE_BYTES_MIN = 64 * 1024,
	UPDATE_BYTES_MAX = 48 * 1024 * 1024,
};

typedef struct {
	FILE *file;
	Sha256 hash;
	char want[SHA256_HEX];
	uint32_t want_bytes;
	uint32_t got_bytes;
	uint8_t first[4];
} Update;

// NULL, or why it can't be taken.
const char *update_begin(Update *update, uint32_t bytes, const char *sha256);
const char *update_add(Update *update, const void *bytes, size_t count);
// Checks the whole and puts it in place; NULL, or why not. `image` is then the .xex to launch, and `kept` whether the
// running build was kept to go back to.
const char *update_finish(Update *update, const char **image, bool *kept);
void update_abandon(Update *update);

#endif
