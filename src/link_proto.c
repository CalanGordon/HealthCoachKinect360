#include "link_proto.h"

#include <string.h>
#include <strings.h>

#include "sha256.h"

enum { DIGEST_FIELD = 512 };

size_t link_head_bytes(const char *bytes, size_t count)
{
	for (size_t i = 3; i < count; i++) {
		if (bytes[i] == '\n' && bytes[i - 1] == '\r' && bytes[i - 2] == '\n' && bytes[i - 3] == '\r')
			return i + 1;
	}
	return 0;
}

static bool copy_part(char *to, size_t to_bytes, const char *from, size_t length)
{
	if (length >= to_bytes || memchr(from, 0, length))
		return false;
	memcpy(to, from, length);
	to[length] = 0;
	return true;
}

static const char *find(const char *from, const char *end, char what)
{
	return from < end ? memchr(from, what, (size_t)(end - from)) : NULL;
}

static bool read_number(const char *text, uint32_t *value)
{
	if (!*text)
		return false;
	uint64_t number = 0;
	for (; *text; text++) {
		if (*text < '0' || *text > '9')
			return false;
		number = number * 10 + (uint32_t)(*text - '0');
		if (number > UINT32_MAX)
			return false;
	}
	*value = (uint32_t)number;
	return true;
}

static bool header_is(const char *line, const char *colon, const char *name)
{
	return (size_t)(colon - line) == strlen(name) && strncasecmp(line, name, strlen(name)) == 0;
}

static bool take_header(LinkRequest *request, const char *line, const char *end)
{
	const char *const colon = find(line, end, ':');
	if (!colon)
		return false;
	const char *value = colon + 1;
	while (value < end && (*value == ' ' || *value == '\t'))
		value++;
	while (end > value && (end[-1] == ' ' || end[-1] == '\t'))
		end--;
	const size_t length = (size_t)(end - value);
	if (header_is(line, colon, "Authorization"))
		return request->authorization[0] == 0 &&
			copy_part(request->authorization, sizeof request->authorization, value, length);
	if (header_is(line, colon, "Content-Length")) {
		char number[12];
		return copy_part(number, sizeof number, value, length) && read_number(number, &request->content_bytes);
	}
	if (header_is(line, colon, "Expect")) {
		request->expects_continue = length == 12 && strncasecmp(value, "100-continue", 12) == 0;
		return request->expects_continue;
	}
	// A body whose length isn't given isn't taken.
	return !header_is(line, colon, "Transfer-Encoding");
}

bool link_parse(LinkRequest *request, const char *head, size_t bytes)
{
	memset(request, 0, sizeof *request);
	// Without the blank line's own two characters, so that every line ends in CR LF.
	if (bytes < 4)
		return false;
	const char *const end = head + bytes - 2;
	const char *line_end = find(head, end, '\r');
	if (!line_end)
		return false;
	const char *const method_end = find(head, line_end, ' ');
	if (!method_end || !copy_part(request->method, sizeof request->method, head, (size_t)(method_end - head)))
		return false;
	const char *const target = method_end + 1;
	const char *const target_end = find(target, line_end, ' ');
	if (!target_end || *target != '/' ||
		!copy_part(request->target, sizeof request->target, target, (size_t)(target_end - target)))
		return false;
	if (line_end - target_end != 9 || strncmp(target_end + 1, "HTTP/1.", 7) != 0)
		return false;
	const size_t path_length = strcspn(request->target, "?");
	if (!copy_part(request->path, sizeof request->path, request->target, path_length))
		return false;
	for (const char *line = line_end + 2; line < end; line = line_end + 2) {
		line_end = find(line, end, '\r');
		if (!line_end || line_end[1] != '\n' || !take_header(request, line, line_end))
			return false;
	}
	return true;
}

static int hex_digit(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}

