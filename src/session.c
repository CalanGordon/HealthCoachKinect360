#include "session.h"

#include <stddef.h>

_Static_assert(PLAN_STEPS_MAX <= 64, "a bit of Session.finished for each step");

void session_start(Session *session, const Plan *plan)
{
	*session = (Session){ .plan = *plan, .done = plan->count == 0 };
}

static void finish_step(Session *session, uint32_t step)
{
	const uint64_t bit = 1ull << step;
	if (session->plan.steps[step].kind != STEP_WORK || session->finished & bit)
		return;
	session->finished |= bit;
	session->moves_done++;
}

void session_start_at(Session *session, const Plan *plan, uint32_t step, double worked)
{
	session_start(session, plan);
	session->step = step < plan->count ? step : 0;
	session->worked = worked;
	for (uint32_t i = 0; i < session->step; i++)
		finish_step(session, i);
}

const Step *session_step(const Session *session)
{
	return &session->plan.steps[session->step < session->plan.count ? session->step : 0];
}

double session_left(const Session *session)
{
	const double left = session_step(session)->seconds - session->elapsed;
	return session->done || left < 0.0 ? 0.0 : left;
}

static uint32_t next_step(Session *session)
{
	session->elapsed = 0.0;
	if (session->step + 1 >= session->plan.count) {
		session->done = true;
		return EVENT_DONE;
	}
	session->step++;
	return session_step(session)->kind == STEP_WORK ? EVENT_WORK : EVENT_REST;
}

// Whether going from `before` to `after` seconds left passes a mark.
static bool passes(double before, double after, double mark)
{
	return before > mark && after <= mark;
}

uint32_t session_pass(Session *session, double seconds)
{
	uint32_t events = 0;
	while (!session->paused && !session->done && seconds > 0.0) {
		const Step *const step = session_step(session);
		const double before = session_left(session);
		const double spent = seconds < before ? seconds : before;
		const double after = before - spent;
		if (passes(before, after, 3.0) || passes(before, after, 2.0) || passes(before, after, 1.0))
			events |= EVENT_COUNT;
		if (step->kind == STEP_WORK) {
			session->worked += spent;
			if (step->seconds >= 24 && passes(before, after, step->seconds / 2.0))
				events |= EVENT_HALF;
			if (step->seconds >= 25 && passes(before, after, 10.0))
				events |= EVENT_TEN;
		}
		session->elapsed += spent;
		seconds -= spent;
		if (after <= 0.0) {
			finish_step(session, session->step);
			events |= next_step(session);
		}
	}
	return events;
}

uint32_t session_skip(Session *session)
{
	return session->done ? 0 : next_step(session);
}

uint32_t session_back(Session *session)
{
	// A little way into a step, back is its start.
	if (!session->done && session->elapsed < 2.0) {
		while (session->step > 0) {
			session->step--;
			if (session_step(session)->kind == STEP_WORK)
				break;
		}
	}
	return session_again(session);
}

uint32_t session_again(Session *session)
{
	if (session->done)
		return 0;
	session->elapsed = 0.0;
	return session_step(session)->kind == STEP_WORK ? EVENT_WORK : EVENT_REST;
}

const Step *session_next_work(const Session *session)
{
	for (uint32_t i = session->step + 1; i < session->plan.count; i++) {
		if (session->plan.steps[i].kind == STEP_WORK)
			return &session->plan.steps[i];
	}
	return NULL;
}

double session_all_left(const Session *session)
{
	double left = session_left(session);
	for (uint32_t i = session->step + 1; !session->done && i < session->plan.count; i++)
		left += session->plan.steps[i].seconds;
	return left;
}

double session_share(const Session *session)
{
	return session->done || session->plan.seconds == 0 ? 1.0 : 1.0 - session_all_left(session) / session->plan.seconds;
}
