// How far points of a player's skin are from the cones that src/follow.c's figure is made of, and how those would have to
// move to touch them. Next to that all else in following a player is little, so it is done for four points at a time
// (src/four.h). No xsdk call in it.

#ifndef APP_TOUCH_H
#define APP_TOUCH_H

#include <stdint.h>

#include "vec.h"

enum {
	TOUCH_CONES = 15,
	// So many points together at most; and with what fills up the last four of each cone's.
	TOUCH_MOST = 320,
	TOUCH_ROOM = TOUCH_MOST + 64,
};

// A cone where it is now: from `from` along `along`, its thickness there and by how much more it is at the other end. `over`
// is `along` over the square of its length, and `per` one over that.
typedef struct {
	_Alignas(16) Vec from;
	float r;
	Vec along;
	float more;
	Vec over;
	float per;
} TouchCone;

typedef struct {
	// Where each is, and the way from the lens to it, 1 long.
	_Alignas(16) float x[TOUCH_ROOM];
	float y[TOUCH_ROOM], z[TOUCH_ROOM];
	float way_x[TOUCH_ROOM], way_y[TOUCH_ROOM], way_z[TOUCH_ROOM];
	uint32_t count;
} TouchPoints;

// How far each of so many points is from the cone it is nearest to, metres, and which one that is.
typedef struct {
	_Alignas(16) float off[TOUCH_ROOM];
	uint32_t cone[TOUCH_ROOM];
} TouchNearest;

// Points in the order of the cones they are nearest to. Each cone's are whole fours, and begin at `begin`; what fills them up
// is far from everything.
typedef struct {
	TouchPoints points;
	uint32_t begin[TOUCH_CONES + 1];
} TouchSorted;

// How something would have to move, added up by how much each who asks for it counts, and how much they count together.
typedef struct {
	_Alignas(16) Vec sum;
	float weight;
} TouchPull;

// What a cone's points ask of it: all together, and once more by how far along it each of them touches it, 0 to 1. That much is
// asked of its end, and the rest of where it begins.
typedef struct {
	TouchPull all, end;
} TouchAsked;

// Works out the ways to points from a lens that is `high` metres above the floor.
void touch_look(TouchPoints *points, float high);
// The nearest of all the cones.
void touch_nearest(const TouchCone cones[TOUCH_CONES], const TouchPoints *points, TouchNearest *nearest);
// How far points are from the nearest of some cones: farther than anything to begin with, and then no farther than from those
// from `first` to before `end`.
void touch_nowhere(const TouchPoints *points, float off[TOUCH_ROOM]);
void touch_off(const TouchCone *cones, uint32_t first, uint32_t end, const TouchPoints *points, float off[TOUCH_ROOM]);
void touch_sort(const TouchPoints *points, const uint32_t cone[TOUCH_ROOM], TouchSorted *sorted);
// A point that is farther than `stray` from its cone asks nothing; beyond `sigma` it asks ever less.
void touch_ask(const TouchCone cones[TOUCH_CONES], const TouchSorted *sorted, float sigma, float stray,
	TouchAsked asked[TOUCH_CONES]);

#endif