bool link_query(const LinkRequest *request, const char *name, char *value, size_t value_bytes)
{
	const char *at = strchr(request->target, '?');
	const size_t name_length = strlen(name);
	while (at) {
		const char *const field = at + 1;
		at = strchr(field, '&');
		const size_t field_length = at ? (size_t)(at - field) : strlen(field);
		if (field_length <= name_length || field[name_length] != '=' || strncmp(field, name, name_length) != 0)
			continue;
		size_t used = 0;
		for (size_t i = name_length + 1; i < field_length; i++) {
			int c = (unsigned char)field[i];
			if (c == '%') {
				const int high = i + 2 < field_length ? hex_digit(field[i + 1]) : -1;
				const int low = high >= 0 ? hex_digit(field[i + 2]) : -1;
				if (low < 0)
					return false;
				c = high * 16 + low;
				i += 2;
			} else if (c == '+') {
				c = ' ';
			}
			if (c == 0 || used + 1 >= value_bytes)
				return false;
			value[used++] = (char)c;
		}
		value[used] = 0;
		return true;
	}
	return false;
}

bool link_query_number(const LinkRequest *request, const char *name, uint32_t least, uint32_t most, uint32_t *value)
{
	char text[12];
	uint32_t number;
	if (!link_query(request, name, text, sizeof text) || !read_number(text, &number) || number < least || number > most)
		return false;
	*value = number;
	return true;
}

void link_nonce_make(LinkNonces *nonces, const uint8_t random[LINK_NONCE_BYTES], double now, char text[LINK_NONCE_TEXT])
{
	static const char digits[] = "0123456789abcdef";
	LinkNonce *const nonce = &nonces->nonces[nonces->next];
	nonces->next = (nonces->next + 1) % LINK_NONCES;
	for (uint32_t i = 0; i < LINK_NONCE_BYTES; i++) {
		nonce->text[i * 2] = digits[random[i] >> 4];
		nonce->text[i * 2 + 1] = digits[random[i] & 15];
	}
	nonce->text[LINK_NONCE_TEXT - 1] = 0;
	nonce->made = now;
	nonce->last_count = 0;
	memcpy(text, nonce->text, LINK_NONCE_TEXT);
}

// The value of one field of an Authorization header, its quotes taken off: name="value", name=value, ...
static bool digest_field(const char *header, const char *name, char *value, size_t value_bytes)
{
	const char *at = header;
	for (;;) {
		at += strspn(at, " \t,");
		const size_t name_length = strcspn(at, "= \t,");
		if (name_length == 0 || at[name_length] != '=')
			return false;
		const bool wanted = name_length == strlen(name) && strncasecmp(at, name, name_length) == 0;
		at += name_length + 1;
		const bool quoted = *at == '"';
		at += quoted;
		size_t used = 0;
		for (; *at && (quoted ? *at != '"' : !strchr(" \t,", *at)); at++) {
			if (quoted && *at == '\\' && at[1])
				at++;
			if (wanted) {
				if (used + 1 >= value_bytes)
					return false;
				value[used++] = *at;
			}
		}
		if (quoted) {
			if (*at != '"')
				return false;
			at++;
		}
		if (wanted) {
			value[used] = 0;
			return true;
		}
	}
}

static void add_text(Sha256 *hash, const char *text)
{
	sha256_add(hash, text, strlen(text));
}

// The hash of texts with a colon between them.
static void hash_joined(char hex[SHA256_HEX], const char *const *texts, uint32_t count)
{
	Sha256 hash;
	sha256_start(&hash);
	for (uint32_t i = 0; i < count; i++) {
		if (i > 0)
			add_text(&hash, ":");
		add_text(&hash, texts[i]);
	}
	sha256_end(&hash, hex);
}

// Whether two digests are the same, in a time that doesn't tell where they differ.
static bool same_digest(const char *a, const char *b)
{
	if (strlen(a) != SHA256_HEX - 1 || strlen(b) != SHA256_HEX - 1)
		return false;
	uint32_t different = 0;
	for (uint32_t i = 0; i < SHA256_HEX - 1; i++)
		different |= (uint32_t)(unsigned char)a[i] ^ (uint32_t)(unsigned char)b[i];
	return different == 0;
}

