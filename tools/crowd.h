// Drawn people by the hundred thousand, for tools/learn.py to learn from: somebody of any build, in any clothes, does anything before a
// sensor that stands anywhere (tools/crowd.c).

#ifndef TOOLS_CROWD_H
#define TOOLS_CROWD_H

#include <stdbool.h>
#include <stdint.h>

#include "../src/figure.h"
#include "../src/moves.h"
#include "../src/outline.h"
#include "../src/scene.h"
#include "dice.h"
#include "sample.h"

// What somebody does, a Sample's `what`. Below MOVES it is that exercise (src/moves.h), as the coach does it or some of the way, by
// anybody's lights. The others begin at 40. `crowd names` prints all of them with their numbers.
typedef enum {
	// Of their own, not the coach's: any depth, any stance, the arms anywhere.
	DOES_SQUAT = 40,
	// On their feet, the arms anywhere, the legs together, apart, crossed or at ease.
	DOES_STAND,
	DOES_WALK,
	// The arms of one exercise with the legs of another.
	DOES_MIX,
	// Down for something, or to a shoe.
	DOES_BEND,
	// On one knee, or on both.
	DOES_KNEEL,
	// On a chair or a sofa; and on the floor.
	DOES_SIT,
	DOES_SIT_LOW,
	// On the way from one to another, down to the mat or up from it above all.
	DOES_BETWEEN,
	// On one leg, the other raised ahead, aside or behind, straight or bent.
	DOES_ONE_LEG,
	// Down over one leg, the other far behind it or far aside.
	DOES_LUNGE,
	DOES_END,
} Doing;

// Its name, or NULL if the number means nothing.
const char *crowd_does(uint32_t what);

// Something that somebody does for a while (tools/crowd_act.c): `phase` goes once through it from 0 to 1, and round again.
typedef struct {
	// A Sample's `what`; and what it is made of.
	uint32_t what;
	uint32_t kind;
	MoveId move;
	int side;
	float far;
	// All that is particular to how they do it is thrown anew by these every time, and falls the same.
	Dice style;
	// How high what they sit on is, on somebody of 1.75 m, metres.
	float seat;
} CrowdAct;

// Chooses what they do; without something to sit on nobody sits, but on the floor.
void crowd_act_any(Dice *dice, bool can_sit, CrowdAct *act);
// The figure at a moment of it. It stands on its own floor, as src/figure.h has it, facing the sensor.
void crowd_act_at(const CrowdAct *act, float phase, Skeleton *figure);

// A sample with the pictures that it is made of.
typedef struct {
	uint16_t mm[OUTLINE_PLACES];
	// Which places are the player's, and which of them the finder takes for theirs.
	bool player[OUTLINE_PLACES], taken[OUTLINE_PLACES];
	// Where the joints are in the picture, places, -1 for those that aren't.
	float column[JOINTS], row[JOINTS];
	Scene scene;
	Sample sample;
} CrowdLook;

// What the finder made of some pictures: in how many somebody could be found, in how many it had nobody, and in how many somebody or
// something else above all. Of the others, the shares of the player's places that it missed and of what it took that were wrong, added up,
// and in how many each was more than a tenth.
typedef struct {
	uint32_t pictures, lost, elsewhere, good, much_missed, much_wrong;
	double missed, wrong;
} CrowdFound;

// One drawn person after another (tools/crowd_film.c), by a seed: most in films of some seconds, in which src/outline.c finds them by
// itself among their furniture, the others for one picture each, with what it does wrong made up.
typedef struct {
	uint32_t seed, number;
	// Of the film that is running: how many pictures it has left, and what goes on in it.
	uint32_t left;
	struct CrowdFilm *film;
	// What the finder made of the films, and what is made up for the single pictures: the one ought to be like the other.
	CrowdFound films, singles;
} Crowd;

bool crowd_start(Crowd *crowd, uint32_t seed);
void crowd_next(Crowd *crowd, CrowdLook *look);

// A picture of samples to look at, or of one, large; false if it can't be written. For whoever has stb_image_write.h.
bool crowd_draw(const CrowdLook *looks, uint32_t count, const char *path);

#endif
