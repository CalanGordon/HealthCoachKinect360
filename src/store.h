// What the coach remembers: the workouts done, how they felt, pulses taken and a few settings, kept as lines of text in
// coach.txt beside the .xex, which stays on the console. And what it makes of them: streaks, how hard the next workout
// is, and which one it suggests today. No xsdk call in it.

#ifndef APP_STORE_H
#define APP_STORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "plan.h"

#define STORE_PATH "coach.txt"

enum {
	STORE_DONE_MAX = 500,
	STORE_PULSES_MAX = 200,
	STORE_BYTES = 64 * 1024,
};

typedef enum { FEEL_NONE, FEEL_EASY, FEEL_GOOD, FEEL_HARD, FEELS } Feel;

// A day as days since 1970, and a minute of it, both by the console's own clock and time zone.
typedef struct {
	int32_t day;
	uint32_t minute;
} When;

typedef struct {
	When when;
	WorkoutId workout;
	int level;
	uint32_t seconds;
	uint32_t moves;
	// Gone through to the end.
	bool whole;
	Feel feel;
} Done;

typedef struct {
	When when;
	uint32_t bpm;
	// Taken right after a workout, not at rest.
	bool after;
} Pulse;

typedef struct {
	// The oldest first.
	Done done[STORE_DONE_MAX];
	uint32_t done_count;
	Pulse pulses[STORE_PULSES_MAX];
	uint32_t pulse_count;
	int level[WORKOUTS];
	// Each 0 to 3.
	uint32_t music;
	uint32_t sounds;
	bool rumble;
	// Whether the Kinect's camera starts with the app; and whether what it sees is shown in a corner of a workout.
	bool camera;
	bool view;
} Store;

void store_reset(Store *store);
void store_add_done(Store *store, const Done *done);
void store_add_pulse(Store *store, const Pulse *pulse);
size_t store_write(const Store *store, char *text, size_t bytes);
// Takes the lines it understands; false if the text isn't a store's at all.
bool store_parse(Store *store, const char *text);

// A calendar date's day number, and back.
int32_t day_of(int year, int month, int day);
void day_date(int32_t day, int *year, int *month, int *date);
// 0 for Monday to 6 for Sunday.
uint32_t day_weekday(int32_t day);

uint32_t store_seconds_on(const Store *store, int32_t day);
// Days in a row with something done, up to today, or to yesterday where today still has its chance.
uint32_t store_streak(const Store *store, int32_t today);
uint32_t store_longest_streak(const Store *store);
// The newest pulse at rest, or NULL.
const Pulse *store_resting_pulse(const Store *store);

// What a workout's level becomes once it is told how it felt.
int level_after(int level, Feel feel, bool whole);

typedef struct {
	WorkoutId workout;
	char why[120];
} Advice;

void advice_for(const Store *store, When now, Advice *advice);

#endif