LinkSignIn link_sign_in(LinkNonces *nonces, const LinkRequest *request, const char *user, const char *realm,
	const char *key, double now)
{
	const char *const header = request->authorization;
	if (strncasecmp(header, "Digest ", 7) != 0)
		return header[0] ? LINK_SIGN_IN_WRONG : LINK_SIGN_IN_NONE;
	const char *const fields = header + 7;
	char text[DIGEST_FIELD];
	if (!digest_field(fields, "username", text, sizeof text) || strcmp(text, user) != 0 ||
		!digest_field(fields, "realm", text, sizeof text) || strcmp(text, realm) != 0 ||
		!digest_field(fields, "algorithm", text, sizeof text) || strcasecmp(text, "SHA-256") != 0 ||
		!digest_field(fields, "qop", text, sizeof text) || strcmp(text, "auth") != 0)
		return LINK_SIGN_IN_WRONG;
	// What is signed must be what is asked for.
	char uri[LINK_TARGET_MAX];
	char nonce_text[LINK_NONCE_TEXT + 32];
	char count_text[16];
	char response[SHA256_HEX + 8];
	if (!digest_field(fields, "uri", uri, sizeof uri) || strcmp(uri, request->target) != 0 ||
		!digest_field(fields, "nonce", nonce_text, sizeof nonce_text) ||
		!digest_field(fields, "nc", count_text, sizeof count_text) || strlen(count_text) != 8 ||
		!digest_field(fields, "cnonce", text, sizeof text) ||
		!digest_field(fields, "response", response, sizeof response))
		return LINK_SIGN_IN_WRONG;
	uint32_t count = 0;
	for (uint32_t i = 0; i < 8; i++) {
		const int digit = hex_digit(count_text[i]);
		if (digit < 0)
			return LINK_SIGN_IN_WRONG;
		count = count << 4 | (uint32_t)digit;
	}
	char who[SHA256_HEX];
	char what[SHA256_HEX];
	char right[SHA256_HEX];
	hash_joined(who, (const char *const[]){ user, realm, key }, 3);
	hash_joined(what, (const char *const[]){ request->method, uri }, 2);
	hash_joined(right, (const char *const[]){ who, nonce_text, count_text, text, "auth", what }, 6);
	if (!same_digest(right, response))
		return LINK_SIGN_IN_WRONG;
	// The right key; now whether this console gave the number out, lately, and it wasn't used with this count before.
	for (uint32_t i = 0; i < LINK_NONCES; i++) {
		LinkNonce *const nonce = &nonces->nonces[i];
		if (!nonce->text[0] || strcmp(nonce->text, nonce_text) != 0)
			continue;
		if (now - nonce->made > LINK_NONCE_SECONDS || count <= nonce->last_count)
			return LINK_SIGN_IN_STALE;
		nonce->last_count = count;
		return LINK_SIGN_IN_GOOD;
	}
	return LINK_SIGN_IN_STALE;
}

bool link_address_private(uint32_t address)
{
	return address >> 24 == 10 || address >> 20 == 0xAC1 || address >> 16 == 0xC0A8 || address >> 16 == 0xA9FE;
}

bool link_file_allowed(const char *name)
{
	const size_t length = strlen(name);
	if (length == 0 || length > 42 || name[0] == '.' || strncasecmp(name, "link.key", 8) == 0)
		return false;
	for (size_t i = 0; i < length; i++) {
		const char c = name[i];
		const bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ||
			c == '_' || c == '.';
		if (!plain)
			return false;
	}
	return true;
}

uint16_t link_buttons(const char *name, size_t length)
{
	// The bits are INPUT_GAMEPAD_*'s (xsdk:include/xsdk/kernel.h).
	static const struct {
		const char *name;
		uint16_t bits;
	} buttons[] = {
		{ "up", 0x0001 }, { "down", 0x0002 }, { "left", 0x0004 }, { "right", 0x0008 }, { "start", 0x0010 },
		{ "back", 0x0020 }, { "ls", 0x0040 }, { "rs", 0x0080 }, { "lb", 0x0100 }, { "rb", 0x0200 }, { "a", 0x1000 },
		{ "b", 0x2000 }, { "x", 0x4000 }, { "y", 0x8000 },
	};
	uint16_t bits = 0;
	const char *const end = name + length;
	while (name < end) {
		const char *const plus = find(name, end, '+');
		const size_t part = plus ? (size_t)(plus - name) : (size_t)(end - name);
		uint16_t bit = 0;
		for (uint32_t i = 0; i < sizeof buttons / sizeof buttons[0]; i++) {
			if (strlen(buttons[i].name) == part && strncasecmp(buttons[i].name, name, part) == 0)
				bit = buttons[i].bits;
		}
		if (bit == 0)
			return 0;
		bits |= bit;
		name += part + (plus != NULL);
	}
	return bits;
}
