// Sheets of samples to look at. Beside each other what the sensor sees, light what the finder takes for the player, magenta what is theirs
// and it missed, cyan what it took and isn't; and what the net is shown, near warm and far blue. Over both the true joints, the left ones
// green, the right ones red and the middle ones white.

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "crowd.h"

#if __has_include("stb_image_write.h")
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

typedef struct {
	uint8_t *pixels;
	uint32_t wide, high;
	// Pixels to a place of the picture and to a cell of the view.
	uint32_t place, cell;
} Sheet;

static void dot(Sheet *sheet, int x, int y, uint32_t rgb)
{
	if (x < 0 || y < 0 || x >= (int)sheet->wide || y >= (int)sheet->high)
		return;
	uint8_t *const at = &sheet->pixels[((size_t)y * sheet->wide + (size_t)x) * 3];
	at[0] = (uint8_t)(rgb >> 16);
	at[1] = (uint8_t)(rgb >> 8);
	at[2] = (uint8_t)rgb;
}

static void block(Sheet *sheet, uint32_t x, uint32_t y, uint32_t size, uint32_t rgb)
{
	for (uint32_t i = 0; i < size * size; i++)
		dot(sheet, (int)(x + i % size), (int)(y + i / size), rgb);
}

static void line(Sheet *sheet, float x0, float y0, float x1, float y1, uint32_t rgb)
{
	const int steps = (int)(fmaxf(fabsf(x1 - x0), fabsf(y1 - y0)) + 1.0f);
	for (int i = 0; i <= steps; i++) {
		const float share = (float)i / (float)steps;
		dot(sheet, (int)(x0 + (x1 - x0) * share), (int)(y0 + (y1 - y0) * share), rgb);
	}
}

static const uint8_t bones[][2] = { { JOINT_HEAD, JOINT_CHEST }, { JOINT_CHEST, JOINT_WAIST }, { JOINT_WAIST, JOINT_HIPS },
	{ JOINT_CHEST, JOINT_SHOULDER }, { JOINT_SHOULDER, JOINT_ELBOW }, { JOINT_ELBOW, JOINT_HAND }, { JOINT_CHEST, JOINT_SHOULDER + 1 },
	{ JOINT_SHOULDER + 1, JOINT_ELBOW + 1 }, { JOINT_ELBOW + 1, JOINT_HAND + 1 }, { JOINT_HIPS, JOINT_HIP }, { JOINT_HIP, JOINT_KNEE },
	{ JOINT_KNEE, JOINT_ANKLE }, { JOINT_ANKLE, JOINT_TOE }, { JOINT_HIPS, JOINT_HIP + 1 }, { JOINT_HIP + 1, JOINT_KNEE + 1 },
	{ JOINT_KNEE + 1, JOINT_ANKLE + 1 }, { JOINT_ANKLE + 1, JOINT_TOE + 1 } };

static uint32_t colour_of(uint32_t joint)
{
	return joint < JOINT_SHOULDER ? 0xFFFFFF : (joint - JOINT_SHOULDER) % 2 ? 0xFF4040 : 0x40FF40;
}

static uint32_t light(uint32_t rgb, float by)
{
	const uint32_t r = (uint32_t)((float)(rgb >> 16 & 0xFF) * by);
	const uint32_t g = (uint32_t)((float)(rgb >> 8 & 0xFF) * by);
	const uint32_t b = (uint32_t)((float)(rgb & 0xFF) * by);
	return r << 16 | g << 8 | b;
}

// Warm where it is nearer than the middle, blue where it is farther off.
static uint32_t colour_near(int8_t nearer)
{
	const float at = fmaxf(fminf((float)nearer / 127.0f * 2.2f, 1.0f), -1.0f);
	const float r = at > 0.0f ? 0.55f + 0.45f * at : 0.55f * (1.0f + at) + 0.05f;
	const float g = 0.55f * (1.0f - fabsf(at)) + (at > 0.0f ? 0.35f * at : 0.10f);
	const float b = at < 0.0f ? 0.45f - 0.45f * at : 0.45f * (1.0f - at);
	return (uint32_t)(r * 255.0f) << 16 | (uint32_t)(g * 255.0f) << 8 | (uint32_t)(b * 255.0f);
}

// A number of up to four figures, three pixels wide each, so that a sample can be told.
static void number(Sheet *sheet, uint32_t x, uint32_t y, uint32_t value, uint32_t rgb)
{
	static const uint16_t figures[10] = { 0x7B6F, 0x4926, 0x73E7, 0x79A7, 0x49ED, 0x79CF, 0x7BCF, 0x4927, 0x7BEF, 0x79EF };
	uint32_t most = 1;
	while (most * 10 <= value)
		most *= 10;
	for (; most; most /= 10, x += 8) {
		const uint16_t figure = figures[value / most % 10];
		for (uint32_t i = 0; i < 15; i++) {
			if (figure >> i & 1)
				block(sheet, x + i % 3 * 2, y + i / 3 * 2, 2, rgb);
		}
	}
}

