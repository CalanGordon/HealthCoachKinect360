#include "aim.h"

enum { MOVES_MOST = 15 };

static const double APART_SECONDS = 1.2;
static const double REST_SECONDS = 20.0;

void aim_at(Aim *aim, int32_t degrees)
{
	aim->wish = degrees < AIM_LEAST ? AIM_LEAST : degrees > AIM_MOST ? AIM_MOST : degrees;
	aim->open = true;
}

bool aim_due(Aim *aim, double now, int32_t *degrees)
{
	if (aim->moves && now - aim->moved_at >= REST_SECONDS)
		aim->moves = 0;
	if (!aim->open || aim->moves >= MOVES_MOST || (aim->moves && now - aim->moved_at < APART_SECONDS))
		return false;
	aim->open = false;
	aim->moves++;
	aim->moved_at = now;
	*degrees = aim->wish;
	return true;
}
