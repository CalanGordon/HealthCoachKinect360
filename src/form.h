// What is looked for in each exercise, be it a squat or a pose that is held: every one of them has a list of its own (src/form.c).
// Each entry is a sign that somebody's joints give, such as how far the thighs are from upright or how far the trunk leans; what it
// must come to, held against the coach's own, who shows how it is done; and what to say to whoever lacks it. src/reps.c goes by
// these lists: what lacks something is no repetition, and a pose that does isn't held. No xsdk call in it.

#ifndef APP_FORM_H
#define APP_FORM_H

#include <stdbool.h>
#include <stdint.h>

#include "follow.h"
#include "moves.h"

// Angles are in degrees, heights and lengths in metres as on a person of 1.75 m. Of two limbs `BOTH` is the one that has it less, so
// that the other has it as well, and `ONE` is the one that has it more.
typedef enum {
	// How far the thighs are from hanging straight down, 0 for whoever stands, 90 for level: both on average, or what the hips' height
	// tells of them if that is more; and the one that is farther.
	SIGN_THIGHS,
	SIGN_THIGH_ONE,
	// How far the knees are bent: 0 for straight.
	SIGN_KNEE_BOTH,
	SIGN_KNEE_ONE,
	// How far the upper arms are from hanging straight down: 90 for level, 180 for straight up.
	SIGN_ARM_BOTH,
	SIGN_ARM_ONE,
	// How far the trunk leans, whichever way; how much farther than the thighs do, 0 for no farther, which tells a bow from a squat;
	// how far it leans only to a side; and how far the head does.
	SIGN_LEAN,
	SIGN_BOWED,
	SIGN_LEAN_ASIDE,
	SIGN_HEAD_ASIDE,
	// How far the shoulders are turned against the hips.
	SIGN_TURN,
	// How steeply the line from the waist to the head rises: 0 for lying flat.
	SIGN_RISE,
	// How far the body is from one straight line from the chest to the feet; and how far a thigh is drawn up to the chest from where it
	// goes on straight.
	SIGN_FOLD,
	SIGN_DRAWN_UP,
	// How far a leg is out to its side.
	SIGN_LEG_OUT,
	// How high the hips are, the chest, and the lower foot; and how much higher the one foot is than the other.
	SIGN_HIPS_HIGH,
	SIGN_CHEST_HIGH,
	SIGN_FEET_HIGH,
	SIGN_FOOT_HIGHER,
	// How far the feet are apart from side to side, and from front to back; the hands from each other; and the hand that is farther
	// from its shoulder.
	SIGN_FEET_WIDE,
	SIGN_FEET_LONG,
	SIGN_HANDS_WIDE,
	SIGN_REACH,
	SIGNS,
} Sign;

typedef enum {
	WANT_NOTHING,
	// It must go so much of the way that the coach's goes from rest to there, 1 for all of it.
	WANT_GOES,
	// It mustn't be so much more than the coach's is at the same point of the way; or less; or either.
	WANT_NOT_ABOVE,
	WANT_NOT_BELOW,
	WANT_ABOUT,
	// A height: where it is at rest it mustn't be so much lower than the coach's.
	WANT_RESTS,
} WantKind;

typedef struct {
	WantKind kind;
	Sign sign;
	float much;
	// In few words, for they stand beside the player.
	const char *say;
} Want;

enum { WANTS_MAX = 4 };

// An exercise's list, and the coach's signs for each entry: at rest, and at the near and the far end of the exercise.
typedef struct {
	const Want *wants;
	uint32_t count;
	bool mat;
	float rest[WANTS_MAX];
	float there[2][WANTS_MAX];
} Form;

// The player's for each entry; and whether enough of them is seen to tell. A height goes from where theirs was at rest, as people
// are built otherwise than the coach, and the floor isn't known to the centimetre.
typedef struct {
	float sign[WANTS_MAX], rest[WANTS_MAX];
	bool seen[WANTS_MAX];
} FormSeen;

const Want *form_wants(MoveId move, uint32_t *count);
// A sign, by joints that belong to a person of so much of 1.75 m; and what it is called in the log.
float form_sign(Sign sign, const Vec joint[JOINTS], float size);
const char *form_sign_name(Sign sign);
// Whether joints lie so that they can't be anybody's, the trunk folded up under the head: the tracker has lost its way.
bool form_broken(const Vec joint[JOINTS]);
// Whether a sign is a height above the floor.
bool form_is_height(Sign sign);

// The coach's side of it, by their joints at rest, at the near end and at the far one.
void form_start(Form *form, MoveId move, const Vec rest[JOINTS], const Vec near[JOINTS], const Vec far[JOINTS]);
// Another of the coach's poses, for an exercise without two ends: each sign's far one is wherever it is farthest from rest.
void form_widen(Form *form, const Vec joint[JOINTS]);
// The player's signs as a picture has them. Their heights at rest are for the caller to keep, form_rest a help with it.
void form_see(const Form *form, const Body *body, FormSeen *now);
// Takes down a height at rest, a picture on: how far it has been of late to that side from which the coach's goes to an end; or anew,
// what it is now.
void form_rest(const Form *form, bool anew, float passed, FormSeen *now);
// How far an entry has come to one of the ends, 0 to 1 and beyond.
float form_gone(const Form *form, const FormSeen *now, uint32_t entry, bool far);
// Whether an entry is as it should be at one of the ends. What isn't seen is passed over by the rest: which entry with a limit is
// farthest beyond it there; and which of all is lacked most, those first, or WANTS_MAX if none is.
bool form_has(const Form *form, const FormSeen *now, uint32_t entry, bool far);
uint32_t form_wrong(const Form *form, const FormSeen *now, bool far);
uint32_t form_lacks(const Form *form, const FormSeen *now, bool far);

#endif
