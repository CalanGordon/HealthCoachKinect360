// What the live link says and how it tells who is asking, with no xsdk call in it, so GitHub's machine tests it
// (tests/host_test.c): one HTTP/1.1 request's head, and Digest sign-in with SHA-256 (RFC 7616), which macOS's own curl
// speaks. The key never crosses the network; each sign-in answers a number the console made up, once; and what it
// signs is the whole address asked for, so a build's size and SHA-256, which stand in the address, can't be changed on
// the way.

#ifndef APP_LINK_PROTO_H
#define APP_LINK_PROTO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
	LINK_HEAD_MAX = 4096,
	LINK_TARGET_MAX = 768,
	LINK_PATH_MAX = 48,
	LINK_AUTHORIZATION_MAX = 1536,
	// A nonce is 24 random bytes in hex.
	LINK_NONCE_BYTES = 24,
	LINK_NONCE_TEXT = LINK_NONCE_BYTES * 2 + 1,
	LINK_NONCES = 16,
	LINK_KEY_MIN = 32,
	LINK_KEY_MAX = 129,
};

// A nonce is good this long, seconds: curl uses one at once.
#define LINK_NONCE_SECONDS 60.0

typedef struct {
	char method[8];
	// As sent, and its part before the question mark.
	char target[LINK_TARGET_MAX];
	char path[LINK_PATH_MAX];
	char authorization[LINK_AUTHORIZATION_MAX];
	uint32_t content_bytes;
	bool expects_continue;
} LinkRequest;

typedef struct {
	char text[LINK_NONCE_TEXT];
	double made;
	uint32_t last_count;
} LinkNonce;

typedef struct {
	LinkNonce nonces[LINK_NONCES];
	uint32_t next;
} LinkNonces;

typedef enum {
	// Nobody signed in; the wrong key or name; a nonce that is used up or that this console didn't give out; or right.
	LINK_SIGN_IN_NONE,
	LINK_SIGN_IN_WRONG,
	LINK_SIGN_IN_STALE,
	LINK_SIGN_IN_GOOD,
} LinkSignIn;

// The length of the head in what has arrived, through its blank line, or 0 while it isn't whole.
size_t link_head_bytes(const char *bytes, size_t count);
// Reads a whole head; false for one this doesn't take.
bool link_parse(LinkRequest *request, const char *head, size_t bytes);
// A value from the address's query, %-escapes undone; false if it isn't there or doesn't fit.
bool link_query(const LinkRequest *request, const char *name, char *value, size_t value_bytes);
// The same as a whole number from least to most.
bool link_query_number(const LinkRequest *request, const char *name, uint32_t least, uint32_t most, uint32_t *value);

// Makes the oldest nonce a new one, of random bytes, and gives its text.
void link_nonce_make(LinkNonces *nonces, const uint8_t random[LINK_NONCE_BYTES], double now, char text[LINK_NONCE_TEXT]);
LinkSignIn link_sign_in(LinkNonces *nonces, const LinkRequest *request, const char *user, const char *realm,
	const char *key, double now);

// Whether an IPv4 address, in the CPU's order, is on a home network: 10/8, 172.16/12, 192.168/16 or 169.254/16.
bool link_address_private(uint32_t address);
// Whether a name may be asked for as a file beside the .xex: letters, digits, '-', '_' and '.', and never the key's.
bool link_file_allowed(const char *name);
// The buttons a name stands for ("a", "up", "lb+rb"), as INPUT_GAMEPAD_* bits; 0 for none it knows.
uint16_t link_buttons(const char *name, size_t length);

#endif
