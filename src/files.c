#include "files.h"

#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "put.h"

enum { COPY_BYTES = 64 * 1024 };

bool files_there(const char *path)
{
	struct stat info;
	return stat(path, &info) == 0;
}

uint8_t *files_read(const char *path, size_t max_bytes, size_t *size_bytes)
{
	if (!files_there(path))
		return NULL;
	FILE *const file = fopen(path, "rb");
	if (!file)
		return NULL;
	uint8_t *bytes = NULL;
	if (fseek(file, 0, SEEK_END) == 0) {
		const long size = ftell(file);
		if (size > 0 && (size_t)size <= max_bytes && fseek(file, 0, SEEK_SET) == 0) {
			bytes = malloc((size_t)size);
			if (bytes && fread(bytes, 1, (size_t)size, file) != (size_t)size) {
				free(bytes);
				bytes = NULL;
			}
			*size_bytes = (size_t)size;
		}
	}
	(void)fclose(file);
	return bytes;
}

bool files_finish(FILE *file)
{
	bool good = !ferror(file);
	good = fflush(file) == 0 && good;
	good = fsync(fileno(file)) == 0 && good;
	return fclose(file) == 0 && good;
}

static bool part_name(char part[FILES_PATH_MAX + 8], const char *path)
{
	if (strlen(path) >= FILES_PATH_MAX)
		return false;
	(void)put(part, FILES_PATH_MAX + 8, "%s.part", path);
	return true;
}

bool files_keep(const char *path, const void *bytes, size_t size_bytes)
{
	char part[FILES_PATH_MAX + 8];
	if (!part_name(part, path))
		return false;
	FILE *const file = fopen(part, "wb");
	if (!file)
		return false;
	const bool whole = fwrite(bytes, 1, size_bytes, file) == size_bytes;
	const bool kept = files_finish(file) && whole && rename(part, path) == 0;
	if (!kept && files_there(part))
		(void)remove(part);
	return kept;
}

bool files_copy(const char *from, const char *to)
{
	char part[FILES_PATH_MAX + 8];
	if (!files_there(from) || !part_name(part, to))
		return false;
	uint8_t *const buffer = malloc(COPY_BYTES);
	FILE *const in = buffer ? fopen(from, "rb") : NULL;
	FILE *const out = in ? fopen(part, "wb") : NULL;
	bool good = out != NULL;
	size_t got = 0;
	while (good && (got = fread(buffer, 1, COPY_BYTES, in)) > 0)
		good = fwrite(buffer, 1, got, out) == got;
	good = good && !ferror(in);
	if (out)
		good = files_finish(out) && good;
	if (in)
		(void)fclose(in);
	free(buffer);
	good = good && rename(part, to) == 0;
	if (!good && files_there(part))
		(void)remove(part);
	return good;
}
