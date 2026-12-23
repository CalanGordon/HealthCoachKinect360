#include "update.h"

#include <errno.h>
#include <string.h>

#include "app_log.h"
#include "files.h"
#include "guard_watch.h"

static const char PART[] = "update.part";
// Where a build goes if the console won't have the running one replaced; it puts itself in place once it settles.
static const char NEXT_IMAGE[] = "next.xex";

const char *update_begin(Update *update, uint32_t bytes, const char *sha256)
{
	memset(update, 0, sizeof *update);
	if (bytes < UPDATE_BYTES_MIN || bytes > UPDATE_BYTES_MAX)
		return "the size isn't one a build can have";
	if (strlen(sha256) != SHA256_HEX - 1 || strspn(sha256, "0123456789abcdef") != SHA256_HEX - 1)
		return "sha256 must be 64 hex digits in lower case";
	memcpy(update->want, sha256, SHA256_HEX);
	update->want_bytes = bytes;
	update->file = fopen(PART, "wb");
	if (!update->file) {
		app_log("update: fopen(%s) failed: errno %d", PART, errno);
		return "couldn't make a file beside the app";
	}
	sha256_start(&update->hash);
	return NULL;
}

const char *update_add(Update *update, const void *bytes, size_t count)
{
	if (count > update->want_bytes - update->got_bytes)
		return "more bytes than announced";
	for (size_t i = 0; i < count && update->got_bytes + i < sizeof update->first; i++)
		update->first[update->got_bytes + i] = ((const uint8_t *)bytes)[i];
	sha256_add(&update->hash, bytes, count);
	if (fwrite(bytes, 1, count, update->file) != count)
		return "couldn't write to the disk";
	update->got_bytes += (uint32_t)count;
	return NULL;
}

void update_abandon(Update *update)
{
	if (update->file)
		(void)fclose(update->file);
	update->file = NULL;
	if (files_there(PART))
		(void)remove(PART);
}

const char *update_finish(Update *update, const char **image, bool *kept)
{
	const bool written = files_finish(update->file);
	update->file = NULL;
	char have[SHA256_HEX];
	sha256_end(&update->hash, have);
	const char *wrong = NULL;
	if (!written)
		wrong = "couldn't write to the disk";
	else if (update->got_bytes != update->want_bytes)
		wrong = "fewer bytes than announced";
	else if (memcmp(have, update->want, SHA256_HEX) != 0)
		wrong = "the SHA-256 is another";
	else if (memcmp(update->first, "XEX2", 4) != 0)
		wrong = "it is no .xex";
	if (wrong) {
		update_abandon(update);
		return wrong;
	}
	// Kept to go back to: the running build, unless it is itself still being tried, or is the kept one already.
	GuardCounts counts;
	guard_counts(&counts);
	const char *const running = guard_image();
	*kept = strcmp(running, GUARD_PREVIOUS_IMAGE) == 0;
	if (!*kept && !counts.on_trial)
		*kept = files_copy(running, GUARD_PREVIOUS_IMAGE);
	else if (!*kept)
		*kept = files_there(GUARD_PREVIOUS_IMAGE);
	*image = GUARD_IMAGE;
	if (rename(PART, GUARD_IMAGE) != 0) {
		app_log("update: %s couldn't take %s's place: errno %d; it goes in as %s", PART, GUARD_IMAGE, errno, NEXT_IMAGE);
		*image = NEXT_IMAGE;
		if (strcmp(running, NEXT_IMAGE) == 0 || rename(PART, NEXT_IMAGE) != 0) {
			update_abandon(update);
			return "couldn't put it in place";
		}
	}
	app_log("update: %u bytes with the right SHA-256 are in place as %s; the running build %s", (unsigned)update->got_bytes,
		*image, *kept ? "is kept as " GUARD_PREVIOUS_IMAGE : "couldn't be kept");
	return NULL;
}
