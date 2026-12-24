#include "align.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

enum {
	// Every so many pictures there is a look, and once that many have made the lens known, every so many.
	EVERY = 8,
	EVERY_FOUND = 90,
	LOOKS_ENOUGH = 24,
	// So many places must have come or gone for a look to say something; at most so many of those are looked at, and at least so
	// many must be in the colour picture.
	CHANGED_LEAST = 100,
	SAMPLES_MOST = 600,
	SAMPLES_LEAST = 50,
	// The lens is known after so many looks, once the same shift was the best so many times in a row.
	LOOKS_LEAST = 6,
	IN_ROW_LEAST = 4,
	// A look at one square of four in so many tells the greens' diagonal.
	SQUARES_APART = 7,
	// What a cell says: from FULL, that it has changed for sure, to -FULL, that it hasn't.
	FULL = 8,
	// The least by which a cell's three colours differ in all where it has changed.
	CHANGE_LEAST = 30,
	// How much lighter the whole picture has become is counted in these.
	SAME_LIGHT = 64,
};

// An older look counts so much less with every later one.
static const float FADES = 0.9f;
// The best shift must be better by so much than any that is farther from it than so many cells, and than any of a lens that is
// mirrored the other way: 1 is as much as all the places have to say.
static const float APART = 3.5f;
static const float MARGIN_LEAST = 0.12f;
static const float MIRROR_LEAST = 0.06f;
// Whoever only sways tells well how far to the side the lens has them, but hardly how high. Where the one is told less than so
// much as well as the other, it takes LOOKS_ENOUGH to go by it, and there are as many looks as before.
static const float EVEN_LEAST = 0.2f;
// The other diagonal must be so much more alike to be the greens'.
static const float DIAGONAL = 1.25f;

// A place of the depth picture that is held against the colours, as the usual lens and its mirrored one have it, cells.
typedef struct {
	int16_t column[2];
	int16_t row;
} Sample;

void align_start(Align *align)
{
	memset(align, 0, sizeof *align);
}

bool align_swapped(const Align *align)
{
	return align->unlike[0] > DIAGONAL * align->unlike[1];
}

bool align_wants(const Align *align)
{
	return align->waited + 1 >= (align->found && align->even && align->looks >= LOOKS_ENOUGH ? EVERY_FOUND : EVERY);
}

// Two of each cell's four squares: enough, as the grain of a colour picture is fine.
static void make_cells(const uint8_t *picture, AlignCell cells[ALIGN_CELLS])
{
	for (uint32_t row = 0; row < ALIGN_ROWS; row++) {
		const uint8_t *const one = picture + (uint32_t)(4 * row * COLOUR_WIDTH);
		const uint8_t *const two = one + COLOUR_WIDTH;
		const uint8_t *const three = two + COLOUR_WIDTH;
		const uint8_t *const four = three + COLOUR_WIDTH;
		AlignCell *const line = &cells[row * ALIGN_COLUMNS];
		for (uint32_t i = 0; i < ALIGN_COLUMNS; i++) {
			const uint32_t at = 4 * i;
			line[i].part[0] = (uint8_t)((one[at] + two[at + 1] + three[at + 2] + four[at + 3]) / 4);
			line[i].part[1] = (uint8_t)((one[at + 1] + three[at + 3]) / 2);
			line[i].part[2] = (uint8_t)((two[at] + four[at + 2]) / 2);
		}
	}
}

// By squares, as a little that is brightly coloured tells more than much that is nearly grey.
static void look_at_diagonals(Align *align, const uint8_t *picture)
{
	uint32_t unlike[2] = { 0, 0 };
	for (uint32_t row = 0; row < COLOUR_ROWS; row += SQUARES_APART) {
		const uint8_t *const above = picture + (uint32_t)(2 * row * COLOUR_WIDTH);
		const uint8_t *const below = above + COLOUR_WIDTH;
		for (uint32_t at = 0; at + 1 < COLOUR_WIDTH; at += 2 * SQUARES_APART) {
			const int32_t one = above[at] - below[at + 1];
			const int32_t other = above[at + 1] - below[at];
			unlike[0] += (uint32_t)(one * one);
			unlike[1] += (uint32_t)(other * other);
		}
	}
	for (uint32_t i = 0; i < 2; i++)
		align->unlike[i] = FADES * align->unlike[i] + (float)unlike[i];
}

static void keep(Align *align, const Outline *outline)
{
	memcpy(align->cells, align->now, sizeof align->cells);
	memcpy(align->player, outline->player, sizeof align->player);
	memcpy(align->mm, outline->mm, sizeof align->mm);
	align->kept = true;
}

static uint32_t light_of(const AlignCell *cell)
{
	return (uint32_t)(cell->part[0] + cell->part[1] + cell->part[2]);
}

