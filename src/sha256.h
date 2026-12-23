// SHA-256 (FIPS 180-4), for the live link's sign-in and for checking a build that arrives over it.

#ifndef APP_SHA256_H
#define APP_SHA256_H

#include <stddef.h>
#include <stdint.h>

enum {
	SHA256_BYTES = 32,
	SHA256_BLOCK = 64,
	// The digest in lower-case hex, with its zero.
	SHA256_HEX = 65,
};

typedef struct {
	uint32_t state[8];
	uint64_t bytes;
	uint8_t block[SHA256_BLOCK];
	uint32_t used;
} Sha256;

void sha256_start(Sha256 *hash);
void sha256_add(Sha256 *hash, const void *bytes, size_t count);
void sha256_end(Sha256 *hash, char hex[SHA256_HEX]);

#endif
