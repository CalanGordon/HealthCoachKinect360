// How many repetitions of an exercise somebody has done, by their joints. An exercise goes back and forth between two of
// its poses, the two of the coach's round that are farthest apart; so what is counted is how often the player has gone
// from about the one to about the other, and the coach's own round says how many repetitions that makes. Few go as far as
// the coach does: whoever goes out and comes back is held to where they turned last. But each exercise has its own list of
// what must be right for one to count (src/form.h), and whoever comes back without that is told what was missing. A pose
// that is held has such a list, too: only while all of that is right does its time go on. No xsdk call in it.

#ifndef APP_REPS_H
#define APP_REPS_H

#include <stdbool.h>
#include <stdint.h>

#include "follow.h"
#include "form.h"
#include "moves.h"

enum { REPS_ROUND = 24 };

// Somebody who goes some of the way of an exercise and comes back, be it one or not.
typedef struct {
	// Whether they are watched for one; and whether it is over, so that they have to be back first, or go out anew from the nearest that
	// they have come since.
	bool on, over;
	float near;
	// To which side it goes, or 0; how far what has come farthest of the things that are looked for has, and how far they are out by that
	// and by their posture; for how many seconds; and how often they had come to an end as it began.
	int side;
	float signs, out;
	float lasts;
	uint32_t ways;
	// Of each thing that must go somewhere, shares of the coach's way: the least that it has been of late, the most it has been in this
	// try, and the most that it has risen in it from that least.
	float low[WANTS_MAX], most[WANTS_MAX], rise[WANTS_MAX];
	// At the farthest: what was that mustn't be, or WANTS_MAX; what each thing was, and whether it could be seen; and how unlike the coach's
	// poses they were.
	uint32_t wrong;
	float sign[WANTS_MAX];
	bool saw[WANTS_MAX];
	float unlike;
} Try;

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
	// The lower ankle's height in each of those poses, metres; and whether that and the hips' height tell how far the player is. And
	// whether only their feet tell it, by how far they are apart.
	float heel[REPS_ROUND];
	bool heels, feet;
	// Whether how far the hips have come down tells it by itself, for whoever's legs can't be seen; and the least that they had, share of the
	// coach's way, since the player was last where it begins. Whoever leans to and fro on a seat goes some of the coach's way, but they
	// stay where they are.
	bool hips;
	float hips_least;
	// How far the trunk may lean, degrees, before they are looked at as if it leaned no farther: the coach's most, where the list has a limit of
	// its own for the player's.
	float leans;
	// For how many seconds they have been down on a knee; and whether they have in the try under way.
	float kneels_for;
	bool kneels;
	// How high the player's own lower ankle and hips are at rest, metres on a person of 1.75 m.
	float low_heel, low_hips;
	// How far to either side the coach's hips go, metres; how fast the player can go at the most, in ways a second; and for how
	// many seconds they must have got somewhere before it counts.
	float roams;
	float fastest;
	float dwell;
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
	// And for how many seconds since then their hips have been up, where they have to go down, and how far down they had been, shares of the coach's way.
	float up_for;
	float deepest;
	// Whether they have been where it begins, if they go out and back. Where they keep still, and for how many seconds they have; how
	// long ago they did where the coach begins; and for how many seconds they have been doing something else.
	bool settled;
	float still, still_for;
	float rested;
	float else_for;
	// The end they seem to have come to, and for how many seconds they have.
	int coming;
	float coming_for;
	// The end they were at last, -1 for the near one, 1 for the far one, 0 for neither yet; and how often they have come to
	// one since.
	int end;
	uint32_t ways;
	uint32_t count;
	// How far they went at each end since they came there, all of them, and without the arms; and what share of the coach's way the
	// last one was.
	float least, most;
	float rest_least, rest_most;
	float reach;
	// What is looked for in the exercise, what the player has of it, and which of it they lack for the end they are nearest to,
	// WANTS_MAX for nothing.
	Form form;
	FormSeen seen_form;
	uint32_t lacks;
	// The try under way, and where `at` was before it.
	Try try_;
	float try_from;
	// How many tries there have been, and how many weren't one; what the last of these lacked, WANTS_MAX if one has been counted since;
	// how many there have been since one was; and how far each thing came in the last try, be it counted or not: hundredths of the coach's
	// way for what must go somewhere, else the sign itself; TOLD_UNSEEN if it wasn't seen.
	uint32_t tries;
	uint32_t misses;
	uint32_t missed;
	uint32_t missed_on_end;
	float told[WANTS_MAX];
	// And how unlike the coach's poses it was at the farthest, metres.
	float told_unlike;
	// The same of the one under way, all since the last was told: how far each has come, or what it was when they were farthest out;
	// and how far that was.
	float went[WANTS_MAX];
	float went_out, went_unlike;
	// Of a pose that is held, or an exercise that is only kept up: whether it can be told that it is; for how many seconds it has
	// been; since how many each thing looked for was last as it should be, and for how many the coach leaves it at the most; for how many
	// it has been so, less those without, and must have been before it counts, and how many of these are yet to be counted; what each
	// is on average over the last moments, and whether it was seen in the last picture; and for how many seconds on end something has
	// been lacking.
	bool holds;
	float held;
	float since[WANTS_MAX], pause[WANTS_MAX];
	float there_for[WANTS_MAX], stays[WANTS_MAX];
	float owed;
	float smooth[WANTS_MAX];
	bool had[WANTS_MAX];
	float wrong_for;
	// Where their hips were of late, metres, if they were seen in the last picture; whether they have been out of sight; and for
	// how many more seconds they count as walking about.
	bool placed, lost;
	Vec where;
	float goes;
} Reps;

#define TOLD_UNSEEN (-1.0f)

void reps_start(Reps *reps, MoveId move, int side);
// The player's joints a picture on, `passed` seconds after the last. Returns whether that finished a repetition.
bool reps_take(Reps *reps, const Body *body, float passed);
// What to tell them, in few words: what the pose that they hold lacks, or what their last try did if none has been counted since;
// or NULL.
const char *reps_say(const Reps *reps);

#endif
