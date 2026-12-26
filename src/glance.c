#include "glance.h"

#include <math.h>
#include <string.h>

enum {
	// Of somebody who covers fewer places of the picture nothing can be told.
	COUNT_LEAST = 40,
};

static const float CELL = (float)GLANCE_MM / 1000.0f / GLANCE_WIDE;
static const float HALF = GLANCE_WIDE / 2;
// How wide and how high a place of the picture is, metres, for every metre that it is off (src/depth.c).
static const float PLACE = 0.00695f;
// What is nearer than the player's middle by so much, metres, hides them.
static const float HIDES = 0.25f;

// Whether the sensor can't tell if the player is at a place in the room, as they aren't seen there: GlanceView's third plane.
static float unsaid_at(const Outline *outline, Vec at)
{
	float column;
	float row;
	float far;
	if (!outline_seen_at(outline, at, &column, &row, &far))
		return 1.0f;
	const uint32_t place = (uint32_t)(row + 0.5f) * DEPTH_COLUMNS + (uint32_t)(column + 0.5f);
	const float measured = (float)outline->mm[place] / 1000.0f;
	if (measured <= 0.0f)
		return 0.5f;
	return !outline->player[place] && measured < far - HIDES ? 1.0f : 0.0f;
}

bool glance_look(const Outline *outline, GlanceView *view)
{
	const Vec middle = outline->middle;
	memset(view, 0, sizeof *view);
	view->middle = middle;
	if (!outline->seen || outline->count < COUNT_LEAST)
		return false;
	float *const seen = view->plane[0];
	float *const nearer = view->plane[1];
	float *const unsaid = view->plane[2];
	uint16_t many[GLANCE_CELLS] = { 0 };
	for (uint32_t place = 0; place < OUTLINE_PLACES; place++) {
		if (!outline->player[place])
			continue;
		const float column = (outline->x[place] - middle.x) / CELL + HALF;
		const float row = (middle.y - outline->y[place]) / CELL + HALF;
		if (column < 0.0f || row < 0.0f || column >= GLANCE_WIDE || row >= GLANCE_WIDE)
			continue;
		const uint32_t cell = (uint32_t)row * GLANCE_WIDE + (uint32_t)column;
		// The farther off, the more of the cell a place of the picture covers.
		const float wide = outline->z[place] * PLACE / CELL;
		seen[cell] += wide * wide;
		nearer[cell] += outline->z[place] - middle.z;
		many[cell]++;
	}
	for (uint32_t cell = 0; cell < GLANCE_CELLS; cell++) {
		if (!many[cell])
			continue;
		seen[cell] = fminf(seen[cell], 1.0f);
		nearer[cell] = fminf(fmaxf(nearer[cell] / (float)many[cell], -1.0f), 1.0f);
	}
	// Four cells at a time: that is as fine as it has to be.
	for (uint32_t row = 0; row < GLANCE_WIDE; row += 2) {
		for (uint32_t column = 0; column < GLANCE_WIDE; column += 2) {
			const uint32_t cell = row * GLANCE_WIDE + column;
			const Vec at = vec(middle.x + ((float)column + 1.0f - HALF) * CELL, middle.y - ((float)row + 1.0f - HALF) * CELL, middle.z);
			const float there = unsaid_at(outline, at);
			const uint32_t cells[4] = { cell, cell + 1, cell + GLANCE_WIDE, cell + GLANCE_WIDE + 1 };
			for (uint32_t i = 0; i < 4; i++)
				unsaid[cells[i]] = many[cells[i]] ? 0.0f : there;
		}
	}
	const bool floor = outline->floor >= FLOOR_BY_FEET;
	view->extra[0] = floor ? middle.y : 1.0f;
	view->extra[1] = floor ? 1.0f : 0.0f;
	view->extra[2] = -middle.z / 3.0f;
	view->extra[3] = outline->high - middle.y;
	view->extra[4] = outline->top - middle.y;
	view->extra[5] = outline->low - middle.y;
	view->extra[6] = outline->top_cut ? 1.0f : 0.0f;
	view->extra[7] = outline->low_cut ? 1.0f : 0.0f;
	return true;
}

bool glance_facing(const Vec joint[JOINTS], float *turned)
{
	const Vec left = vec_add(joint[JOINT_HIP], joint[JOINT_SHOULDER]);
	const Vec right = vec_sub(vec_add(joint[JOINT_HIP + 1], joint[JOINT_SHOULDER + 1]), left);
	const Vec ahead = vec_cross(right, vec_sub(joint[JOINT_CHEST], joint[JOINT_HIPS]));
	if (hypotf(right.x, right.z) >= 0.5f * vec_length(right) && vec_length(right) > 0.0f)
		*turned = atan2f(-right.z, right.x);
	else if (hypotf(ahead.x, ahead.z) >= 0.5f * vec_length(ahead) && vec_length(ahead) > 0.0f)
		*turned = atan2f(ahead.x, ahead.z);
	else
		return false;
	return true;
}
