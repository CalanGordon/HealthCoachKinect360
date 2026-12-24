// Tests the reading of the Kinect's pictures, src/depth.c and src/colour.c, on GitHub's machine, with pictures packed
// here the way the sensor packs them. That src/pscam.h compiles here is a test too: it holds the driver's shapes.

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/app_log.h"
#include "../src/colour.h"
#include "../src/depth.h"
#include "../src/pscam.h"

static uint16_t raw_picture[DEPTH_HEIGHT][DEPTH_WIDTH];
static uint8_t packed[DEPTH_BYTES];
static uint16_t small[DEPTH_ROWS * DEPTH_COLUMNS];
static DepthTable table;

// Bit by bit, the first place's highest bit first.
static void pack(void)
{
	memset(packed, 0, sizeof packed);
	uint32_t bit = 0;
	for (uint32_t y = 0; y < DEPTH_HEIGHT; y++) {
		for (uint32_t x = 0; x < DEPTH_WIDTH; x++) {
			for (int32_t i = DEPTH_BITS - 1; i >= 0; i--, bit++) {
				if (raw_picture[y][x] >> i & 1)
					packed[bit / 8] |= (uint8_t)(0x80 >> bit % 8);
			}
		}
	}
}

static void test_packing(void)
{
	app_check("depth: a picture is of the size the driver gives", DEPTH_BYTES == (uint32_t)PSCAM_DEPTH_PACKED_BYTES);
	for (uint32_t y = 0; y < DEPTH_HEIGHT; y++) {
		for (uint32_t x = 0; x < DEPTH_WIDTH; x++)
			raw_picture[y][x] = (uint16_t)((y * 7919 + x * 104729 + (x ^ y)) & 0x7FF);
	}
	pack();
	bool same = true;
	for (uint32_t y = 0; y < DEPTH_HEIGHT; y++) {
		uint16_t row[DEPTH_WIDTH];
		depth_row(packed, sizeof packed, y, row);
		same = same && memcmp(row, raw_picture[y], sizeof row) == 0;
	}
	app_check("depth: what was packed comes out again, every place of every row", same);
}

static void test_table(void)
{
	depth_table_usual(&table);
	app_check("depth: the usual table is one", depth_table_sound(&table));
	// Tables of others' measurements: raw 700 is a little under 90 cm, 800 about 1.2 m, 1000 about 3.7 m.
	app_check("depth: it says what is known of the sensor", abs(table.mm[700] - 890) < 40 && abs(table.mm[800] - 1195) < 40 &&
		table.mm[1000] > 3000 && table.mm[1000] < 4300);
	// The driver's has only the distances between 0.8 and 4 m.
	DepthTable own = table;
	for (uint32_t i = 0; i < DEPTH_RAWS; i++)
		own.mm[i] = own.mm[i] > 800 && own.mm[i] < 4000 ? own.mm[i] : 0;
	DepthTable longer = own;
	depth_table_lengthen(&longer);
	bool goes_on = depth_table_sound(&longer);
	bool keeps = true;
	uint32_t more = 0;
	for (uint32_t i = 0; i < DEPTH_RAWS; i++) {
		keeps = keeps && (!own.mm[i] || longer.mm[i] == own.mm[i]);
		goes_on = goes_on && (!table.mm[i] || !longer.mm[i] || abs(longer.mm[i] - table.mm[i]) * 60 < table.mm[i]);
		more += longer.mm[i] && !own.mm[i];
	}
	app_check("depth: a table goes on beyond its ends", goes_on && keeps && more > 150 && longer.mm[1025] > 5000 && longer.mm[450] > 500 &&
		longer.mm[450] < 560 && longer.mm[DEPTH_RAW_NONE] == 0);
	memset(&own, 0, sizeof own);
	depth_table_lengthen(&own);
	app_check("depth: an empty one stays empty", memcmp(&own, &(DepthTable){ .mm = { 0 } }, sizeof own) == 0);
	DepthTable wrong = table;
	wrong.mm[750] = 5000;
	app_check("depth: one that goes back and forth isn't", !depth_table_sound(&wrong));
	memset(&wrong, 0, sizeof wrong);
	app_check("depth: nor is an empty one", !depth_table_sound(&wrong));
	for (uint32_t i = 0; i < DEPTH_RAWS; i++)
		wrong.mm[i] = (uint16_t)i;
	app_check("depth: nor one never filled in", !depth_table_sound(&wrong));
}

