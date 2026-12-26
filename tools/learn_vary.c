// The people of a batch once more, each a little otherwise than before, so that a net can be shown them again and again: mirrored, bigger,
// their middle elsewhere, their feet out of the picture, pieces hidden or missing. What is true of them goes along. tools/learn.py
// builds this as a library of its own and hands it the samples.

#include <math.h>
#include <stdint.h>
#include <string.h>

#include "dice.h"
#include "sample.h"

enum { BELLS = 1 << 16 };

static const float CELL = (float)GLANCE_MM / 1000.0f / GLANCE_WIDE;
static const float HALF = GLANCE_WIDE / 2;

// GlanceView's extras.
enum { MIDDLE_HIGH, FLOOR_KNOWN, FAR_OFF, LENS_HIGH, TOP, LOW, TOP_CUT, LOW_CUT };

// What the net is to say of each, as tools/learn.py has it.
typedef struct {
	float extra[GLANCE_EXTRAS];
	float joint[JOINTS][3];
	float known[JOINTS];
	float turned, turned_known, size, real;
} Told;

typedef struct {
	// Rows and columns, from and up to.
	float top, bottom, left, right;
} Box;

static Box any_box(Dice *dice, float share, float highest, float widest)
{
	if (!dice_chance(dice, share))
		return (Box){ 0.0f, 0.0f, 0.0f, 0.0f };
	const float high = 0.5f * dice_between(dice, 2.0f, highest);
	const float wide = 0.5f * dice_between(dice, 2.0f, widest);
	const float row = HALF + 0.22f * GLANCE_WIDE * dice_bell(dice);
	const float column = HALF + 0.12f * GLANCE_WIDE * dice_bell(dice);
	return (Box){ row - high, row + high, column - wide, column + wide };
}

static inline bool in_box(const Box *box, uint32_t row, uint32_t column)
{
	return (float)row >= box->top && (float)row < box->bottom && (float)column >= box->left && (float)column < box->right;
}

// The middle of what is seen of them above a height; returns how much that is.
static float middle_above(const Sample *sample, float height, Vec *middle)
{
	Vec sum = { 0.0f, 0.0f, 0.0f };
	float all = 0.0f;
	for (uint32_t row = 0; row < GLANCE_WIDE; row++) {
		const float y = (HALF - 0.5f - (float)row) * CELL;
		if (y < height)
			break;
		for (uint32_t column = 0; column < GLANCE_WIDE; column++) {
			const uint32_t cell = row * GLANCE_WIDE + column;
			const float much = sample->seen[cell];
			all += much;
			sum = vec_along(sum, vec(((float)column + 0.5f - HALF) * CELL, y, (float)sample->nearer[cell] / 127.0f), much);
		}
	}
	*middle = vec_scale(sum, 1.0f / fmaxf(all, 1.0f));
	return all;
}

static float within(float x, float low, float high)
{
	return fminf(fmaxf(x, low), high);
}

