// A workout under way: which step, how long still, and what happens as time passes. No xsdk call in it.

#ifndef APP_SESSION_H
#define APP_SESSION_H

#include <stdbool.h>
#include <stdint.h>

#include "plan.h"

// What a stretch of time brought, for the sounds, the motors and the screen.
enum {
	// Three, two and one second before a step ends.
	EVENT_COUNT = 1 << 0,
	// A move begins; a pause begins.
	EVENT_WORK = 1 << 1,
	EVENT_REST = 1 << 2,
	// Half of a move is done; ten seconds of one are left.
	EVENT_HALF = 1 << 3,
	EVENT_TEN = 1 << 4,
	// The last step is over.
	EVENT_DONE = 1 << 5,
};

typedef struct {
	Plan plan;
	uint32_t step;
	// Of the step, seconds.
	double elapsed;
	// Time the moves were really done for, without skipped or paused seconds; and moves finished.
	double worked;
	uint32_t moves_done;
	// A bit for each step whose move was finished: nobody finishes one twice by going back to it.
	uint64_t finished;
	bool paused;
	bool done;
} Session;

void session_start(Session *session, const Plan *plan);
// At a step, for going on with a workout that was cut off.
void session_start_at(Session *session, const Plan *plan, uint32_t step, double worked);
// Lets time pass; returns EVENT_*.
uint32_t session_pass(Session *session, double seconds);
// On to the next step; back to this move's start, or, at its start, to the move before; and to this move's start however
// little of it has gone by.
uint32_t session_skip(Session *session);
uint32_t session_back(Session *session);
uint32_t session_again(Session *session);

const Step *session_step(const Session *session);
// The move after this one, or NULL after the last.
const Step *session_next_work(const Session *session);
double session_left(const Session *session);
// How much of the whole is behind, 0 to 1, and the seconds still to go.
double session_share(const Session *session);
double session_all_left(const Session *session);

#endif
