// The workouts the coach offers, and what one comes to for a person: a list of steps, each a move or a pause, so and so
// many seconds long. No xsdk call in it.

#ifndef APP_PLAN_H
#define APP_PLAN_H

#include <stdbool.h>
#include <stdint.h>

#include "moves.h"

typedef enum {
	WORKOUT_NONE,
	WORKOUT_WAKE_UP,
	WORKOUT_FULL_BODY,
	WORKOUT_CARDIO,
	WORKOUT_CORE,
	WORKOUT_GENTLE,
	WORKOUT_STRETCH,
	WORKOUT_BREATHE,
	WORKOUT_BREAK,
	WORKOUTS,
} WorkoutId;

enum {
	PLAN_STEPS_MAX = 64,
	// How hard a workout is, in steps of a few seconds a move: the coach starts at 0 and follows what it's told.
	LEVEL_LOWEST = -3,
	LEVEL_HIGHEST = 6,
};

typedef struct {
	const char *name;
	// One line for the list, and two or three for its own page.
	const char *line;
	const char *about;
	uint32_t argb;
	// How it counts when the coach picks: how much it asks, 0 to 3.
	uint32_t effort;
} Workout;

typedef enum {
	// Getting into place for the move after it.
	STEP_READY,
	STEP_WORK,
	STEP_REST,
} StepKind;

typedef struct {
	StepKind kind;
	// The move to do, or, of a pause, the one that comes next.
	MoveId move;
	int side;
	uint32_t seconds;
} Step;

typedef struct {
	WorkoutId workout;
	int level;
	Step steps[PLAN_STEPS_MAX];
	uint32_t count;
	// Of all steps, and of the moves alone; how many moves.
	uint32_t seconds;
	uint32_t work_seconds;
	uint32_t moves;
} Plan;

const Workout *workout_get(WorkoutId id);
const char *workout_key(WorkoutId id);
WorkoutId workout_find(const char *key);
// What `level` makes of a workout; levels out of range are brought into it.
void plan_make(WorkoutId id, int level, Plan *plan);
// "Easy", "Normal" and so on, for a level.
const char *level_name(int level);

#endif
