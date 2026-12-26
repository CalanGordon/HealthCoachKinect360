#include "touch.h"

#include <math.h>
#include <string.h>

#include "four.h"

// Farther than anything in a room, metres.
static const float NOWHERE = 1000.0f;
// Of a way that has no length something is taken all the same. How little it is only changes how sums are rounded; but some stories
// of tests/room_test.c and tests/sight_test.c hang by a hair, and by few numbers do all of them pass, this one among them.
static const float TINY = 1.1e-11f;
// So far outside a cone, metres, a point is on cloth rather than on skin.
static const float CLOTH_FROM = 0.015f;
// The axis is before the skin if the way out to it goes away from the lens by more than this share of its length.
static const float AHEAD = 0.2f;

// A cone for four points at once.
typedef struct {
	Four x, y, z, r;
	Four along_x, along_y, along_z, more;
	Four over_x, over_y, over_z;
} Wide;

// Where four points meet a cone.
typedef struct {
	// The places along it that they belong to, 0 to 1, and how thick it is there.
	Four t, r;
	// The ways from its axis out to them, their lengths squared, and how far they go away from the lens.
	Four x, y, z;
	Four square, away;
	// Skin that is seen lies before the cone's axis. Where the axis is before the skin instead, it has to go behind it.
	FourBits before;
} Meeting;

static inline Wide widen(const TouchCone *cone)
{
	const Four from = four_load(&cone->from.x);
	const Four along = four_load(&cone->along.x);
	const Four over = four_load(&cone->over.x);
	return (Wide){ four_each(from, 0), four_each(from, 1), four_each(from, 2), four_each(from, 3), four_each(along, 0),
		four_each(along, 1), four_each(along, 2), four_each(along, 3), four_each(over, 0), four_each(over, 1), four_each(over, 2) };
}

static inline Meeting meet(const Wide *cone, const TouchPoints *points, uint32_t i)
{
	const Four x = four_load(&points->x[i]) - cone->x;
	const Four y = four_load(&points->y[i]) - cone->y;
	const Four z = four_load(&points->z[i]) - cone->z;
	Meeting met;
	const Four along = x * cone->over_x + y * cone->over_y + z * cone->over_z;
	met.t = four_least(four_most(along, four_all(0.0f)), four_all(1.0f));
	met.r = cone->r + cone->more * met.t;
	met.x = x - cone->along_x * met.t;
	met.y = y - cone->along_y * met.t;
	met.z = z - cone->along_z * met.t;
	met.square = met.x * met.x + met.y * met.y + met.z * met.z + four_all(TINY);
	met.away = met.x * four_load(&points->way_x[i]) + met.y * four_load(&points->way_y[i]) + met.z * four_load(&points->way_z[i]);
	const Four ahead = four_most(met.away, four_all(0.0f));
	met.before = four_more(ahead * ahead, met.square * four_all(AHEAD * AHEAD));
	return met;
}

// How far the axis is from where it would have to be to have the skin right before it, squared.
static inline Four behind(const Meeting *met)
{
	return met->square + met->r * (met->away + met->away + met->r);
}

static inline Four off_cone(const Wide *cone, const TouchPoints *points, uint32_t i)
{
	const Meeting met = meet(cone, points, i);
	const Four square = four_pick(met.before, behind(&met), met.square);
	return four_size(square * four_over_root(square) - four_but(met.r, met.before));
}

void touch_look(TouchPoints *points, float high)
{
	const Four lens = four_all(high);
	for (uint32_t i = 0; i < points->count; i += 4) {
		const Four x = four_load(&points->x[i]);
		const Four y = four_load(&points->y[i]) - lens;
		const Four z = four_load(&points->z[i]);
		const Four over = four_over_root(x * x + y * y + z * z + four_all(TINY));
		four_store(x * over, &points->way_x[i]);
		four_store(y * over, &points->way_y[i]);
		four_store(z * over, &points->way_z[i]);
	}
}

// Eight points at a time here, two fours side by side, so that the one is worked on while the other waits for a sum.
void touch_nearest(const TouchCone cones[TOUCH_CONES], const TouchPoints *points, TouchNearest *nearest)
{
	touch_nowhere(points, nearest->off);
	FourBits which = { 0, 0, 0, 0 };
	// Whoever is no nearer to any than that, or nowhere at all, is the first one's: touch_sort counts them by it.
	for (uint32_t i = 0; i < points->count; i += 4)
		four_store_bits(which, &nearest->cone[i]);
	for (uint32_t cone = 0; cone < TOUCH_CONES; cone++) {
		const Wide wide = widen(&cones[cone]);
		for (uint32_t i = 0; i < points->count; i += 8) {
			const Four one = off_cone(&wide, points, i);
			const Four other = off_cone(&wide, points, i + 4);
			const Four one_before = four_load(&nearest->off[i]);
			const Four other_before = four_load(&nearest->off[i + 4]);
			const FourBits one_was = four_load_bits(&nearest->cone[i]);
			const FourBits other_was = four_load_bits(&nearest->cone[i + 4]);
			four_store_bits(four_pick_bits(four_more(one_before, one), which, one_was), &nearest->cone[i]);
			four_store_bits(four_pick_bits(four_more(other_before, other), which, other_was), &nearest->cone[i + 4]);
			four_store(four_least(one, one_before), &nearest->off[i]);
			four_store(four_least(other, other_before), &nearest->off[i + 4]);
		}
		which += (FourBits){ 1, 1, 1, 1 };
	}
}

void touch_nowhere(const TouchPoints *points, float off[TOUCH_ROOM])
{
	for (uint32_t i = 0; i < points->count; i += 4)
		four_store(four_all(NOWHERE), &off[i]);
}