static void vary(const Sample *sample, Dice *dice, const float bells[BELLS], float (*plane)[GLANCE_PLANES], Told *told)
{
	const bool real = sample->source == SAMPLE_REAL;
	const float flip = dice_chance(dice, 0.5f) ? -1.0f : 1.0f;
	// As if all the room were so much bigger, and the way to them longer too: that changes nothing else.
	const float by = 1.0f + (real ? 0.12f : 0.04f) * dice_between(dice, -1.0f, 1.0f);
	const float roll = dice_between(dice, -0.05f, 0.05f);
	const float c = cosf(roll);
	const float s = sinf(roll);
	Vec shift = { 0.0f, 0.0f, 0.0f };
	if (dice_chance(dice, 0.8f)) {
		shift.x = dice_between(dice, -0.08f, 0.08f);
		shift.y = dice_between(dice, -0.08f, 0.08f);
		shift.z = dice_between(dice, -0.08f, 0.08f);
	}
	// Their feet or more of them below the picture's edge: what is left of them has its middle elsewhere.
	float cut = -1e9f;
	if (sample->extra[TOP] - sample->extra[LOW] > 0.9f && sample->extra[LOW_CUT] < 0.5f && dice_chance(dice, real ? 0.3f : 0.1f)) {
		const float height = sample->extra[LOW] + dice_between(dice, 0.03f, 0.6f);
		Vec before;
		Vec after;
		const float all = middle_above(sample, -1e9f, &before);
		if (middle_above(sample, height, &after) > 0.5f * all) {
			cut = height;
			shift = vec_add(shift, vec(flip * by * (after.x - before.x), by * (after.y - before.y), by * (after.z - before.z)));
		}
	}
	const float cut_row = HALF - cut / CELL;
	// Something that was taken for a part of them; something nearer that hides them; and where the sensor says nothing.
	const Box wrong = any_box(dice, 0.10f, 0.2f * GLANCE_WIDE, 0.2f * GLANCE_WIDE);
	const Box hidden = any_box(dice, 0.15f, 0.5f * GLANCE_WIDE, 0.4f * GLANCE_WIDE);
	const Box silent = any_box(dice, 0.15f, 0.17f * GLANCE_WIDE, 0.17f * GLANCE_WIDE);
	const float wrong_near = dice_between(dice, -0.3f, 0.3f);
	const uint32_t holes = (uint32_t)(fmaxf(dice_between(dice, -0.06f, 0.06f), 0.0f) * 65536.0f);
	const float grain = dice_between(dice, 0.0f, 0.012f);
	uint32_t next = dice_roll(dice) | 1;
	for (uint32_t row = 0; row < GLANCE_WIDE; row++) {
		// Where the row's first cell lies in the old picture, and how far on each next one, cells.
		const float x = (0.5f - HALF + shift.x / CELL) / by * flip;
		const float y = (HALF - 0.5f - (float)row + shift.y / CELL) / by;
		const float first_column = HALF + c * x + s * y;
		const float first_row = HALF + s * x - c * y;
		const float on_column = c * flip / by;
		const float on_row = s * flip / by;
		for (uint32_t column = 0; column < GLANCE_WIDE; column++) {
			const float old_column = first_column + on_column * (float)column;
			const float old_row = first_row + on_row * (float)column;
			const uint32_t cell = (uint32_t)within(old_row, 0.0f, GLANCE_WIDE - 0.5f) * GLANCE_WIDE +
				(uint32_t)within(old_column, 0.0f, GLANCE_WIDE - 0.5f);
			const bool inside = old_column >= 0.0f && old_row >= 0.0f && old_column < GLANCE_WIDE && old_row < GLANCE_WIDE;
			float *const to = plane[row * GLANCE_WIDE + column];
			to[0] = to[1] = 0.0f;
			to[2] = (float)sample->unsaid[cell] / 255.0f;
			if (old_row >= cut_row || in_box(&hidden, row, column)) {
				to[2] = 1.0f;
			} else if (inside && sample->seen[cell]) {
				next ^= next << 13;
				next ^= next >> 17;
				next ^= next << 5;
				if ((next >> 16) < holes || in_box(&silent, row, column)) {
					to[2] = 0.5f;
					continue;
				}
				to[0] = (float)sample->seen[cell] / 255.0f;
				to[1] = within((float)sample->nearer[cell] / 127.0f * by - shift.z + grain * bells[next % BELLS], -1.0f, 1.0f);
				to[2] = 0.0f;
			} else if (in_box(&wrong, row, column)) {
				to[0] = 1.0f;
				to[1] = wrong_near;
				to[2] = 0.0f;
			}
		}
	}

	// And what is true of them.
	for (uint32_t i = 0; i < JOINTS; i++) {
		const uint32_t from = flip < 0.0f && i >= JOINT_SHOULDER ? i ^ 1 : i;
		const float *const at = sample->joint[from];
		told->joint[i][0] = flip * by * (c * at[0] - s * at[1]) - shift.x;
		told->joint[i][1] = by * (s * at[0] + c * at[1]) - shift.y;
		told->joint[i][2] = by * at[2] - shift.z;
		told->known[i] = sample->known[from];
	}
	const float *const extra = sample->extra;
	const bool floor = extra[FLOOR_KNOWN] > 0.5f && !dice_chance(dice, 0.1f);
	const float low = fmaxf(extra[LOW], cut);
	told->extra[MIDDLE_HIGH] = floor ? by * extra[MIDDLE_HIGH] + shift.y + 0.015f * dice_bell(dice) : 1.0f;
	told->extra[FLOOR_KNOWN] = floor ? 1.0f : 0.0f;
	told->extra[FAR_OFF] = by * extra[FAR_OFF] - shift.z / 3.0f;
	told->extra[LENS_HIGH] = by * extra[LENS_HIGH] - shift.y;
	told->extra[TOP] = by * extra[TOP] - shift.y + 0.01f * dice_bell(dice);
	told->extra[LOW] = by * low - shift.y + 0.01f * dice_bell(dice);
	told->extra[TOP_CUT] = extra[TOP_CUT];
	told->extra[LOW_CUT] = cut > extra[LOW] ? 1.0f : extra[LOW_CUT];
	told->turned = flip * sample->turned;
	told->turned_known = sample->turned_known;
	told->size = by * sample->size;
	told->real = real ? 1.0f : 0.0f;
}

// `planes` gets GLANCE_CELLS times GLANCE_PLANES numbers for each of them.
void learn_vary(const Sample *samples, uint32_t count, uint32_t seed, float (*planes)[GLANCE_CELLS][GLANCE_PLANES], Told *told);

void learn_vary(const Sample *samples, uint32_t count, uint32_t seed, float (*planes)[GLANCE_CELLS][GLANCE_PLANES], Told *told)
{
	static float bells[BELLS];
	if (bells[0] == 0.0f) {
		Dice dice = dice_for(1, 1);
		for (uint32_t i = 0; i < BELLS; i++)
			bells[i] = dice_bell(&dice);
	}
	for (uint32_t i = 0; i < count; i++) {
		Dice dice = dice_for(seed, i);
		vary(&samples[i], &dice, bells, planes[i], &told[i]);
	}
}
