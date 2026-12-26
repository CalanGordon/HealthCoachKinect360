// Whoever stands before the Kinect, as the coach is told of them: made of one depth picture after another by src/outline.c,
// which finds them, src/follow.c, which follows their joints, src/reps.c, which counts what they do, src/mirror.c, which
// makes them fit to be drawn, and src/sight.c, which does so of all that the sensor sees. No xsdk call in it.

#ifndef APP_PLAYER_H
#define APP_PLAYER_H

#include <stdbool.h>
#include <stdint.h>

#include "figure.h"
#include "follow.h"
#include "glance.h"
#include "mirror.h"
#include "moves.h"
#include "outline.h"
#include "reps.h"
#include "sight.h"

// The poses of an exercise's round that the player is tried in.
enum { PLAYER_TRIES = 6 };

// How well they stand before the sensor.
typedef enum {
	PLAYER_NOBODY,
	// So near that they don't fit the picture; so far off that it says little of them.
	PLAYER_NEAR,
	PLAYER_FAR,
	// Partly beyond the picture's left or right edge, its upper one or its lower one.
	PLAYER_ASIDE,
	PLAYER_HEAD_OUT,
	PLAYER_FEET_OUT,
	// The same where they would fit, but the sensor looks too far down, or up.
	PLAYER_LOOKS_LOW,
	PLAYER_LOOKS_HIGH,
	// Sitting, or on their feet behind something that hides their legs.
	PLAYER_SITS,
	PLAYER_LEGS_HIDDEN,
	PLAYER_WELL,
	PLAYER_STANDS,
} PlayerStand;

// Which side of them the sensor sees.
typedef enum {
	PLAYER_ANY_SIDE,
	PLAYER_FRONT,
	PLAYER_LEFT_SIDE,
	PLAYER_BACK,
	PLAYER_RIGHT_SIDE,
	PLAYER_SIDES,
} PlayerSide;

// What the coach has the player do. The counting begins anew with every new `turn`, and stands still while it isn't wanted.
typedef struct {
	MoveId move;
	int side;
	uint32_t turn;
	bool counting;
	// Whether the picture of all that the sensor sees is wanted.
	bool sight;
} PlayerTask;

// What is told of one picture.
typedef struct {
	// Which picture it is, from 1.
	uint32_t number;
	// Whether there is almost nothing in it nor in those before, as in a sensor's first seconds, or with something over its lens; and
	// whether most of whoever is there is behind somebody or something nearer: all of them, if the stand says that nobody is there.
	bool dark;
	bool hidden;
	PlayerStand stand;
	// PLAYER_ANY_SIDE while nobody is there or nobody knows.
	PlayerSide side;
	// Metres from the sensor to their middle.
	float away;
	Body body;
	// Whether that is a body as far as can be told: it fits what is seen of them, and isn't folded up as nobody can be. Else it isn't shown.
	bool known;
	// The turn that was counted; whether its exercise has repetitions; how many there were; how far along the way from the
	// one end of it to the other they are, and how unlike the coach's poses, metres (src/reps.h).
	uint32_t turn;
	bool counts;
	uint32_t count;
	float at;
	float reach;
	float unlike;
	// How it is done, by the list of what is looked for in it (src/form.h): how many tries weren't one, and how many there have been
	// since one was; whether it is a pose that is held, or an exercise that is only kept up, for as many seconds as it has been; and
	// what to say to them, or NULL.
	uint32_t misses;
	uint32_t missed_on_end;
	bool holds;
	float held;
	const char *say;
	// For the log: how far they came with each thing on that list at the last try, and how unlike the coach they were then, metres.
	float told[WANTS_MAX];
	float told_unlike;
	Mirror mirror;
	// SIGHT_OFF while nobody wants it.
	Sight sight;
} PlayerView;

typedef struct {
	Outline outline;
	// What the net looked at and what it said last, which way they face by that, and how many seconds ago it was.
	GlanceView look;
	Glance glance;
	Facing facing;
	float unlooked;
	Follower follower;
	Reps reps;
	MirrorMaker maker;
	SightMaker sight;
	PlayerTask task;
	Skeleton tries[PLAYER_TRIES];
	uint32_t try_count;
	// Whether the hips are low all through that round, as on the mat or at a wall.
	bool low_move;
	uint32_t number;
	// How they seem to stand in the last picture. How they are told to stand, whether there is told to be almost nothing in the pictures and
	// whether something is told to hide them; and in how many pictures on end each has seemed otherwise. `asked_for` counts those as well in
	// which it only seems to be something else of whoever is cut off, or nothing while they are down.
	PlayerStand seems;
	PlayerStand stand;
	uint32_t stand_for;
	uint32_t asked_for;
	bool dark;
	uint32_t dark_for;
	bool hidden;
	uint32_t hidden_for;
	PlayerSide side;
	uint32_t side_for;
	// The way up by the accelerometer, smoothed; as it has been, at rest, since the room was last learnt anew, for how many seconds of rest that is
	// known, up to a minute; and as it was when it last had turned.
	Vec up, learnt_up, held_up;
	float learnt_for;
	// For how many seconds the sensor has been on the move, but for moments, and at rest since; and whether it has turned so far
	// meanwhile that the room was learnt anew.
	float moves_for, rests_for;
	bool tilted;
} Player;

void player_start(Player *player);
// What to look for from the next picture on.
void player_set(Player *player, const PlayerTask *task);
// The next picture (src/depth.h), `passed` seconds after the last one, with the way up in the sensor's own directions as its
// accelerometer has it.
void player_take(Player *player, const uint16_t mm[OUTLINE_PLACES], Vec up, float passed, PlayerView *view);
// The room and the floor are to be learnt again, as something else has changed them than the player; and who the player is.
void player_forget_room(Player *player);

const char *player_stand_name(PlayerStand stand);
const char *player_side_name(PlayerSide side);

#endif