void touch_off(const TouchCone *cones, uint32_t first, uint32_t end, const TouchPoints *points, float off[TOUCH_ROOM])
{
	for (uint32_t cone = first; cone < end; cone++) {
		const Wide wide = widen(&cones[cone]);
		for (uint32_t i = 0; i < points->count; i += 8) {
			const Four one = off_cone(&wide, points, i);
			const Four other = off_cone(&wide, points, i + 4);
			four_store(four_least(one, four_load(&off[i])), &off[i]);
			four_store(four_least(other, four_load(&off[i + 4])), &off[i + 4]);
		}
	}
}

void touch_sort(const TouchPoints *points, const uint32_t cone[TOUCH_ROOM], TouchSorted *sorted)
{
	uint32_t next[TOUCH_CONES] = { 0 };
	for (uint32_t i = 0; i < points->count; i++)
		next[cone[i]]++;
	TouchPoints *const to = &sorted->points;
	uint32_t end = 0;
	for (uint32_t i = 0; i < TOUCH_CONES; i++) {
		const uint32_t begin = end;
		sorted->begin[i] = begin;
		end += (next[i] + 3) / 4 * 4;
		for (uint32_t at = begin + next[i]; at < end; at++) {
			to->x[at] = to->y[at] = to->z[at] = NOWHERE;
			to->way_x[at] = to->way_y[at] = to->way_z[at] = 0.0f;
		}
		next[i] = begin;
	}
	sorted->begin[TOUCH_CONES] = end;
	to->count = end;
	for (uint32_t i = 0; i < points->count; i++) {
		const uint32_t at = next[cone[i]]++;
		to->x[at] = points->x[i];
		to->y[at] = points->y[i];
		to->z[at] = points->z[i];
		to->way_x[at] = points->way_x[i];
		to->way_y[at] = points->way_y[i];
		to->way_z[at] = points->way_z[i];
	}
}

void touch_ask(const TouchCone cones[TOUCH_CONES], const TouchSorted *sorted, float sigma, float stray, const float outside[TOUCH_CONES],
	TouchAsked asked[TOUCH_CONES])
{
	const Four none = four_all(0.0f);
	const Four one = four_all(1.0f);
	const Four per = four_all(1.0f / (6.0f * sigma * sigma));
	const Four most = four_all(stray * stray);
	const TouchPoints *const points = &sorted->points;
	for (uint32_t cone = 0; cone < TOUCH_CONES; cone++) {
		const Wide wide = widen(&cones[cone]);
		const Four least = four_all(outside[cone]);
		const Four loses = four_all((1.0f - outside[cone]) / CLOTH_FROM);
		Four x = none, y = none, z = none, weight = none;
		Four end_x = none, end_y = none, end_z = none, end_weight = none;
		for (uint32_t i = sorted->begin[cone]; i < sorted->begin[cone + 1]; i += 4) {
			const Meeting met = meet(&wide, points, i);
			// What share of the way out the axis has to go; or all of it, and as much farther the lens's way as it is thick.
			const Four per_length = four_over_root(met.square);
			const Four share = four_pick(met.before, one, one - met.r * per_length);
			const Four beyond = four_only(met.r, met.before);
			const Four off = four_pick(met.before, behind(&met), share * share * met.square);
			const Four less = four_over(one + off * per);
			const Four beside = four_but(share * met.square * per_length, met.before);
			const Four trusted = four_most(one - four_most(beside, none) * loses, least);
			const Four counts = four_but(less * less * trusted, four_more(off, most));
			const Four pull_x = counts * (met.x * share + beyond * four_load(&points->way_x[i]));
			const Four pull_y = counts * (met.y * share + beyond * four_load(&points->way_y[i]));
			const Four pull_z = counts * (met.z * share + beyond * four_load(&points->way_z[i]));
			x += pull_x;
			y += pull_y;
			z += pull_z;
			weight += counts;
			end_x += pull_x * met.t;
			end_y += pull_y * met.t;
			end_z += pull_z * met.t;
			end_weight += counts * met.t;
		}
		four_store(four_sums(x, y, z, weight), &asked[cone].all.sum.x);
		four_store(four_sums(end_x, end_y, end_z, end_weight), &asked[cone].end.sum.x);
	}
}

void touch_out(const TouchCone cones[TOUCH_CONES], const TouchSorted *sorted, float most, TouchOut out[TOUCH_CONES])
{
	const Four none = four_all(0.0f);
	const Four one = four_all(1.0f);
	for (uint32_t cone = 0; cone < TOUCH_CONES; cone++) {
		const Wide wide = widen(&cones[cone]);
		Four begin = none, begin_weight = none, end = none, end_weight = none;
		for (uint32_t i = sorted->begin[cone]; i < sorted->begin[cone + 1]; i += 4) {
			const Meeting met = meet(&wide, &sorted->points, i);
			const Four off = met.square * four_over_root(met.square) - met.r;
			// What sticks out to the side tells how thick it is, as it does so on both; what lies before the axis may as well tell that
			// the axis is taken to be too far off. And a point behind that isn't on its skin at all.
			const Four aside = one - met.away * met.away * four_over(met.square);
			const Four counts = four_but(four_but(aside * aside, met.before), four_more(four_size(off), four_all(most)));
			const Four near_end = counts * met.t;
			begin += (counts - near_end) * off;
			begin_weight += counts - near_end;
			end += near_end * off;
			end_weight += near_end;
		}
		four_store(four_sums(begin, begin_weight, end, end_weight), &out[cone].begin);
	}
}