static void test_shrinking(void)
{
	// A wall 3 m off with a box 1.5 m off in front of it, a raw number of nothing here and there, and a corner of it.
	uint32_t wall = 0;
	uint32_t box = 0;
	for (uint32_t raw = 0; raw < DEPTH_RAWS; raw++) {
		wall = table.mm[raw] && table.mm[raw] <= 3000 ? raw : wall;
		box = table.mm[raw] && table.mm[raw] <= 1500 ? raw : box;
	}
	for (uint32_t y = 0; y < DEPTH_HEIGHT; y++) {
		for (uint32_t x = 0; x < DEPTH_WIDTH; x++) {
			const bool in_box = x >= 200 && x < 400 && y >= 100 && y < 300;
			raw_picture[y][x] = (uint16_t)(in_box ? box : wall);
			if ((x * 31 + y * 17) % 7 == 0 || (x < 40 && y < 40))
				raw_picture[y][x] = DEPTH_RAW_NONE;
		}
	}
	pack();
	const uint32_t said = depth_shrink(packed, sizeof packed, &table, 6, small);
	bool right = true;
	for (uint32_t row = 0; row < DEPTH_ROWS; row++) {
		for (uint32_t column = 0; column < DEPTH_COLUMNS; column++) {
			const bool in_box = column >= 50 && column < 100 && row >= 25 && row < 75;
			const bool nothing = column < 10 && row < 10;
			const uint32_t mm = nothing ? 0 : table.mm[in_box ? box : wall];
			right = right && small[row * DEPTH_COLUMNS + column] == mm;
		}
	}
	app_check("depth: made small, a box stands before its wall, edges and all", right);
	app_check("depth: and only the corner says nothing", said == DEPTH_ROWS * DEPTH_COLUMNS - 100);
	static uint16_t again[DEPTH_ROWS * DEPTH_COLUMNS];
	app_check("depth: the same picture spread over 16 bits comes to the same",
		sizeof raw_picture == DEPTH_SPREAD_BYTES &&
			depth_shrink((const uint8_t *)raw_picture, sizeof raw_picture, &table, 6, again) == said &&
			memcmp(again, small, sizeof small) == 0);
}

// The middle one of the sixteen numbers of a small place that say anything, put in order one by one.
static uint32_t middle_of(uint32_t row, uint32_t column, uint32_t least)
{
	uint32_t mm[DEPTH_STEP * DEPTH_STEP];
	uint32_t count = 0;
	for (uint32_t i = 0; i < DEPTH_STEP * DEPTH_STEP; i++) {
		const uint32_t here = table.mm[raw_picture[row * DEPTH_STEP + i / DEPTH_STEP][column * DEPTH_STEP + i % DEPTH_STEP]];
		if (!here)
			continue;
		uint32_t at = count++;
		for (; at > 0 && mm[at - 1] > here; at--)
			mm[at] = mm[at - 1];
		mm[at] = here;
	}
	return count > 0 && count >= least ? mm[count / 2] : 0;
}

