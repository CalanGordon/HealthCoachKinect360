// How many repetitions of an exercise somebody has done, by their joints. An exercise goes back and forth between two of
// its poses, the two of the coach's round that are farthest apart; so what is counted is how often the player has gone
// from about the one to about the other, and the coach's own round says how many repetitions that makes. Few go as far as
// the coach does: whoever goes out and comes back is held to where they turned last. No xsdk call in it.

#ifndef APP_REPS_H
#define APP_REPS_H

#include <stdbool.h>
#include <stdint.h>

#include "follow.h"
#include "moves.h"

enum { REPS_ROUND = 24 };

typedef struct {
	MoveId move;
	int side;
	// Whether the exercise has repetitions to count: one that is held hasn't. And whether it goes from one side to the
	// other, through the middle, and not out and back.
	bool counts, swaps;
	// The coach's round, as the side it is for does it and as the other would, if it is for one side; and the two of its
	// poses that are farthest apart.
	Posture round[2][REPS_ROUND];
	uint32_t sides;
	uint32_t near, far;
	// How far those are apart, metres, by the arms and by all the rest; and what the arms count for, 0 to 1.
	float arms_way, rest_way;
	float arms;
	// The lower ankle's height in each of those poses, metres; and whether that tells how far the player is as much as all the
	// rest does. And whether only their feet tell it, by how far they are apart.
	float heel[REPS_ROUND];
	bool heels, feet;
	// How far to either side the coach's hips go, metres; how fast the player can go at the most, in ways a second; and for how
	// many seconds they must have got somewhere before it counts.
	float roams;
	float fastest;
	float holds;
	// Repetitions to each time the player has gone all the way, one way or the other.
	float each;
	// How far the player is on the way from the near pose to the far one, 0 to 1, and beyond where they go farther than the
	// coach; how unlike the coach they are at that, metres; and whether enough of them is seen to tell.
	float at;
	float unlike;
	bool seen;
	// Whether they have begun; and how far they have come back since they were at an end last, on the same way, and for how many
	// seconds they have been in the middle or beyond.
	bool begun;
	float back;
	float back_for;
	// The end they seem to have come to, and for how many seconds they have.
	int coming;
	float coming_for;
	// The end they were at last, -1 for the near one, 1 for the far one, 0 for neither yet; and how often they have come to
	// one since.
	int end;
	uint32_t ways;
	uint32_t count;
	// How far they went at each end since they came there, all of them, without the arms, and by the height of their hips in
	// metres; and what share of the coach's way the last one was.
	float least, most;
	float rest_least, rest_most;
	float hips_least, hips_most;
	float reach;
	// Where their hips were of late, metres, if they were seen in the last picture; whether they have been out of sight; and for
	// how many more seconds they count as walking about.
	bool placed, lost;
	Vec where;
	float goes;
} Reps;

void reps_start(Reps *reps, MoveId move, int side);
// The player's joints a picture on, `passed` seconds after the last. Returns whether that finished a repetition.
bool reps_take(Reps *reps, const Body *body, float passed);

#endif
