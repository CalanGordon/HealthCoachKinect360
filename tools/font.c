// Draws the app's lettering into one picture, as the app is built, on GitHub's machine:
//   font <Poppins-Regular.ttf> <Poppins-SemiBold.ttf> <font.bin>
// src/font.c says how the file is laid out and reads it. With stb_truetype (Sean Barrett, public domain).

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STB_RECT_PACK_IMPLEMENTATION
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_rect_pack.h"
#include "stb_truetype.h"

enum { WIDTH = 1024, HEIGHT = 1024, KERN_SIDE = 95, KERN_FIRST = 32, POINTS_MAX = 128 };

typedef struct {
	int weight;
	float pixels;
	// Twice as wide in the atlas, so that small letters can stand between two pixels and stay sharp.
	int across;
	bool digits;
} FaceSpec;

// In the order of src/font.h's FontFace.
static const FaceSpec specs[] = {
	{ 0, 25.0f, 2, false }, { 0, 31.0f, 2, false }, { 1, 38.0f, 2, false }, { 1, 62.0f, 1, false },
	{ 1, 184.0f, 1, true },
};
enum { FACES = sizeof specs / sizeof specs[0] };

// Beside ASCII: the degree sign, the middle dot, the multiplication sign, dashes, the apostrophe, the bullet and the
// ellipsis.
static const int extra[] = { 0xB0, 0xB7, 0xD7, 0x2013, 0x2014, 0x2019, 0x2022, 0x2026 };
static const char digits[] = "0123456789:+-?%/ ";

static FILE *out;

static void put_bytes(uint32_t value, int bytes)
{
	for (int i = bytes - 1; i >= 0; i--)
		fputc((int)(value >> (i * 8) & 0xFF), out);
}

static void put_fixed(float value)
{
	const long fixed = lroundf(value * 64.0f);
	if (fixed < -32768 || fixed > 32767) {
		fprintf(stderr, "font: %f doesn't fit\n", (double)value);
		exit(1);
	}
	put_bytes((uint32_t)fixed & 0xFFFF, 2);
}

static uint8_t *read_all(const char *path)
{
	FILE *const file = fopen(path, "rb");
	if (!file) {
		perror(path);
		exit(1);
	}
	fseek(file, 0, SEEK_END);
	const long size = ftell(file);
	rewind(file);
	uint8_t *const bytes = malloc((size_t)size);
	if (!bytes || fread(bytes, 1, (size_t)size, file) != (size_t)size) {
		fprintf(stderr, "font: couldn't read %s\n", path);
		exit(1);
	}
	fclose(file);
	return bytes;
}

int main(int argc, char **argv)
{
	if (argc != 4) {
		fprintf(stderr, "usage: font <regular.ttf> <semibold.ttf> <font.bin>\n");
		return 1;
	}
	stbtt_fontinfo fonts[2];
	uint8_t *files[2];
	for (int i = 0; i < 2; i++) {
		files[i] = read_all(argv[1 + i]);
		if (!stbtt_InitFont(&fonts[i], files[i], stbtt_GetFontOffsetForIndex(files[i], 0))) {
			fprintf(stderr, "font: %s is no font\n", argv[1 + i]);
			return 1;
		}
	}
	static uint8_t texels[WIDTH * HEIGHT];
	static int points[FACES][POINTS_MAX];
	static stbtt_packedchar packed[FACES][POINTS_MAX];
	int counts[FACES] = { 0 };
	stbtt_pack_context context;
	stbtt_PackBegin(&context, texels, WIDTH, HEIGHT, 0, 2, NULL);
	for (int f = FACES - 1; f >= 0; f--) {
		if (specs[f].digits) {
			for (const char *c = digits; *c; c++)
				points[f][counts[f]++] = *c;
		} else {
			for (int point = 32; point < 127; point++)
				points[f][counts[f]++] = point;
			for (size_t i = 0; i < sizeof extra / sizeof extra[0]; i++)
				points[f][counts[f]++] = extra[i];
		}
		stbtt_PackSetOversampling(&context, (unsigned)specs[f].across, 1);
		stbtt_pack_range range = { .font_size = specs[f].pixels, .array_of_unicode_codepoints = points[f],
			.num_chars = counts[f], .chardata_for_range = packed[f] };
		if (!stbtt_PackFontRanges(&context, files[specs[f].weight], 0, &range, 1)) {
			fprintf(stderr, "font: face %d doesn't fit the atlas\n", f);
			return 1;
		}
	}
	stbtt_PackEnd(&context);
	// Only the rows used, in whole tiles of the console's.
	int rows = 0;
	for (int i = 0; i < WIDTH * HEIGHT; i++) {
		if (texels[i])
			rows = i / WIDTH + 1;
	}
	rows = (rows + 2 + 31) / 32 * 32;
	if (rows > HEIGHT)
		rows = HEIGHT;

	out = fopen(argv[3], "wb");
	if (!out) {
		perror(argv[3]);
		return 1;
	}
	fputs("HCF1", out);
	put_bytes(WIDTH, 2);
	put_bytes((uint32_t)rows, 2);
	put_bytes(FACES, 2);
	put_bytes(KERN_SIDE, 2);
	put_bytes(KERN_FIRST, 2);
	for (int f = 0; f < FACES; f++) {
		const stbtt_fontinfo *const font = &fonts[specs[f].weight];
		const float scale = stbtt_ScaleForPixelHeight(font, specs[f].pixels);
		int x0, y0, x1, y1, ascent, descent, gap;
		stbtt_GetCodepointBox(font, 'H', &x0, &y0, &x1, &y1);
		stbtt_GetFontVMetrics(font, &ascent, &descent, &gap);
		put_bytes((uint32_t)counts[f], 2);
		put_fixed((float)y1 * scale);
		put_fixed((float)(ascent - descent + gap) * scale);
		for (int i = 0; i < counts[f]; i++) {
			const stbtt_packedchar *const c = &packed[f][i];
			if (stbtt_FindGlyphIndex(font, points[f][i]) == 0)
				fprintf(stderr, "font: no glyph for U+%04X\n", (unsigned)points[f][i]);
			put_bytes((uint32_t)points[f][i], 4);
			put_bytes(c->x0, 2);
			put_bytes(c->y0, 2);
			put_bytes(c->x1, 2);
			put_bytes(c->y1, 2);
			put_fixed(c->xoff);
			put_fixed(c->yoff);
			put_fixed(c->xoff2);
			put_fixed(c->yoff2);
			put_fixed(c->xadvance);
		}
		for (int left = 0; left < KERN_SIDE; left++) {
			for (int right = 0; right < KERN_SIDE; right++) {
				const int kern = stbtt_GetCodepointKernAdvance(font, KERN_FIRST + left, KERN_FIRST + right);
				long eighths = lroundf((float)kern * scale * 8.0f);
				eighths = eighths < -127 ? -127 : eighths > 127 ? 127 : eighths;
				put_bytes((uint32_t)eighths & 0xFF, 1);
			}
		}
	}
	fwrite(texels, WIDTH, (size_t)rows, out);
	if (fclose(out) != 0) {
		perror(argv[3]);
		return 1;
	}
	printf("font: %d faces, atlas %dx%d\n", FACES, WIDTH, rows);
	return 0;
}
