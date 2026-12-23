#include "thud.h"

#include <math.h>

static const double APART_SECONDS = 0.22;
static const float LEAST = 3.0f;
static const float NOISES = 5.0f;

bool thud_add(Thud *thud, const int32_t gravity[3], double now)
{
	if (!thud->started) {
		*thud = (Thud){ .started = true, .noise = 0.8f, .last_at = now, .thud_at = now, .threshold = LEAST };
		for (int i = 0; i < 3; i++)
			thud->rest[i] = (float)gravity[i];
		return false;
	}
	const float passed = (float)(now - thud->last_at);
	thud->last_at = now;
	float square = 0.0f;
	for (int i = 0; i < 3; i++) {
		const float away = (float)gravity[i] - thud->rest[i];
		square += away * away;
	}
	thud->stray = sqrtf(square);
	thud->threshold = fmaxf(LEAST, thud->noise * NOISES);
	const bool over = thud->stray >= thud->threshold;
	// What is usual follows slowly, and hardly at all during a thud; a sensor moved for good is followed in seconds.
	const float share = fminf(passed * (over ? 0.35f : 1.4f), 1.0f);
	for (int i = 0; i < 3; i++)
		thud->rest[i] += ((float)gravity[i] - thud->rest[i]) * share;
	if (!over)
		thud->noise += (thud->stray - thud->noise) * fminf(passed * 0.5f, 1.0f);
	if (over && thud->in && thud->stray > thud->strength)
		thud->strength = thud->stray;
	if (thud->in && thud->stray < thud->threshold * 0.5f)
		thud->in = false;
	if (!over || thud->in || now - thud->thud_at < APART_SECONDS)
		return false;
	thud->in = true;
	thud->thud_at = now;
	thud->strength = thud->stray;
	thud->count++;
	return true;
}
