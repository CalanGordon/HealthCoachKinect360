// Who stands before the Kinect: the floor, the room without anyone in it, and which places of a depth picture show the
// player, with what can be measured of a player without telling one limb from another. No xsdk call in it.
//
// All of it is in the room's own directions: metres, x to the player's right, y up from the floor and z towards the
// sensor, which stands at 0. That is a mirror's view, as src/figure.h draws it.

#ifndef APP_OUTLINE_H
#define APP_OUTLINE_H

#include <stdbool.h>
#include <stdint.h>

#include "depth.h"
#include "vec.h"

enum { OUTLINE_PLACES = DEPTH_ROWS * DEPTH_COLUMNS };

typedef struct {
	// The room's directions as the sensor has them (src/depth.h), each 1 long: the player's right, up, and away from the
	// sensor. The lens above the floor, metres, and whether that floor was seen or is only supposed.
	Vec right, up, away;
	float high;
	bool floor;

	// The last picture, millimetres; where each of its places is, for those that say something; and 1 for the player's.
	uint16_t mm[OUTLINE_PLACES];
	float x[OUTLINE_PLACES], y[OUTLINE_PLACES], z[OUTLINE_PLACES];
	uint8_t player[OUTLINE_PLACES];
	uint32_t count;

	// Whether somebody is there, and since how many pictures nobody has been.
	bool seen;
	uint32_t unseen;
	// Of the player: the skin that shows, square metres; its middle; the box around it; and the top of the head, or of
	// whatever is highest, but for a stray place or two.
	float area;
	Vec middle;
	Vec least, most;
	float top;

	// The room without anyone, millimetres, 0 where it isn't known yet; what may take its place, and since how many
	// pictures it has stood there.
	uint16_t room[OUTLINE_PLACES];
	uint16_t next[OUTLINE_PLACES];
	uint16_t stood[OUTLINE_PLACES];
	uint32_t pictures;

	// Which group of neighbouring places each belongs to, 0 for none, and room to find them.
	uint16_t group[OUTLINE_PLACES];
	uint16_t queue[OUTLINE_PLACES];
} Outline;

void outline_start(Outline *outline);
// Takes the next picture (src/depth.h), with the way up in the sensor's own directions, as its accelerometer has it.
// Returns whether a player is seen.
bool outline_take(Outline *outline, const uint16_t mm[OUTLINE_PLACES], Vec up);
// The sensor has been moved: the room and the floor are to be learnt again.
void outline_forget_room(Outline *outline);

// Where a place of the picture would be in the room if it were so far off, millimetres.
Vec outline_place(const Outline *outline, uint32_t column, uint32_t row, float mm);
// A place in the room as the sensor has it, and as its picture shows it: false if the picture doesn't.
Vec outline_to_lens(const Outline *outline, Vec at);
bool outline_seen_at(const Outline *outline, Vec at, float *column, float *row, float *far);

#endif
