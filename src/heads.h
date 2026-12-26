// People by their heads: a ball with shoulders below it, which few other things in a room are, and none that stirs by itself. Of
// whoever sits behind a table that is about all there is to see, and too little for src/outline.c to know them by. No xsdk call
// in it.

#ifndef APP_HEADS_H
#define APP_HEADS_H

#include <stdbool.h>
#include <stdint.h>

#include "depth.h"

enum {
	// The heads that are kept in sight at once, at most: chairs' backs and what stands on shelves look like some, too.
	HEADS_MAX = 8,
	// What of a head is measured each time: its left edge, its right one, and how far off it is.
	HEAD_MARKS = 3,
};

// A head in the small depth picture (src/depth.h): the place of its middle, and how far off its skin is, millimetres.
typedef struct {
	float column, row, mm;
} Head;

typedef struct {
	Head head;
	// Where it is measured, as a head's middle is found now here and now there; its marks there, as they are as a rule and as they
	// are now, smoothed; and how often each could be measured, as an arm beside the head hides that edge.
	Head at;
	float usual[HEAD_MARKS], now[HEAD_MARKS];
	uint32_t measured[HEAD_MARKS];
	// How often it has been seen, and how often on end it hasn't been since; and in how many looks on end it has been elsewhere
	// than as a rule.
	uint32_t seen, missed;
	uint32_t moves;
} HeadSeen;

typedef struct {
	HeadSeen one[HEADS_MAX];
	uint32_t count;
} Heads;

// Looks for heads everywhere in the picture, and at how those that it saw before have moved.
void heads_look(Heads *heads, const uint16_t mm[DEPTH_ROWS * DEPTH_COLUMNS]);
// Whether a head moves, which nothing does that only looks like one.
bool heads_stirs(const HeadSeen *seen);
// Whether a place of the picture is the middle of a head.
bool heads_is(const uint16_t mm[DEPTH_ROWS * DEPTH_COLUMNS], int32_t column, int32_t row);

// How many places of the small picture so many millimetres are, across or down, at a distance, millimetres.
static inline int32_t heads_places(int32_t along, uint32_t far)
{
	// The lens takes in a 144th of the distance with every place.
	const int32_t half = (int32_t)far / 2;
	return (along * 144 + (along < 0 ? -half : half)) / (int32_t)far;
}

#endif
