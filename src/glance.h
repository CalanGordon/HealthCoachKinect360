// Where somebody's joints are and which way they face, at one glance: by one depth picture, without a memory of those before it. A
// small net of sums says so, that was shown hundreds of thousands of people, drawn ones and real ones, small and tall, in all kinds
// of clothes and from every side, and told where their joints were (tools/learn.py); what it has come to is data/glance.bin. The
// figure that src/follow.c fits to the picture goes by it: left to itself that takes a wide shirt for an arm, loses one of two legs
// that stand close together, and folds up. No xsdk call in it.

#ifndef APP_GLANCE_H
#define APP_GLANCE_H

#include <stdbool.h>
#include <stdint.h>

#include "joints.h"
#include "outline.h"
#include "vec.h"

enum {
	// What it looks at: so many cells wide and as many high, together so many millimetres.
	GLANCE_WIDE = 64,
	GLANCE_CELLS = GLANCE_WIDE * GLANCE_WIDE,
	GLANCE_MM = 2400,
	GLANCE_PLANES = 3,
	GLANCE_EXTRAS = 8,
	// The ways to face that it tells apart: 0 is to the sensor, and each next one 30 degrees farther to the player's own right.
	GLANCE_TURNS = 12,
	// Where the joints are it says once for each of so many ways to face, 90 degrees from each other, the first to the sensor: seen
	// from behind somebody looks much the same as from before, but their left hand is where the right one would be.
	GLANCE_SIDES = 4,
};

// The player alone, as if looked at from straight before them, however high the sensor stands and however it is tilted. Rows go from
// the highest to the lowest and columns to the player's right as they face the sensor; `middle` is in the middle of it.
typedef struct {
	// [0] What share of a cell the player's skin covers, 0 to 1. [1] How much nearer to the sensor than the middle it is there, metres,
	// -1 to 1. [2] 1 where the sensor can't tell whether they are there, because that is outside its picture or behind something
	// nearer; a half where it says nothing; 0 where it can, and where they are.
	_Alignas(16) float plane[GLANCE_PLANES][GLANCE_CELLS];
	// The middle above the floor, metres, or 1 if the floor isn't known; whether it is; a third of how far off the middle is; how much
	// higher than it the lens is, the player's top, and their lowest; and whether the picture's edge cuts them off there: above, below.
	float extra[GLANCE_EXTRAS];
	Vec middle;
} GlanceView;

typedef struct {
	// For each of the sides, where each joint is in the room, metres, and how far off that is on average, metres: little where it is
	// sure, much where it only supposes.
	Vec joint[GLANCE_SIDES][JOINTS];
	float off[GLANCE_SIDES][JOINTS];
	// How likely it is that they face each way, together 1.
	float turn[GLANCE_TURNS];
	// How big they are against somebody of 1.75 m, whether they stand or not.
	float size;
} Glance;

// Which way they face, held over time: nobody turns round between two pictures, and most who work out look at the television.
typedef struct {
	float likely[GLANCE_TURNS];
	// The same, by whether the net sees which way it is or takes before for behind; and by whether they stand still or are turning, to
	// one side or to the other.
	float state[2][3][GLANCE_TURNS];
	// Radians to their own right, 0 to the sensor, from -pi to pi; and how likely it is that it is that way, give or take 45 degrees.
	float turned, sure;
	// Whether it is known where they were a picture ago, and where that was; and how they walk, metres a second.
	bool walked;
	Vec at, goes;
} Facing;

// What the net looks at; false if there is too little of the player to see.
bool glance_look(const Outline *outline, GlanceView *view);

// Reads what the net has learnt, which takes some milliseconds; the first glance does so if nobody has asked for it before. NULL if that
// is as it must be, or else what is wrong with it: nothing is said then, every `off` is 9 m and every way to face as likely as the next.
const char *glance_open(void);
// Nothing is said from now on, for this reason, as if the net couldn't be read: whoever finds that it says something else here than where it
// learnt has it kept out of the figure's way, which is then followed by the picture alone. NULL takes that back.
void glance_refuse(const char *why);
// What it says. Only one thread may ask at a time.
void glance_think(const GlanceView *view, Glance *glance);
// For trying that where it runs: a picture that is stored beside the net, and what it said of that where it learnt; and by how much two
// glances differ at most, in metres or whatever else a number of theirs is.
void glance_stored(GlanceView *view, Glance *glance);
float glance_apart(const Glance *a, const Glance *b);

// Which way a body faces by where its joints are, as Facing has it: by the line from the left hip and shoulder to the right ones, or, if
// that stands upright as in a side plank, by where the chest looks. False if neither says so.
bool glance_facing(const Vec joint[JOINTS], float *turned);

void facing_start(Facing *facing);
// Where their middle is so many seconds after it was last told: whoever walks looks where they go.
void facing_walk(Facing *facing, Vec middle, float passed);
void facing_take(Facing *facing, const Glance *glance, float passed);
// For a picture in which a figure that faces as they are believed to doesn't fit them: whoever is believed to look away may not do so.
void facing_doubt(Facing *facing, float passed);
// The joints of somebody who faces that way.
void glance_joints(const Glance *glance, float turned, Vec joint[JOINTS], float off[JOINTS]);

#endif
