#include "plan.h"

#include <string.h>

enum { LINES_MAX = 20 };

// A move and its seconds at level 0; `grows` tells whether a level changes them.
typedef struct {
	MoveId move;
	uint32_t seconds;
	bool grows;
	// The move in its place at the lower levels, or MOVE_NONE.
	MoveId easier;
} Line;

typedef struct {
	const char *key;
	Workout workout;
	Line lines[LINES_MAX];
	// How long the pause between two moves is, seconds; 0 for none but the time to get into place.
	uint32_t rest;
	// The lines from `from` on, up to `to`, are gone through so often.
	uint32_t from, to, rounds;
} Entry;

static const Entry entries[WORKOUTS] = {
	[WORKOUT_WAKE_UP] = { "wake-up", { "Wake up", "Loosen up and get your blood moving",
		"A soft start to the day. Nothing here should leave you out of breath: move slowly and let the stiffness go.",
		0xFFFFC46B, 1 },
		{ { MOVE_MARCH, 40, false, MOVE_NONE }, { MOVE_ARM_CIRCLES, 30, false, MOVE_NONE },
			{ MOVE_TWIST, 30, false, MOVE_NONE }, { MOVE_SIDE_REACH, 36, false, MOVE_NONE },
			{ MOVE_HIP_CIRCLES, 30, false, MOVE_NONE }, { MOVE_SQUAT, 30, true, MOVE_NONE },
			{ MOVE_CALF_RAISE, 30, true, MOVE_NONE }, { MOVE_FOLD, 40, false, MOVE_NONE },
			{ MOVE_CHEST, 36, false, MOVE_NONE } }, 0, 0, 0, 1 },
	[WORKOUT_FULL_BODY] = { "full-body", { "Full body", "Legs, chest and middle, twice round",
		"Six strength moves, two rounds, with a warm-up before and a stretch after. If you only do one workout, do this one.",
		0xFFFF7D6B, 3 },
		{ { MOVE_MARCH, 40, false, MOVE_NONE }, { MOVE_ARM_CIRCLES, 24, false, MOVE_NONE },
			{ MOVE_SQUAT, 35, true, MOVE_NONE }, { MOVE_PUSH_UP, 30, true, MOVE_KNEE_PUSH_UP },
			{ MOVE_LUNGE, 35, true, MOVE_CALF_RAISE }, { MOVE_PLANK, 30, true, MOVE_NONE },
			{ MOVE_BRIDGE, 35, true, MOVE_NONE }, { MOVE_CLIMBERS, 30, true, MOVE_BIRD_DOG },
			{ MOVE_CHILD, 36, false, MOVE_NONE }, { MOVE_FOLD, 36, false, MOVE_NONE } }, 18, 2, 8, 2 },
	[WORKOUT_CARDIO] = { "cardio", { "Cardio burst", "Short, fast and sweaty",
		"Five fast moves, two rounds. Go as hard as still feels good, and use the pauses to catch your breath.",
		0xFFFF5F8F, 3 },
		{ { MOVE_MARCH, 40, false, MOVE_NONE }, { MOVE_STEP_TOUCH, 30, false, MOVE_NONE },
			{ MOVE_JACKS, 30, true, MOVE_STEP_TOUCH }, { MOVE_BOXING, 35, true, MOVE_NONE },
			{ MOVE_HIGH_KNEES, 25, true, MOVE_MARCH }, { MOVE_SKATERS, 30, true, MOVE_NONE },
			{ MOVE_BUTT_KICKS, 30, true, MOVE_NONE }, { MOVE_MARCH, 40, false, MOVE_NONE },
			{ MOVE_FOLD, 30, false, MOVE_NONE } }, 18, 2, 7, 2 },
	[WORKOUT_CORE] = { "core", { "Strong middle", "Belly, back and sides",
		"Your middle holds everything up. All of it on a mat or a carpet, and all of it better done slowly.",
		0xFFA58BFF, 2 },
		{ { MOVE_CAT_COW, 36, false, MOVE_NONE }, { MOVE_DEAD_BUG, 35, true, MOVE_NONE },
			{ MOVE_PLANK, 30, true, MOVE_NONE }, { MOVE_CRUNCH, 30, true, MOVE_NONE },
			{ MOVE_SIDE_PLANK, 20, true, MOVE_NONE }, { MOVE_BIRD_DOG, 36, true, MOVE_NONE },
			{ MOVE_BICYCLE, 30, true, MOVE_CRUNCH }, { MOVE_SUPERMAN, 30, true, MOVE_NONE },
			{ MOVE_CHILD, 36, false, MOVE_NONE }, { MOVE_COBRA, 36, false, MOVE_NONE } }, 15, 0, 0, 1 },
	[WORKOUT_GENTLE] = { "gentle", { "Gentle movers", "On your feet, no jumping, no floor",
		"Easy on the knees and the neighbours. Keep a chair within reach if your balance likes one.",
		0xFF4FD8B0, 1 },
		{ { MOVE_MARCH, 45, false, MOVE_NONE }, { MOVE_STEP_TOUCH, 40, true, MOVE_NONE },
			{ MOVE_CALF_RAISE, 30, true, MOVE_NONE }, { MOVE_SIDE_LEG, 24, true, MOVE_NONE },
			{ MOVE_BOXING, 35, true, MOVE_NONE }, { MOVE_WALL_SIT, 20, true, MOVE_NONE },
			{ MOVE_TWIST, 30, false, MOVE_NONE }, { MOVE_SIDE_REACH, 36, false, MOVE_NONE } }, 12, 0, 0, 1 },
	[WORKOUT_STRETCH] = { "stretch", { "Stretch out", "Slow, long and loose",
		"For the end of the day, or the day after a hard one. Go as far as it feels good and stay there; it should never hurt.",
		0xFF62B8FF, 0 },
		{ { MOVE_NECK, 36, false, MOVE_NONE }, { MOVE_CHEST, 36, false, MOVE_NONE },
			{ MOVE_SIDE_REACH, 45, false, MOVE_NONE }, { MOVE_QUAD, 30, false, MOVE_NONE },
			{ MOVE_FOLD, 40, false, MOVE_NONE }, { MOVE_CAT_COW, 42, false, MOVE_NONE },
			{ MOVE_COBRA, 36, false, MOVE_NONE }, { MOVE_CHILD, 48, false, MOVE_NONE } }, 0, 0, 0, 1 },
	[WORKOUT_BREATHE] = { "breathe", { "Breathe", "Three quiet minutes",
		"Slow breaths, a little longer out than in. Good before bed, after a hard day, or whenever you like.",
		0xFF7FD6F2, 0 },
		{ { MOVE_BREATHE, 180, false, MOVE_NONE } }, 0, 0, 0, 1 },
	[WORKOUT_BREAK] = { "break", { "Two-minute break", "Up off the sofa between two episodes",
		"Too long in one place? This wakes up your legs, shoulders and neck, and then you can sit down again.",
		0xFFB7E36A, 0 },
		{ { MOVE_MARCH, 30, false, MOVE_NONE }, { MOVE_CALF_RAISE, 24, false, MOVE_NONE },
			{ MOVE_CHEST, 24, false, MOVE_NONE }, { MOVE_TWIST, 24, false, MOVE_NONE } }, 0, 0, 0, 1 },
};

