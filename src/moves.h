// The exercises: what each is called, how it is told, and how the figure shows it. No xsdk call in it.

#ifndef APP_MOVES_H
#define APP_MOVES_H

#include <stdbool.h>
#include <stdint.h>

#include "figure.h"

typedef enum {
	MOVE_NONE,
	// On the feet, for the heart.
	MOVE_MARCH,
	MOVE_STEP_TOUCH,
	MOVE_JACKS,
	MOVE_HIGH_KNEES,
	MOVE_BUTT_KICKS,
	MOVE_BOXING,
	MOVE_SKATERS,
	// Strength.
	MOVE_SQUAT,
	MOVE_LUNGE,
	MOVE_PUSH_UP,
	MOVE_KNEE_PUSH_UP,
	MOVE_BRIDGE,
	MOVE_WALL_SIT,
	MOVE_CALF_RAISE,
	MOVE_SIDE_LEG,
	// The middle.
	MOVE_PLANK,
	MOVE_SIDE_PLANK,
	MOVE_CRUNCH,
	MOVE_CLIMBERS,
	MOVE_DEAD_BUG,
	MOVE_BIRD_DOG,
	MOVE_SUPERMAN,
	MOVE_BICYCLE,
	// Loosening and stretching.
	MOVE_ARM_CIRCLES,
	MOVE_TWIST,
	MOVE_HIP_CIRCLES,
	MOVE_NECK,
	MOVE_CHEST,
	MOVE_SIDE_REACH,
	MOVE_FOLD,
	MOVE_QUAD,
	MOVE_CAT_COW,
	MOVE_CHILD,
	MOVE_COBRA,
	MOVE_BREATHE,
	MOVES,
} MoveId;

typedef enum {
	KIND_CARDIO,
	KIND_STRENGTH,
	KIND_CORE,
	KIND_STRETCH,
	KIND_BREATH,
	KINDS,
} MoveKind;

typedef struct {
	const char *name;
	// What to do, and what to mind.
	const char *cue;
	const char *tip;
	MoveKind kind;
	// How long the figure takes once through, seconds; how many repetitions that is, 0 for a move that is held.
	float seconds;
	uint32_t reps;
	// Done on one side, then on the other.
	bool sided;
	// Whether the feet leave the floor, so that the landings might be felt.
	bool jumps;
	// Done lying or kneeling, on a mat.
	bool mat;
	// How the figure is looked at, degrees from its front, and how much closer.
	float yaw;
	float zoom;
	void (*pose)(float t, int side, Pose *pose);
} Move;

const Move *move_get(MoveId id);
// Whether the hands clap in it; and whether an exercise without repetitions goes on moving, rather than being held.
bool move_claps(MoveId id);
bool move_moves(MoveId id);
// How full the lungs are t of the way through MOVE_BREATHE, 0 to 1.
float move_breath(float t);
// How the figure is looked at for a move: a sided one from the side it is done on. `x` and `y` are where the middle of
// the floor is on the screen, `scale` the pixels to a metre.
View move_view(MoveId id, int side, float x, float y, float scale);
// What stands or lies around the figure: a mat, or the wall to sit against.
void move_scene(DrawList *list, MoveId id, const View *view, uint32_t argb);
// The name a move goes by in the log, the history file and over the live link, and the move of such a name, or
// MOVE_NONE.
const char *move_key(MoveId id);
MoveId move_find(const char *key);
// The figure t of the way through the move, 0 to 1; `side` for a sided one.
void move_pose(MoveId id, float t, int side, Pose *pose);

#endif