// The value that half of what was counted is less than.
static uint32_t middle_of(const uint32_t *counts, uint32_t values)
{
	uint32_t all = 0;
	for (uint32_t i = 0; i < values; i++)
		all += counts[i];
	uint32_t middle = 0;
	for (uint32_t count = counts[0]; count * 2 < all && middle + 1 < values; count += counts[middle])
		middle++;
	return middle;
}

// By how much the whole picture has become lighter since the look that was kept, as the camera sets itself to the light or a
// lamp goes on: most of a room only does what all of it does.
static uint32_t lighter(const Align *align)
{
	enum { MOST = 4 * SAME_LIGHT, CELLS_APART = 7 };
	uint32_t counts[MOST] = { 0 };
	for (uint32_t i = 0; i < ALIGN_CELLS; i += CELLS_APART) {
		const uint32_t before = light_of(&align->cells[i]);
		const uint32_t by = before >= SAME_LIGHT ? (light_of(&align->now[i]) * SAME_LIGHT + before / 2) / before : 0;
		counts[by < MOST ? by : MOST - 1] += by > 0;
	}
	const uint32_t by = middle_of(counts, MOST);
	return by > 0 ? by : SAME_LIGHT;
}

// Whether a cell has only become lighter or darker, as when a shadow falls on it: its colours keep their shares.
static bool only_lit(const int32_t before[3], const AlignCell *now, int32_t least)
{
	const int32_t was = before[0] + before[1] + before[2];
	const int32_t is = (int32_t)light_of(now);
	const int32_t more = was > is ? was : is;
	const int32_t less = was > is ? is : was;
	if (less * 5 < more * 3)
		return false;
	int32_t other_shares = 0;
	for (uint32_t i = 0; i < 3; i++)
		other_shares += abs(before[i] * is - now->part[i] * was);
	return other_shares < least * more;
}

// What a cell was, had the light been what it is now.
static void in_this_light(const AlignCell *cell, uint32_t by, int32_t to[3])
{
	for (uint32_t i = 0; i < 3; i++) {
		const uint32_t part = cell->part[i] * by / SAME_LIGHT;
		to[i] = part < 255 ? (int32_t)part : 255;
	}
}

// What every cell says of whether it has changed since the look that was kept. Most of a room stands still, so that how much the
// middle one of all cells differs is the picture's grain.
static void weigh_cells(Align *align)
{
	enum { MOST = 256 };
	uint32_t counts[MOST] = { 0 };
	static uint8_t differs[ALIGN_CELLS];
	const uint32_t by = lighter(align);
	for (uint32_t i = 0; i < ALIGN_CELLS; i++) {
		int32_t before[3];
		in_this_light(&align->cells[i], by, before);
		uint32_t much = 0;
		for (uint32_t k = 0; k < 3; k++)
			much += (uint32_t)abs(before[k] - align->now[i].part[k]);
		differs[i] = (uint8_t)(much < MOST ? much : MOST - 1);
		counts[differs[i]]++;
	}
	const uint32_t grain = middle_of(counts, MOST);
	const int32_t change = (int32_t)(3 * grain > CHANGE_LEAST ? 3 * grain : CHANGE_LEAST);
	for (uint32_t i = 0; i < ALIGN_CELLS; i++) {
		int32_t says = (2 * differs[i] - 2 * change) * FULL / change;
		says = says > FULL ? FULL : says < -FULL ? -FULL : says;
		if (says > 0) {
			int32_t before[3];
			in_this_light(&align->cells[i], by, before);
			says = only_lit(before, &align->now[i], change) ? 0 : says;
		}
		align->says[i] = (int8_t)says;
	}
}

// Where a place lies in the colour picture, if it is there with every shift.
static bool sample_at(const ColourLens *lens, uint32_t place, uint32_t mm, Sample *sample)
{
	float x;
	float y;
	colour_seen(lens, (float)(place % DEPTH_COLUMNS), (float)(place / DEPTH_COLUMNS), (float)mm / 1000.0f, &x, &y);
	// A cell reaches from half a place before its first one to half a place after its fourth.
	const float columns[2] = { (x + 0.5f) / 4.0f, ((COLOUR_WIDTH - 1) - x + 0.5f) / 4.0f };
	const float row = (y + 0.5f) / 4.0f;
	for (uint32_t i = 0; i < 2; i++) {
		if (columns[i] < ALIGN_REACH || columns[i] >= ALIGN_COLUMNS - ALIGN_REACH)
			return false;
		sample->column[i] = (int16_t)columns[i];
	}
	sample->row = (int16_t)row;
	return row >= ALIGN_REACH && row < ALIGN_ROWS - ALIGN_REACH;
}

