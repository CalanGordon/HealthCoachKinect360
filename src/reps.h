// How many repetitions of an exercise somebody has done, by their joints. An exercise goes back and forth between two of
// its poses, the two of the coach's round that are farthest apart; so what is counted is how often the player has gone
// from about the one to about the other, and the coach's own round says how many repetitions that makes. No xsdk call in
// it.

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
	// Whether the exercise has repetitions to count: one that is held hasn't.
	bool counts;
	// The coach's round, and the two of its poses that are farthest apart.
	Posture round[REPS_ROUND];
	uint32_t near, far;
	// Repetitions to each time the player has gone all the way, one way or the other.
	float each;
	// How far the player is on the way from the near pose to the far one, 0 to 1, and beyond where they go farther than the
	// coach; how unlike the coach they are at that, metres; and whether enough of them is seen to tell.
	float at;
	float unlike;
	bool seen;
	// Whether they have begun, and whether that was somewhere between the two.
	bool begun, between;
	// The end they were at last, -1 for the near one, 1 for the far one, 0 for neither yet; and how often they have come to
	// the other one since.
	int end;
	uint32_t ways;
	uint32_t count;
	// How far they went at each end since they came there, and what share of the coach's way the last one was.
	float least, most;
	float reach;
} Reps;

void reps_start(Reps *reps, MoveId move, int side);
// The player's joints a picture on. Returns whether that finished a repetition.
bool reps_take(Reps *reps, const Body *body);

#endif
