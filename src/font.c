#include "font.h"

#include <string.h>

// The file, everything big-endian (tools/font.c): "HCF1"; the atlas's width and height, the faces, the size of a
// face's kerning table's side and its first character, 16 bits each; then each face: its glyphs' count, capitals'
// height and line, 16 bits each, the last two in 64ths of a pixel; its glyphs, each a character, 32 bits, then its
// place in the atlas in texels, 4 times 16 bits, and x0, y0, x1, y1 and the advance in 64ths, 5 times 16; and its
// kerning table, a byte a pair, in 8ths. The atlas's texels end the file.
enum {
	GLYPHS_MAX = 128,
	KERN_SIDE = 95,
	KERN_FIRST = 32,
	GLYPH_BYTES = 4 + 4 * 2 + 5 * 2,
};

typedef struct {
	uint32_t count;
	float cap;
	float line;
	uint32_t points[GLYPHS_MAX];
	FontGlyph glyphs[GLYPHS_MAX];
	// ASCII's glyphs, looked up once.
	uint8_t ascii[128];
	const int8_t *kern;
} Face;

static Face faces[FONTS];
static FontAtlas atlas;

typedef struct {
	const uint8_t *at;
	const uint8_t *end;
	bool good;
} Reader;

static uint32_t take(Reader *reader, uint32_t bytes)
{
	if ((size_t)(reader->end - reader->at) < bytes) {
		reader->good = false;
		return 0;
	}
	uint32_t value = 0;
	for (uint32_t i = 0; i < bytes; i++)
		value = value << 8 | *reader->at++;
	return value;
}

static float take_fixed(Reader *reader)
{
	return (float)(int16_t)take(reader, 2) / 64.0f;
}

static uint32_t search(const Face *face, uint32_t point)
{
	uint32_t question = 0;
	for (uint32_t i = 0; i < face->count; i++) {
		if (face->points[i] == point)
			return i;
		if (face->points[i] == '?')
			question = i;
	}
	return question;
}

static void read_face(Reader *reader, Face *face)
{
	face->count = take(reader, 2);
	face->cap = take_fixed(reader);
	face->line = take_fixed(reader);
	if (face->count == 0 || face->count > GLYPHS_MAX) {
		reader->good = false;
		return;
	}
	for (uint32_t i = 0; i < face->count; i++) {
		FontGlyph *const glyph = &face->glyphs[i];
		face->points[i] = take(reader, 4);
		glyph->u0 = (float)take(reader, 2) / (float)atlas.width;
		glyph->v0 = (float)take(reader, 2) / (float)atlas.height;
		glyph->u1 = (float)take(reader, 2) / (float)atlas.width;
		glyph->v1 = (float)take(reader, 2) / (float)atlas.height;
		glyph->x0 = take_fixed(reader);
		glyph->y0 = take_fixed(reader);
		glyph->x1 = take_fixed(reader);
		glyph->y1 = take_fixed(reader);
		glyph->advance = take_fixed(reader);
	}
	for (uint32_t point = 0; point < sizeof face->ascii; point++)
		face->ascii[point] = (uint8_t)search(face, point);
	face->kern = (const int8_t *)reader->at;
	if ((size_t)(reader->end - reader->at) < KERN_SIDE * KERN_SIDE)
		reader->good = false;
	else
		reader->at += KERN_SIDE * KERN_SIDE;
}

bool font_open(const uint8_t *bytes, size_t size)
{
	Reader reader = { .at = bytes, .end = bytes + size, .good = true };
	const bool ours = take(&reader, 4) == 0x48434631;
	atlas.width = take(&reader, 2);
	atlas.height = take(&reader, 2);
	const bool shaped = take(&reader, 2) == FONTS && take(&reader, 2) == KERN_SIDE && take(&reader, 2) == KERN_FIRST;
	if (!ours || !shaped || atlas.width == 0 || atlas.height == 0)
		return false;
	for (uint32_t i = 0; i < FONTS && reader.good; i++)
		read_face(&reader, &faces[i]);
	atlas.texels = reader.at;
	return reader.good && (size_t)(reader.end - reader.at) == (size_t)atlas.width * atlas.height;
}

FontAtlas font_atlas(void)
{
	return atlas;
}

const FontGlyph *font_glyph(FontFace face, uint32_t point)
{
	const Face *const from = &faces[face];
	return &from->glyphs[point < sizeof from->ascii ? from->ascii[point] : search(from, point)];
}

float font_kern(FontFace face, uint32_t left, uint32_t right)
{
	if (left < KERN_FIRST || left >= KERN_FIRST + KERN_SIDE || right < KERN_FIRST || right >= KERN_FIRST + KERN_SIDE ||
		!faces[face].kern)
		return 0.0f;
	return (float)faces[face].kern[(left - KERN_FIRST) * KERN_SIDE + right - KERN_FIRST] / 8.0f;
}

float font_cap(FontFace face)
{
	return faces[face].cap;
}

float font_line(FontFace face)
{
	return faces[face].line;
}

uint32_t font_next(const char **s)
{
	const uint8_t *const at = (const uint8_t *)*s;
	if (at[0] == 0)
		return 0;
	const uint32_t length = at[0] >= 0xF0 ? 4 : at[0] >= 0xE0 ? 3 : at[0] >= 0xC0 ? 2 : 1;
	uint32_t point = length == 1 ? at[0] : at[0] & (0x7Fu >> length);
	for (uint32_t i = 1; i < length; i++) {
		if ((at[i] & 0xC0) != 0x80) {
			*s += 1;
			return '?';
		}
		point = point << 6 | (at[i] & 0x3F);
	}
	*s += length;
	return point;
}

float font_width(FontFace face, const char *utf8)
{
	float width = 0.0f;
	uint32_t before = 0;
	uint32_t point;
	while ((point = font_next(&utf8)) != 0) {
		width += font_kern(face, before, point) + font_glyph(face, point)->advance;
		before = point;
	}
	return width;
}