// Whether the outline has come or gone at a place, and at two of its neighbours: one alone is only the sensor's noise.
static bool has_changed(const Align *align, const Outline *outline, uint32_t place)
{
	const uint32_t row = place / DEPTH_COLUMNS;
	const uint32_t column = place % DEPTH_COLUMNS;
	if (align->player[place] == outline->player[place] || row == 0 || column == 0 || row + 1 == DEPTH_ROWS ||
		column + 1 == DEPTH_COLUMNS)
		return false;
	const uint32_t about[4] = { place - 1, place + 1, place - DEPTH_COLUMNS, place + DEPTH_COLUMNS };
	uint32_t with = 0;
	for (uint32_t i = 0; i < 4; i++)
		with += align->player[about[i]] != outline->player[about[i]] && align->player[about[i]] == align->player[place];
	return with >= 2;
}

// Takes one of every so many places where the outline has come or gone. How many they are.
static uint32_t take_samples(const Align *align, const Outline *outline, uint32_t stride, Sample samples[SAMPLES_MOST])
{
	ColourLens usual;
	colour_lens_usual(&usual);
	uint32_t next = 0;
	uint32_t count = 0;
	for (uint32_t i = 0; i < OUTLINE_PLACES && count < SAMPLES_MOST; i++) {
		if (align->player[i] == outline->player[i] || !has_changed(align, outline, i) || next++ % stride)
			continue;
		// How far off the player is or was there.
		const uint32_t mm = outline->player[i] ? outline->mm[i] : align->mm[i];
		count += mm && sample_at(&usual, i, mm, &samples[count]);
	}
	return count;
}

// Adds what the cells say where the samples are, under each shift.
static void add_up(Align *align, const Sample *samples, uint32_t count, float each)
{
	for (uint32_t mirrored = 0; mirrored < 2; mirrored++) {
		for (uint32_t down = 0; down < ALIGN_SHIFTS; down++) {
			int32_t sums[ALIGN_SHIFTS] = { 0 };
			for (uint32_t i = 0; i < count; i++) {
				const uint32_t row = (uint32_t)samples[i].row + down - ALIGN_REACH;
				const uint32_t column = (uint32_t)samples[i].column[mirrored] - ALIGN_REACH;
				const int8_t *const line = &align->says[row * ALIGN_COLUMNS + column];
				for (uint32_t aside = 0; aside < ALIGN_SHIFTS; aside++)
					sums[aside] += line[aside];
			}
			for (uint32_t aside = 0; aside < ALIGN_SHIFTS; aside++) {
				float *const score = &align->scores[mirrored][down][aside];
				*score = FADES * *score + each * (float)sums[aside];
			}
		}
	}
	align->weight = FADES * align->weight + each * (float)(count * FULL);
}

// Holds this look against the one that was kept. False if that says nothing.
//
// Where the player's outline has come or gone, the colours have changed from the room's to theirs or back. Whatever else has
// changed is theirs as well, or lies in their shadow, or somebody else moves there; but under no other shift has nearly all, look
// after look.
static bool compare(Align *align, const Outline *outline, uint32_t changed)
{
	static Sample samples[SAMPLES_MOST];
	const uint32_t stride = changed / SAMPLES_MOST + 1;
	const uint32_t count = take_samples(align, outline, stride, samples);
	// Whoever stands at the picture's edge shows too little that every shift has.
	if (count * stride < SAMPLES_LEAST)
		return false;
	weigh_cells(align);
	// Each sample stands for as many places as were left out.
	add_up(align, samples, count, (float)stride);
	align->looks++;
	return true;
}

static void best_of(const float scores[ALIGN_SHIFTS][ALIGN_SHIFTS], uint32_t *down, uint32_t *aside)
{
	*down = 0;
	*aside = 0;
	for (uint32_t i = 0; i < ALIGN_SHIFTS; i++) {
		for (uint32_t k = 0; k < ALIGN_SHIFTS; k++) {
			if (scores[i][k] > scores[*down][*aside]) {
				*down = i;
				*aside = k;
			}
		}
	}
}

static uint32_t apart(uint32_t one, uint32_t other)
{
	return one > other ? one - other : other - one;
}

// The best of all shifts that are far from the one that was found.
static float next_best(const float scores[ALIGN_SHIFTS][ALIGN_SHIFTS], uint32_t down, uint32_t aside)
{
	float next = -1e30f;
	for (uint32_t i = 0; i < ALIGN_SHIFTS; i++) {
		for (uint32_t k = 0; k < ALIGN_SHIFTS; k++) {
			const float far = (float)(apart(i, down) * apart(i, down) + apart(k, aside) * apart(k, aside));
			if (far > APART * APART)
				next = fmaxf(next, scores[i][k]);
		}
	}
	return next;
}

