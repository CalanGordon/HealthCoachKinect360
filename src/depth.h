// The Kinect's depth pictures: 640 by 480 places, for each a raw number of 11 bits that stands for how far away what is
// there is, or DEPTH_RAW_NONE where the sensor can't tell. They come packed, eleven bytes for every eight places, the
// first place in the highest bits, or spread over 16 bits a place. The app works on every fourth place of every fourth
// row, in millimetres.
// No xsdk call in it.

#ifndef APP_DEPTH_H
#define APP_DEPTH_H

#include <stdbool.h>
#include <stdint.h>

enum {
	DEPTH_WIDTH = 640,
	DEPTH_HEIGHT = 480,
	DEPTH_BITS = 11,
	DEPTH_ROW_BYTES = DEPTH_WIDTH * DEPTH_BITS / 8,
	DEPTH_BYTES = DEPTH_ROW_BYTES * DEPTH_HEIGHT,
	DEPTH_SPREAD_BYTES = DEPTH_WIDTH * DEPTH_HEIGHT * 2,
	DEPTH_RAW_NONE = 2047,
	DEPTH_RAWS = 2048,
	DEPTH_STEP = 4,
	DEPTH_COLUMNS = DEPTH_WIDTH / DEPTH_STEP,
	DEPTH_ROWS = DEPTH_HEIGHT / DEPTH_STEP,
	// How near and far the sensor's numbers are of use, millimetres.
	DEPTH_NEAREST = 500,
	DEPTH_FARTHEST = 6000,
};

// The lens, in places of the small picture: 120 mm of reference over twice 0.1042 mm a place, what the sensor's own
// calibration says of itself (kixenia:docs/kixenia/kinect/kinect-er-xam.md, "As intrínsecas"). And whatever is nearer to it than
// this, metres, isn't before it.
static const float DEPTH_FOCAL = 575.8f / DEPTH_STEP;
static const float DEPTH_MIDDLE_COLUMN = (DEPTH_COLUMNS - 1) / 2.0f;
static const float DEPTH_MIDDLE_ROW = (DEPTH_ROWS - 1) / 2.0f;
static const float DEPTH_SEEN_FROM = 0.05f;

// How far away each raw number is, millimetres, 0 for one that says nothing.
typedef struct {
	uint16_t mm[DEPTH_RAWS];
} DepthTable;

// What is known of a sensor that hasn't said: the curve that Stéphane Magnenat fitted for OpenKinect.
void depth_table_usual(DepthTable *table);
// Whether a table is a sensor's: it says something for most raw numbers, and never nearer for a higher one.
bool depth_table_sound(const DepthTable *table);
// Goes on where a sound table ends, down to DEPTH_NEAREST and up to DEPTH_FARTHEST: the driver's own says nothing nearer than
// 0.8 m or farther than 4 m, and a room's wall is often farther.
void depth_table_lengthen(DepthTable *table);

// The raw numbers of one row of a picture of DEPTH_BYTES, packed, or of DEPTH_SPREAD_BYTES.
void depth_row(const uint8_t *picture, uint32_t bytes, uint32_t row, uint16_t raw[DEPTH_WIDTH]);
// The picture at a quarter of its width and height, millimetres: at each place the middle one of the sixteen there that
// say anything, or 0 where fewer than `least` of them do, 1 to 16. Returns how many places say something.
uint32_t depth_shrink(const uint8_t *picture, uint32_t bytes, const DepthTable *table, uint32_t least,
	uint16_t to[DEPTH_ROWS * DEPTH_COLUMNS]);
// Turns the small picture round, left to right, for a sensor that sends it as a looking-glass would show it.
void depth_turn(uint16_t picture[DEPTH_ROWS * DEPTH_COLUMNS]);

// A distance as a colour to look at, 0xRRGGBB: warm where it is near, blue where it is far, black where nothing is said.
uint32_t depth_rgb(uint32_t mm);

// Where a place of the small picture is in the room as the sensor sees it, metres: x to its left, which is to the right
// of someone facing it, y up and z away from it.
static inline void depth_place(float column, float row, float mm, float *x, float *y, float *z)
{
	// Whoever wants only one of the three may give the same room for the other two.
	const float metres = mm * 0.001f;
	const float cell = metres * (1.0f / DEPTH_FOCAL);
	*x = (DEPTH_MIDDLE_COLUMN - column) * cell;
	*y = (DEPTH_MIDDLE_ROW - row) * cell;
	*z = metres;
}

// And the other way round: false if it is behind the sensor.
static inline bool depth_seen(float x, float y, float z, float *column, float *row)
{
	if (z < DEPTH_SEEN_FROM)
		return false;
	const float over = DEPTH_FOCAL / z;
	*column = DEPTH_MIDDLE_COLUMN - x * over;
	*row = DEPTH_MIDDLE_ROW - y * over;
	return true;
}

#endif
