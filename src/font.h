// The app's lettering: Poppins (Indian Type Foundry, SIL Open Font License 1.1), drawn into one picture in a few sizes
// by tools/font.c as the app is built. No xsdk call in it.

#ifndef APP_FONT_H
#define APP_FONT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
	FONT_SMALL,
	FONT_BODY,
	FONT_HEAD,
	FONT_TITLE,
	// Digits and a few signs alone.
	FONT_HUGE,
	FONTS,
} FontFace;

typedef struct {
	// Its corners from the pen's place on the baseline, y down, pixels; its corners in the atlas, 0 to 1; and how far
	// the pen moves.
	float x0, y0, x1, y1;
	float u0, v0, u1, v1;
	float advance;
} FontGlyph;

typedef struct {
	const uint8_t *texels;
	uint32_t width;
	uint32_t height;
} FontAtlas;

// Reads what tools/font.c made; the bytes must stay where they are. False if they are something else.
bool font_open(const uint8_t *bytes, size_t size);
FontAtlas font_atlas(void);
// The glyph of a character, or of '?' for one the face hasn't.
const FontGlyph *font_glyph(FontFace face, uint32_t point);
// How much closer or further apart two characters stand than their widths say.
float font_kern(FontFace face, uint32_t left, uint32_t right);
// From the baseline up to a capital's top; from one line's baseline to the next's.
float font_cap(FontFace face);
float font_line(FontFace face);
float font_width(FontFace face, const char *utf8);
// The character at *s, moving it on; 0 at the end.
uint32_t font_next(const char **s);

#endif