// Places of every kind: from none to all sixteen say something, all of it different and in no order, and the rest is what
// the sensor gives for nothing, or too near to be of use.
static void test_middles(void)
{
	for (uint32_t y = 0; y < DEPTH_HEIGHT; y++) {
		for (uint32_t x = 0; x < DEPTH_WIDTH; x++) {
			const uint32_t row = y / DEPTH_STEP;
			const uint32_t column = x / DEPTH_STEP;
			const uint32_t i = (y % DEPTH_STEP * DEPTH_STEP + x % DEPTH_STEP) * 5 + row + column * 3;
			const bool says = i % 16 < (row * 7 + column) % 17;
			raw_picture[y][x] = (uint16_t)(says ? 600 + (i * 37 + row * 11 + column) % 400 : i % 2 ? DEPTH_RAW_NONE : 100);
		}
	}
	pack();
	for (uint32_t least = 1; least <= 16; least += 5) {
		const uint32_t said = depth_shrink(packed, sizeof packed, &table, least, small);
		uint32_t right = 0;
		uint32_t says = 0;
		for (uint32_t i = 0; i < DEPTH_ROWS * DEPTH_COLUMNS; i++) {
			const uint32_t middle = middle_of(i / DEPTH_COLUMNS, i % DEPTH_COLUMNS, least);
			right += small[i] == middle;
			says += middle != 0;
		}
		app_check("depth: a small place is the middle one of those that say anything",
			right == DEPTH_ROWS * DEPTH_COLUMNS && said == says && says > 1000);
	}
}

static void test_places(void)
{
	float x;
	float y;
	float z;
	// The lens takes in some 58 degrees across: 2 m off, a little over a metre to each side.
	depth_place(0.0f, 0.0f, 2000.0f, &x, &y, &z);
	app_check("depth: the first place is up and to the right of someone facing the sensor",
		x > 1.0f && x < 1.2f && y > 0.75f && y < 0.9f && fabsf(z - 2.0f) < 1e-4f);
	bool same = true;
	for (float at = 3.0f; at < 110.0f; at += 13.0f) {
		float column;
		float row;
		depth_place(at, at * 0.7f, 900.0f + at * 20.0f, &x, &y, &z);
		same = same && depth_seen(x, y, z, &column, &row) && fabsf(column - at) < 1e-2f && fabsf(row - at * 0.7f) < 1e-2f;
	}
	app_check("depth: a place in the room is seen where it came from", same);
	// Whoever wants only the height gives one room for the other two, and must still get the height.
	float height;
	float other;
	depth_place(20.0f, 30.0f, 2600.0f, &x, &y, &z);
	depth_place(20.0f, 30.0f, 2600.0f, &other, &height, &other);
	app_check("depth: a place's height doesn't depend on where the rest goes", height == y);
	float column;
	float row;
	app_check("depth: what is behind the sensor isn't seen", !depth_seen(0.0f, 0.0f, -1.0f, &column, &row));
	app_check("depth: nothing is black, and near is lighter than far",
		depth_rgb(0) == 0 && (depth_rgb(700) >> 8 & 0xFF) > (depth_rgb(3500) >> 8 & 0xFF) && depth_rgb(60000) == 0x182250);
}

static void test_colour(void)
{
	static uint8_t picture[COLOUR_BYTES];
	for (uint32_t y = 0; y < COLOUR_HEIGHT; y++) {
		for (uint32_t x = 0; x < COLOUR_WIDTH; x++)
			picture[y * COLOUR_WIDTH + x] = y % 2 == 0 ? (x % 2 == 0 ? 100 : 200) : x % 2 == 0 ? 30 : 110;
	}
	uint8_t red[COLOUR_COLUMNS];
	uint8_t green[COLOUR_COLUMNS];
	uint8_t blue[COLOUR_COLUMNS];
	colour_row(picture, COLOUR_ROWS - 1, red, green, blue);
	app_check("colour: a square of four makes a pixel", COLOUR_BYTES == (uint32_t)PSCAM_BAYER_BYTES && red[0] == 200 && green[0] == 105 &&
		blue[0] == 30 && red[COLOUR_COLUMNS - 1] == 200 && green[COLOUR_COLUMNS - 1] == 105 && blue[COLOUR_COLUMNS - 1] == 30);
}

int main(void)
{
	test_packing();
	test_table();
	test_shrinking();
	test_middles();
	test_places();
	test_colour();
	app_log_checks();
	uint32_t passed;
	uint32_t failed;
	app_check_counts(&passed, &failed);
	return failed == 0 ? 0 : 1;
}