// Whether the best shift is told about as well up and down as it is to the sides, by how much worse those are that lie two cells
// off each way.
static bool told_evenly(const Align *align)
{
	const float(*const scores)[ALIGN_SHIFTS] = align->scores[align->mirrored];
	float next[2] = { -1e30f, -1e30f };
	for (uint32_t i = 0; i < ALIGN_SHIFTS; i++) {
		for (uint32_t k = 0; k < ALIGN_SHIFTS; k++) {
			const uint32_t down = apart(i, align->down);
			const uint32_t aside = apart(k, align->aside);
			if (down == 2 && aside <= 1)
				next[0] = fmaxf(next[0], scores[i][k]);
			if (aside == 2 && down <= 1)
				next[1] = fmaxf(next[1], scores[i][k]);
		}
	}
	const float best = scores[align->down][align->aside];
	const float worse[2] = { best - next[0], best - next[1] };
	return worse[0] >= EVEN_LEAST * worse[1] && worse[1] >= EVEN_LEAST * worse[0];
}

float align_margin(const Align *align)
{
	if (align->looks == 0)
		return 0.0f;
	const float(*const scores)[ALIGN_SHIFTS] = align->scores[align->mirrored];
	return (scores[align->down][align->aside] - next_best(scores, align->down, align->aside)) / align->weight;
}

float align_mirror_margin(const Align *align)
{
	if (align->looks == 0)
		return 0.0f;
	uint32_t down;
	uint32_t aside;
	best_of(align->scores[!align->mirrored], &down, &aside);
	return (align->scores[align->mirrored][align->down][align->aside] - align->scores[!align->mirrored][down][aside]) / align->weight;
}

// How far from the middle one of three the top of a parabola through them lies, in steps.
static float top_of(float before, float at, float after)
{
	const float bend = before - 2.0f * at + after;
	return bend < -1e-3f ? fminf(fmaxf(0.5f * (before - after) / bend, -0.5f), 0.5f) : 0.0f;
}

bool align_best(const Align *align, ColourLens *lens)
{
	const uint32_t i = align->down;
	const uint32_t k = align->aside;
	colour_lens_usual(lens);
	lens->mirrored = align->mirrored;
	// At the edge of all that is tried it may as well lie beyond.
	if (align->looks == 0 || i == 0 || k == 0 || i + 1 == ALIGN_SHIFTS || k + 1 == ALIGN_SHIFTS)
		return false;
	const float(*const scores)[ALIGN_SHIFTS] = align->scores[align->mirrored];
	const float right = 4.0f * ((float)k - ALIGN_REACH + top_of(scores[i][k - 1], scores[i][k], scores[i][k + 1]));
	// What lies farther right in a mirrored picture lies farther left in the lens's own.
	lens->aside += align->mirrored ? -right : right;
	lens->down += 4.0f * ((float)i - ALIGN_REACH + top_of(scores[i - 1][k], scores[i][k], scores[i + 1][k]));
	return true;
}

// What the scores say so far. True if that can be relied on.
static bool settle(Align *align, ColourLens *lens)
{
	uint32_t down[2];
	uint32_t aside[2];
	float best[2];
	for (uint32_t i = 0; i < 2; i++) {
		best_of(align->scores[i], &down[i], &aside[i]);
		best[i] = align->scores[i][down[i]][aside[i]];
	}
	const uint32_t mirrored = best[1] > best[0];
	const bool same = align->in_row > 0 && mirrored == align->mirrored && apart(down[mirrored], align->down) <= 1 &&
		apart(aside[mirrored], align->aside) <= 1;
	align->in_row = same ? align->in_row + 1 : 1;
	align->mirrored = mirrored;
	align->down = down[mirrored];
	align->aside = aside[mirrored];
	align->even = told_evenly(align);
	ColourLens now;
	if (!align_best(align, &now) || align->looks < (align->even ? LOOKS_LEAST : LOOKS_ENOUGH) || align->in_row < IN_ROW_LEAST ||
		align_margin(align) < MARGIN_LEAST || align_mirror_margin(align) < MIRROR_LEAST)
		return false;
	*lens = now;
	return true;
}

bool align_look(Align *align, const Outline *outline, const uint8_t picture[COLOUR_BYTES], ColourLens *lens)
{
	const bool now = align_wants(align);
	align->waited++;
	if (!outline->seen || !now)
		return false;
	uint32_t changed = 0;
	for (uint32_t i = 0; i < OUTLINE_PLACES && align->kept; i++)
		changed += align->player[i] != outline->player[i];
	// Until enough has changed the look that is kept stays the same.
	if (align->kept && changed < CHANGED_LEAST)
		return false;
	align->waited = 0;
	make_cells(picture, align->now);
	look_at_diagonals(align, picture);
	const bool said = align->kept && compare(align, outline, changed);
	keep(align, outline);
	if (!said || !settle(align, lens))
		return false;
	align->found = true;
	return true;
}
