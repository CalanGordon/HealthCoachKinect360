#include "depth.h"

#include <math.h>
#include <string.h>

// The lens, in places of the small picture: 120 mm of reference over twice 0.1042 mm a place, what the sensor's own
// calibration says of itself (kixenia:docs/kixenia/kinect/kinect-er-xam.md, "As intrínsecas").
static const float FOCAL = 575.8f / DEPTH_STEP;
static const float MIDDLE_COLUMN = (DEPTH_COLUMNS - 1) / 2.0f;
static const float MIDDLE_ROW = (DEPTH_ROWS - 1) / 2.0f;

void depth_table_usual(DepthTable *table)
{
	for (uint32_t raw = 0; raw < DEPTH_RAWS; raw++) {
		// Metres from a raw number.
		const float metres = 0.1236f * tanf((float)raw / 2842.5f + 1.1863f);
		const float mm = metres * 1000.0f;
		table->mm[raw] = raw < 1084 && mm >= DEPTH_NEAREST && mm <= DEPTH_FARTHEST ? (uint16_t)(mm + 0.5f) : 0;
	}
}

bool depth_table_sound(const DepthTable *table)
{
	uint32_t said = 0;
	uint32_t before = 0;
	for (uint32_t raw = 0; raw < DEPTH_RAWS; raw++) {
		const uint32_t mm = table->mm[raw];
		if (!mm)
			continue;
		if (mm < before || mm > 20000)
			return false;
		before = mm;
		said++;
	}
	// From 0.8 to 4 m, the least a sensor tells apart, is some 460 raw numbers.
	return said >= 300 && before >= 3000 && table->mm[DEPTH_RAW_NONE] == 0;
}

void depth_row(const uint8_t *picture, uint32_t bytes, uint32_t row, uint16_t raw[DEPTH_WIDTH])
{
	if (bytes == DEPTH_SPREAD_BYTES) {
		memcpy(raw, picture + (size_t)row * DEPTH_WIDTH * 2, DEPTH_WIDTH * 2);
		for (uint32_t x = 0; x < DEPTH_WIDTH; x++)
			raw[x] = raw[x] < DEPTH_RAWS ? raw[x] : DEPTH_RAW_NONE;
		return;
	}
	const uint8_t *at = picture + (size_t)row * DEPTH_ROW_BYTES;
	for (uint32_t x = 0; x < DEPTH_WIDTH; x += 8, at += DEPTH_BITS) {
		raw[x] = (uint16_t)(at[0] << 3 | at[1] >> 5);
		raw[x + 1] = (uint16_t)((at[1] & 0x1F) << 6 | at[2] >> 2);
		raw[x + 2] = (uint16_t)((at[2] & 0x03) << 9 | at[3] << 1 | at[4] >> 7);
		raw[x + 3] = (uint16_t)((at[4] & 0x7F) << 4 | at[5] >> 4);
		raw[x + 4] = (uint16_t)((at[5] & 0x0F) << 7 | at[6] >> 1);
		raw[x + 5] = (uint16_t)((at[6] & 0x01) << 10 | at[7] << 2 | at[8] >> 6);
		raw[x + 6] = (uint16_t)((at[8] & 0x3F) << 5 | at[9] >> 3);
		raw[x + 7] = (uint16_t)((at[9] & 0x07) << 8 | at[10]);
	}
}

uint32_t depth_shrink(const uint8_t *picture, uint32_t bytes, const DepthTable *table, uint32_t least,
	uint16_t to[DEPTH_ROWS * DEPTH_COLUMNS])
{
	uint32_t said = 0;
	for (uint32_t row = 0; row < DEPTH_ROWS; row++) {
		uint16_t raws[DEPTH_STEP][DEPTH_WIDTH];
		for (uint32_t i = 0; i < DEPTH_STEP; i++)
			depth_row(picture, bytes, row * DEPTH_STEP + i, raws[i]);
		for (uint32_t column = 0; column < DEPTH_COLUMNS; column++) {
			uint32_t in_order[DEPTH_STEP * DEPTH_STEP];
			uint32_t count = 0;
			for (uint32_t i = 0; i < DEPTH_STEP * DEPTH_STEP; i++) {
				const uint32_t mm = table->mm[raws[i / DEPTH_STEP][column * DEPTH_STEP + i % DEPTH_STEP]];
				if (!mm)
					continue;
				uint32_t place = count++;
				for (; place > 0 && in_order[place - 1] > mm; place--)
					in_order[place] = in_order[place - 1];
				in_order[place] = mm;
			}
			const bool enough = count >= least && count > 0;
			to[row * DEPTH_COLUMNS + column] = enough ? (uint16_t)in_order[count / 2] : 0;
			said += enough;
		}
	}
	return said;
}

void depth_place(float column, float row, float mm, float *x, float *y, float *z)
{
	*z = mm / 1000.0f;
	*x = (MIDDLE_COLUMN - column) * *z / FOCAL;
	*y = (MIDDLE_ROW - row) * *z / FOCAL;
}

bool depth_seen(float x, float y, float z, float *column, float *row)
{
	if (z < 0.05f)
		return false;
	*column = MIDDLE_COLUMN - x * FOCAL / z;
	*row = MIDDLE_ROW - y * FOCAL / z;
	return true;
}

uint32_t depth_rgb(uint32_t mm)
{
	// Half a metre, then every metre from there on.
	static const uint8_t stops[][3] = { { 255, 244, 214 }, { 255, 170, 70 }, { 226, 74, 74 }, { 132, 50, 140 }, { 50, 60, 150 },
		{ 24, 34, 80 } };
	enum { STOPS = sizeof stops / sizeof stops[0] };
	if (!mm)
		return 0;
	const uint32_t along = mm > DEPTH_NEAREST ? mm - DEPTH_NEAREST : 0;
	const uint32_t stop = along / 1000 < STOPS - 2 ? along / 1000 : STOPS - 2;
	const uint32_t past = along - stop * 1000 < 1000 ? along - stop * 1000 : 1000;
	uint32_t rgb = 0;
	for (uint32_t i = 0; i < 3; i++)
		rgb = rgb << 8 | (stops[stop][i] * (1000 - past) + stops[stop + 1][i] * past) / 1000;
	return rgb;
}
