#include "depth.h"

#include <math.h>
#include <string.h>

// How many places of the whole picture make one of the small one.
enum { PLACES = DEPTH_STEP * DEPTH_STEP };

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
	// The driver fills in 0.8 to 4 m: some 345 raw numbers, and fewer where the sensor asks for its distances to be scaled.
	return said >= 200 && before >= 3000 && table->mm[DEPTH_RAW_NONE] == 0;
}

void depth_table_lengthen(DepthTable *table)
{
	uint32_t first = 0;
	while (first < DEPTH_RAW_NONE && !table->mm[first])
		first++;
	uint32_t last = DEPTH_RAW_NONE;
	while (last > first && !table->mm[last])
		last--;
	if (last <= first)
		return;
	// One over the distance goes down by as much with each raw number: it is a shift between two pictures.
	const float nearest = 1.0f / (float)table->mm[first];
	const float each = (nearest - 1.0f / (float)table->mm[last]) / (float)(last - first);
	for (uint32_t raw = 0; raw < DEPTH_RAW_NONE; raw++) {
		if (raw >= first && raw <= last)
			continue;
		const float over = nearest - each * ((float)raw - (float)first);
		if (over >= 1.0f / DEPTH_FARTHEST && over <= 1.0f / DEPTH_NEAREST)
			table->mm[raw] = (uint16_t)(1.0f / over + 0.5f);
	}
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

// Of each two the lesser to the one side and the greater to the other; without a branch, as nobody can tell beforehand which
// way one would go, and there are over a million of these a picture.
static void part(uint16_t *restrict low, uint16_t *restrict high)
{
	for (uint32_t i = 0; i < DEPTH_COLUMNS; i++) {
		const uint32_t a = low[i];
		const uint32_t b = high[i];
		const uint32_t swap = (a ^ b) & (0u - ((b - a) >> 31));
		low[i] = (uint16_t)(a ^ swap);
		high[i] = (uint16_t)(b ^ swap);
	}
}

// Puts a row's places in order all at once, each its sixteen numbers from the least up: Batcher's merging, whose steps
// are the same whatever the numbers are.
static void put_in_order(uint16_t numbers[PLACES][DEPTH_COLUMNS])
{
	for (uint32_t whole = 1; whole < PLACES; whole *= 2) {
		for (uint32_t apart = whole; apart > 0; apart /= 2) {
			for (uint32_t from = apart % whole; from + apart < PLACES; from += 2 * apart) {
				for (uint32_t i = from; i < from + apart && i + apart < PLACES; i++) {
					if (i / (2 * whole) == (i + apart) / (2 * whole))
						part(numbers[i], numbers[i + apart]);
				}
			}
		}
	}
}

uint32_t depth_shrink(const uint8_t *picture, uint32_t bytes, const DepthTable *table, uint32_t least,
	uint16_t to[DEPTH_ROWS * DEPTH_COLUMNS])
{
	uint32_t said = 0;
	for (uint32_t row = 0; row < DEPTH_ROWS; row++) {
		uint16_t numbers[PLACES][DEPTH_COLUMNS];
		for (uint32_t i = 0; i < DEPTH_STEP; i++) {
			uint16_t raw[DEPTH_WIDTH];
			depth_row(picture, bytes, row * DEPTH_STEP + i, raw);
			for (uint32_t j = 0; j < DEPTH_STEP; j++) {
				for (uint32_t column = 0; column < DEPTH_COLUMNS; column++)
					numbers[i * DEPTH_STEP + j][column] = table->mm[raw[column * DEPTH_STEP + j]];
			}
		}
		// Those that say nothing are 0, so they come first.
		put_in_order(numbers);
		uint16_t counts[DEPTH_COLUMNS] = { 0 };
		for (uint32_t i = 0; i < PLACES; i++) {
			for (uint32_t column = 0; column < DEPTH_COLUMNS; column++)
				counts[column] += numbers[i][column] != 0;
		}
		for (uint32_t column = 0; column < DEPTH_COLUMNS; column++) {
			const uint32_t count = counts[column];
			const bool enough = count >= least && count > 0;
			to[row * DEPTH_COLUMNS + column] = enough ? numbers[PLACES - count + count / 2][column] : 0;
			said += enough;
		}
	}
	return said;
}

void depth_turn(uint16_t picture[DEPTH_ROWS * DEPTH_COLUMNS])
{
	for (uint32_t row = 0; row < DEPTH_ROWS; row++) {
		uint16_t *const at = &picture[row * DEPTH_COLUMNS];
		for (uint32_t column = 0; column < DEPTH_COLUMNS / 2; column++) {
			const uint16_t left = at[column];
			at[column] = at[DEPTH_COLUMNS - 1 - column];
			at[DEPTH_COLUMNS - 1 - column] = left;
		}
	}
}

void depth_place(float column, float row, float mm, float *x, float *y, float *z)
{
	// Whoever wants only one of the three may give the same room for the other two.
	const float metres = mm / 1000.0f;
	*x = (MIDDLE_COLUMN - column) * metres / FOCAL;
	*y = (MIDDLE_ROW - row) * metres / FOCAL;
	*z = metres;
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
