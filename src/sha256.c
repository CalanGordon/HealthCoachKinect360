#include "sha256.h"

#include <string.h>

static const uint32_t K[64] = {
	0x428A2F98, 0x71374491, 0xB5C0FBCF, 0xE9B5DBA5, 0x3956C25B, 0x59F111F1, 0x923F82A4, 0xAB1C5ED5,
	0xD807AA98, 0x12835B01, 0x243185BE, 0x550C7DC3, 0x72BE5D74, 0x80DEB1FE, 0x9BDC06A7, 0xC19BF174,
	0xE49B69C1, 0xEFBE4786, 0x0FC19DC6, 0x240CA1CC, 0x2DE92C6F, 0x4A7484AA, 0x5CB0A9DC, 0x76F988DA,
	0x983E5152, 0xA831C66D, 0xB00327C8, 0xBF597FC7, 0xC6E00BF3, 0xD5A79147, 0x06CA6351, 0x14292967,
	0x27B70A85, 0x2E1B2138, 0x4D2C6DFC, 0x53380D13, 0x650A7354, 0x766A0ABB, 0x81C2C92E, 0x92722C85,
	0xA2BFE8A1, 0xA81A664B, 0xC24B8B70, 0xC76C51A3, 0xD192E819, 0xD6990624, 0xF40E3585, 0x106AA070,
	0x19A4C116, 0x1E376C08, 0x2748774C, 0x34B0BCB5, 0x391C0CB3, 0x4ED8AA4A, 0x5B9CCA4F, 0x682E6FF3,
	0x748F82EE, 0x78A5636F, 0x84C87814, 0x8CC70208, 0x90BEFFFA, 0xA4506CEB, 0xBEF9A3F7, 0xC67178F2,
};

static uint32_t turn(uint32_t value, uint32_t by)
{
	return value >> by | value << (32 - by);
}

static void take_block(Sha256 *hash, const uint8_t *block)
{
	uint32_t w[64];
	for (uint32_t i = 0; i < 16; i++)
		w[i] = (uint32_t)block[i * 4] << 24 | (uint32_t)block[i * 4 + 1] << 16 | (uint32_t)block[i * 4 + 2] << 8 |
			block[i * 4 + 3];
	for (uint32_t i = 16; i < 64; i++) {
		const uint32_t s0 = turn(w[i - 15], 7) ^ turn(w[i - 15], 18) ^ w[i - 15] >> 3;
		const uint32_t s1 = turn(w[i - 2], 17) ^ turn(w[i - 2], 19) ^ w[i - 2] >> 10;
		w[i] = w[i - 16] + s0 + w[i - 7] + s1;
	}
	uint32_t s[8];
	memcpy(s, hash->state, sizeof s);
	for (uint32_t i = 0; i < 64; i++) {
		const uint32_t s1 = turn(s[4], 6) ^ turn(s[4], 11) ^ turn(s[4], 25);
		const uint32_t choose = (s[4] & s[5]) ^ (~s[4] & s[6]);
		const uint32_t first = s[7] + s1 + choose + K[i] + w[i];
		const uint32_t s0 = turn(s[0], 2) ^ turn(s[0], 13) ^ turn(s[0], 22);
		const uint32_t second = s0 + ((s[0] & s[1]) ^ (s[0] & s[2]) ^ (s[1] & s[2]));
		s[7] = s[6];
		s[6] = s[5];
		s[5] = s[4];
		s[4] = s[3] + first;
		s[3] = s[2];
		s[2] = s[1];
		s[1] = s[0];
		s[0] = first + second;
	}
	for (uint32_t i = 0; i < 8; i++)
		hash->state[i] += s[i];
}

void sha256_start(Sha256 *hash)
{
	*hash = (Sha256){ .state = { 0x6A09E667, 0xBB67AE85, 0x3C6EF372, 0xA54FF53A, 0x510E527F, 0x9B05688C, 0x1F83D9AB,
						  0x5BE0CD19 } };
}

void sha256_add(Sha256 *hash, const void *bytes, size_t count)
{
	const uint8_t *at = bytes;
	hash->bytes += count;
	while (count > 0) {
		if (hash->used == 0 && count >= SHA256_BLOCK) {
			take_block(hash, at);
			at += SHA256_BLOCK;
			count -= SHA256_BLOCK;
			continue;
		}
		size_t part = SHA256_BLOCK - hash->used;
		if (part > count)
			part = count;
		memcpy(hash->block + hash->used, at, part);
		hash->used += (uint32_t)part;
		at += part;
		count -= part;
		if (hash->used == SHA256_BLOCK) {
			take_block(hash, hash->block);
			hash->used = 0;
		}
	}
}

void sha256_end(Sha256 *hash, char hex[SHA256_HEX])
{
	const uint64_t bits = hash->bytes * 8;
	static const uint8_t padding[SHA256_BLOCK] = { 0x80 };
	const uint32_t to_length = hash->used < 56 ? 56 - hash->used : 120 - hash->used;
	sha256_add(hash, padding, to_length);
	uint8_t length[8];
	for (uint32_t i = 0; i < 8; i++)
		length[i] = (uint8_t)(bits >> (56 - 8 * i));
	sha256_add(hash, length, sizeof length);
	static const char digits[] = "0123456789abcdef";
	for (uint32_t i = 0; i < SHA256_BYTES; i++) {
		const uint32_t byte = hash->state[i / 4] >> (24 - 8 * (i % 4)) & 0xFF;
		hex[i * 2] = digits[byte >> 4];
		hex[i * 2 + 1] = digits[byte & 15];
	}
	hex[SHA256_HEX - 1] = 0;
}