static void draw_seen(Sheet *sheet, uint32_t left, uint32_t top, const CrowdLook *look)
{
	const uint32_t each = sheet->place;
	for (uint32_t place = 0; place < DEPTH_ROWS * DEPTH_COLUMNS; place++) {
		const bool theirs = look->player[place];
		const bool taken = look->taken[place];
		const uint32_t rgb = theirs == taken ? light(depth_rgb(look->mm[place]), taken ? 1.0f : 0.4f) : taken ? 0x30C0C0 : 0xC030A0;
		block(sheet, left + place % DEPTH_COLUMNS * each, top + place / DEPTH_COLUMNS * each, each, rgb);
	}
	for (uint32_t i = 0; i < sizeof bones / sizeof *bones; i++) {
		const uint32_t from = bones[i][0];
		const uint32_t to = bones[i][1];
		if (look->column[from] < 0.0f || look->column[to] < 0.0f)
			continue;
		line(sheet, (float)left + (look->column[from] + 0.5f) * (float)each, (float)top + (look->row[from] + 0.5f) * (float)each,
			(float)left + (look->column[to] + 0.5f) * (float)each, (float)top + (look->row[to] + 0.5f) * (float)each, colour_of(to));
	}
}

static void draw_shown(Sheet *sheet, uint32_t left, uint32_t top, const Sample *sample)
{
	const uint32_t each = sheet->cell;
	for (uint32_t cell = 0; cell < GLANCE_CELLS; cell++) {
		const float seen = (float)sample->seen[cell] / 255.0f;
		const uint32_t rgb = seen > 0.0f ? light(colour_near(sample->nearer[cell]), 0.5f + 0.5f * seen)
			: sample->unsaid[cell] > 200 ? 0x404048 : sample->unsaid[cell] > 60 ? 0x203050 : 0x101014;
		block(sheet, left + cell % GLANCE_WIDE * each, top + cell / GLANCE_WIDE * each, each, rgb);
	}
	const float metre = 1000.0f / GLANCE_MM * GLANCE_WIDE * (float)each;
	const float middle = (float)(GLANCE_WIDE / 2 * each);
	for (uint32_t i = 0; i < sizeof bones / sizeof *bones; i++) {
		const float *const from = sample->joint[bones[i][0]];
		const float *const to = sample->joint[bones[i][1]];
		const float x[2] = { middle + from[0] * metre, middle + to[0] * metre };
		const float y[2] = { middle - from[1] * metre, middle - to[1] * metre };
		const float off = fmaxf(fmaxf(fabsf(x[0] - middle), fabsf(x[1] - middle)), fmaxf(fabsf(y[0] - middle), fabsf(y[1] - middle)));
		if (off < middle)
			line(sheet, (float)left + x[0], (float)top + y[0], (float)left + x[1], (float)top + y[1], colour_of(bones[i][1]));
	}
}

bool crowd_draw(const CrowdLook *looks, uint32_t count, const char *path)
{
	// Three beside each other, or one large.
	const uint32_t across = count > 1 ? 3 : 1;
	Sheet sheet = { .place = count > 1 ? 2 : 6, .cell = count > 1 ? 4 : 12 };
	const uint32_t tile_wide = DEPTH_COLUMNS * sheet.place + GLANCE_WIDE * sheet.cell + 6;
	const uint32_t tile_high = GLANCE_WIDE * sheet.cell + 6;
	sheet.wide = tile_wide * across;
	sheet.high = tile_high * ((count + across - 1) / across);
	sheet.pixels = calloc((size_t)sheet.wide * sheet.high, 3);
	if (!sheet.pixels)
		return false;
	for (uint32_t i = 0; i < count; i++) {
		const uint32_t left = i % across * tile_wide;
		const uint32_t top = i / across * tile_high;
		const uint32_t foot = top + tile_high - 14;
		draw_seen(&sheet, left, top, &looks[i]);
		draw_shown(&sheet, left + DEPTH_COLUMNS * sheet.place + 2, top, &looks[i].sample);
		number(&sheet, left + 4, foot, i, 0xFFFFFF);
		number(&sheet, left + 44, foot, looks[i].sample.what, 0xFFD060);
		// Which way they face, degrees.
		const int turned = (int)lroundf(looks[i].sample.turned * 57.29578f);
		number(&sheet, left + 84, foot, (uint32_t)abs(turned), turned < 0 ? 0x40FF40 : 0xFF4040);
	}
	const bool good = stbi_write_png(path, (int)sheet.wide, (int)sheet.high, 3, sheet.pixels, (int)sheet.wide * 3) != 0;
	free(sheet.pixels);
	return good;
}

#else

bool crowd_draw(const CrowdLook *looks, uint32_t count, const char *path)
{
	(void)looks;
	(void)count;
	fprintf(stderr, "crowd: built without stb_image_write.h, so no %s\n", path);
	return false;
}

#endif
