// What the net says of somebody at one glance: shows it what src/glance.c has laid out, and makes of its numbers what src/glance.h says.

#include "glance.h"

#include <math.h>
#include <string.h>

#include "glance_data.h"
#include "net.h"

enum {
	// The net's numbers: how likely each way to face is, the size, and of each side's each joint where it is and how far off.
	SAYS = GLANCE_TURNS + 1 + GLANCE_SIDES * JOINTS * 4,
	// The picture that is stored beside it is a Sample (tools/sample.h), its floats with the lowest byte first: of those the numbers
	// that are looked at come right behind the planes, and what the net said of it behind all of them.
	TRY_EXTRAS = GLANCE_PLANES * GLANCE_CELLS,
	TRY_SAYS = TRY_EXTRAS + 4 * (GLANCE_EXTRAS + 4 * JOINTS + 6),
};

// How far off everything is while nothing is known, metres; and the natural logarithm of the least and the most that the net says of it.
static const float OFF_UNKNOWN = 9.0f;
static const float OFF_LEAST = -7.0f;
static const float OFF_MOST = 2.0f;
// No number of the net's is as large as this, unless something went wrong.
static const float SANE = 1e6f;

// Why nothing is to be said, though the net can be read; or NULL.
static const char *refused;

const char *glance_open(void)
{
	static bool opened;
	static const char *wrong;
	if (!opened) {
		const NetShape shape = { GLANCE_PLANES, GLANCE_WIDE, GLANCE_EXTRAS, SAYS };
		wrong = net_open(glance_data, glance_data_bytes(), &shape);
		opened = true;
	}
	return wrong ? wrong : refused;
}

void glance_refuse(const char *why)
{
	refused = why;
}

// Nothing: every way is as likely, and all of the body in the middle or anywhere.
static void say_nothing(Vec middle, Glance *glance)
{
	for (uint32_t side = 0; side < GLANCE_SIDES; side++) {
		for (uint32_t i = 0; i < JOINTS; i++) {
			glance->joint[side][i] = middle;
			glance->off[side][i] = OFF_UNKNOWN;
		}
	}
	for (uint32_t i = 0; i < GLANCE_TURNS; i++)
		glance->turn[i] = 1.0f / GLANCE_TURNS;
	glance->size = 1.0f;
}

// Whether they are all numbers of a size that makes sense. By their bits, as the compiler takes for granted that they are.
static bool sane(const float says[SAYS])
{
	uint32_t most;
	memcpy(&most, &SANE, sizeof most);
	for (uint32_t i = 0; i < SAYS; i++) {
		uint32_t bits;
		memcpy(&bits, &says[i], sizeof bits);
		if ((bits & 0x7FFFFFFF) > most)
			return false;
	}
	return true;
}

static void say(const float says[SAYS], Vec middle, Glance *glance)
{
	if (!sane(says)) {
		say_nothing(middle, glance);
		return;
	}
	float most = says[0];
	for (uint32_t i = 1; i < GLANCE_TURNS; i++)
		most = fmaxf(most, says[i]);
	float sum = 0.0f;
	for (uint32_t i = 0; i < GLANCE_TURNS; i++) {
		glance->turn[i] = expf(fmaxf(says[i] - most, -30.0f));
		sum += glance->turn[i];
	}
	for (uint32_t i = 0; i < GLANCE_TURNS; i++)
		glance->turn[i] /= sum;
	glance->size = says[GLANCE_TURNS];
	const float *at = &says[GLANCE_TURNS + 1];
	for (uint32_t side = 0; side < GLANCE_SIDES; side++) {
		for (uint32_t i = 0; i < JOINTS; i++, at += 4) {
			glance->joint[side][i] = vec_add(middle, vec(at[0], at[1], at[2]));
			glance->off[side][i] = expf(fminf(fmaxf(at[3], OFF_LEAST), OFF_MOST));
		}
	}
}

void glance_think(const GlanceView *view, Glance *glance)
{
	static _Alignas(16) float says[SAYS];
	if (glance_open()) {
		say_nothing(view->middle, glance);
		return;
	}
	net_run(view->plane[0], view->extra, says);
	say(says, view->middle, glance);
}

static float low_first(const uint8_t *at)
{
	const uint32_t bits = (uint32_t)at[3] << 24 | (uint32_t)at[2] << 16 | (uint32_t)at[1] << 8 | at[0];
	float value;
	memcpy(&value, &bits, sizeof value);
	return value;
}

void glance_stored(GlanceView *view, Glance *glance)
{
	for (uint32_t cell = 0; cell < GLANCE_CELLS; cell++) {
		view->plane[0][cell] = (float)glance_try_data[cell] / 255.0f;
		view->plane[1][cell] = (float)(int8_t)glance_try_data[GLANCE_CELLS + cell] / 127.0f;
		view->plane[2][cell] = (float)glance_try_data[2 * GLANCE_CELLS + cell] / 255.0f;
	}
	for (uint32_t i = 0; i < GLANCE_EXTRAS; i++)
		view->extra[i] = low_first(&glance_try_data[TRY_EXTRAS + 4 * i]);
	view->middle = vec(0.0f, 0.0f, 0.0f);
	static float says[SAYS];
	for (uint32_t i = 0; i < SAYS; i++)
		says[i] = low_first(&glance_try_data[TRY_SAYS + 4 * i]);
	say(says, view->middle, glance);
}

float glance_apart(const Glance *a, const Glance *b)
{
	float apart = fabsf(a->size - b->size);
	for (uint32_t i = 0; i < GLANCE_TURNS; i++)
		apart = fmaxf(apart, fabsf(a->turn[i] - b->turn[i]));
	for (uint32_t side = 0; side < GLANCE_SIDES; side++) {
		for (uint32_t i = 0; i < JOINTS; i++) {
			apart = fmaxf(apart, vec_length(vec_sub(a->joint[side][i], b->joint[side][i])));
			apart = fmaxf(apart, fabsf(a->off[side][i] - b->off[side][i]));
		}
	}
	return apart;
}