const Workout *workout_get(WorkoutId id)
{
	return &entries[id > WORKOUT_NONE && id < WORKOUTS ? id : WORKOUT_WAKE_UP].workout;
}

const char *workout_key(WorkoutId id)
{
	return id > WORKOUT_NONE && id < WORKOUTS ? entries[id].key : "none";
}

WorkoutId workout_find(const char *key)
{
	for (int i = WORKOUT_NONE + 1; i < WORKOUTS; i++) {
		if (strcmp(entries[i].key, key) == 0)
			return (WorkoutId)i;
	}
	return WORKOUT_NONE;
}

const char *level_name(int level)
{
	return level <= -2 ? "Very easy" : level < 0 ? "Easy" : level < 2 ? "Normal" : level < 4 ? "Hard" : "Very hard";
}

static void add_step(Plan *plan, StepKind kind, MoveId move, int side, uint32_t seconds)
{
	if (plan->count == PLAN_STEPS_MAX || seconds == 0)
		return;
	plan->steps[plan->count++] = (Step){ .kind = kind, .move = move, .side = side, .seconds = seconds };
	plan->seconds += seconds;
	if (kind == STEP_WORK) {
		plan->work_seconds += seconds;
		plan->moves++;
	}
}

// How long it takes to get from one move to the next: longer where one stands and lies down between them.
static uint32_t settle_seconds(MoveId before, MoveId next)
{
	if (before == MOVE_NONE)
		return 8;
	return move_get(before)->mat != move_get(next)->mat ? 9 : 6;
}

void plan_make(WorkoutId id, int level, Plan *plan)
{
	const Entry *const entry = &entries[id > WORKOUT_NONE && id < WORKOUTS ? id : WORKOUT_WAKE_UP];
	level = level < LEVEL_LOWEST ? LEVEL_LOWEST : level > LEVEL_HIGHEST ? LEVEL_HIGHEST : level;
	*plan = (Plan){ .workout = (WorkoutId)(entry - entries), .level = level };
	MoveId before = MOVE_NONE;
	const uint32_t rounds = entry->rounds > 1 ? entry->rounds : 1;
	for (uint32_t at = 0, round = 1; at < LINES_MAX && entry->lines[at].move != MOVE_NONE;) {
		const Line *const line = &entry->lines[at];
		// The gentler stand-in, where there is one, below level 0.
		const MoveId move = level < 0 && line->easier != MOVE_NONE ? line->easier : line->move;
		uint32_t seconds = line->seconds;
		if (line->grows)
			seconds = (uint32_t)((int)seconds + level * (seconds < 25 ? 3 : 5));
		// A pause where the moves are hard, less of one the harder the level; else just time to get into place.
		uint32_t rest = settle_seconds(before, move);
		const bool eased = before == MOVE_NONE || !line->grows;
		if (entry->rest && !eased) {
			const int wanted = (int)entry->rest - 2 * level;
			rest = wanted > (int)rest ? (uint32_t)wanted : rest;
		}
		const bool sided = move_get(move)->sided;
		add_step(plan, before == MOVE_NONE ? STEP_READY : STEP_REST, move, LEFT, rest);
		add_step(plan, STEP_WORK, move, LEFT, seconds);
		if (sided) {
			add_step(plan, STEP_REST, move, RIGHT, 5);
			add_step(plan, STEP_WORK, move, RIGHT, seconds);
		}
		before = move;
		at++;
		if (at == entry->to && round < rounds) {
			at = entry->from;
			round++;
		}
	}
}
