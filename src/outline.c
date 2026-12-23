#include "outline.h"

#include <math.h>
#include <string.h>

enum {
	GROUPS_MAX = 200,
	// A group of fewer places is nothing.
	GROUP_LEAST = 5,
	// How many pictures something must stand before it is the room: where nothing was known; behind what was; and before
	// it, which a player who stands still may be.
	WAIT_FIRST = 6,
	WAIT_FARTHER = 12,
	WAIT_NEARER = 900,
	// Nobody for so many pictures, and whoever comes next is new.
	UNSEEN_MOST = 30,
	// Heights from the lens in steps of 2 cm, from this far below it.
	HEIGHTS = 160,
	// Heights above the floor in steps of 1 cm.
	TALLS = 260,
};

static const float BELOW = -2.7f;
static const float HEIGHT_STEP = 0.02f;
// The farthest a player may be, metres from the sensor.
static const float FARTHEST = 4.8f;
// Where the room isn't known, what lies lower than this is the floor.
static const float FLOOR_THICK = 0.06f;
// How far the floor may tell the way up to be off: 6 degrees.
static const float LEAN_MOST = 0.105f;
// The skin of a player that the sensor can see, square metres, at most; what is larger is the room.
static const float AREA_MOST = 1.7f;

typedef struct {
	uint32_t count;
	// Of its places, those that were the player's in the last picture.
	uint32_t before;
	// Neighbours of other groups that are farther off, and nearer.
	uint32_t farther, nearer;
	float area;
	Vec sum, least, most;
} Group;

void outline_start(Outline *outline)
{
	memset(outline, 0, sizeof *outline);
	outline->right = vec(1.0f, 0.0f, 0.0f);
	outline->up = vec(0.0f, 1.0f, 0.0f);
	outline->away = vec(0.0f, 0.0f, 1.0f);
	outline->high = 1.0f;
	outline->unseen = UNSEEN_MOST;
}

void outline_forget_room(Outline *outline)
{
	memset(outline->room, 0, sizeof outline->room);
	memset(outline->next, 0, sizeof outline->next);
	memset(outline->stood, 0, sizeof outline->stood);
	outline->floor = false;
	outline->pictures = 0;
}

static void set_up(Outline *outline, Vec up)
{
	outline->up = vec_unit(up, vec(0.0f, 1.0f, 0.0f));
	outline->away = vec_square(vec(0.0f, 0.0f, 1.0f), outline->up, vec(0.0f, 0.0f, 1.0f));
	outline->right = vec_cross(outline->up, outline->away);
}

// Where each place is, for its row and column at once: a row's share and a column's are only added.
static void place_all(Outline *outline)
{
	float across[DEPTH_COLUMNS];
	float unused;
	for (uint32_t column = 0; column < DEPTH_COLUMNS; column++)
		depth_place((float)column, 0.0f, 1.0f, &across[column], &unused, &unused);
	for (uint32_t row = 0; row < DEPTH_ROWS; row++) {
		float upward;
		float ahead;
		depth_place(0.0f, (float)row, 1.0f, &unused, &upward, &ahead);
		const float x = upward * outline->right.y + ahead * outline->right.z;
		const float y = upward * outline->up.y + ahead * outline->up.z;
		const float z = upward * outline->away.y + ahead * outline->away.z;
		for (uint32_t column = 0; column < DEPTH_COLUMNS; column++) {
			const uint32_t place = row * DEPTH_COLUMNS + column;
			const float mm = (float)outline->mm[place];
			outline->x[place] = mm * (x + across[column] * outline->right.x);
			outline->y[place] = mm * (y + across[column] * outline->up.x) + outline->high;
			outline->z[place] = -mm * (z + across[column] * outline->away.x);
		}
	}
}

// Solves for the plane y = a + b x + c z through the sums of its points, or false if they don't lie widely enough.
static bool solve_plane(double n, const double sums[8], double plane[3])
{
	const double x = sums[0] / n;
	const double y = sums[1] / n;
	const double z = sums[2] / n;
	const double xx = sums[3] / n - x * x;
	const double xz = sums[4] / n - x * z;
	const double zz = sums[5] / n - z * z;
	const double xy = sums[6] / n - x * y;
	const double zy = sums[7] / n - z * y;
	const double whole = xx * zz - xz * xz;
	if (xx < 0.02 || zz < 0.02 || whole < 1e-5)
		return false;
	plane[1] = (xy * zz - zy * xz) / whole;
	plane[2] = (zy * xx - xy * xz) / whole;
	plane[0] = y - plane[1] * x - plane[2] * z;
	return true;
}

// The lowest height at which much of the picture lies, then the plane through it, which also puts right what the
// accelerometer is off by. Heights are from the lens here.
static bool find_floor(Outline *outline)
{
	uint32_t heights[HEIGHTS] = { 0 };
	uint32_t said = 0;
	for (uint32_t place = 0; place < OUTLINE_PLACES; place++) {
		if (!outline->mm[place] || outline->player[place])
			continue;
		const float step = (outline->y[place] - outline->high - BELOW) / HEIGHT_STEP;
		said++;
		if (step >= 0.0f && step < HEIGHTS)
			heights[(uint32_t)step]++;
	}
	uint32_t at = 0;
	uint32_t below = 0;
	for (uint32_t i = 1; i + 1 < HEIGHTS && !at; i++) {
		const uint32_t here = heights[i - 1] + heights[i] + heights[i + 1];
		if (here >= 80 && here * 100 >= said && below * 4 < here && heights[i] >= heights[i + 1])
			at = i;
		below += heights[i - 1];
	}
	if (!at)
		return false;
	double plane[3] = { BELOW + ((double)at + 0.5) * HEIGHT_STEP, 0.0, 0.0 };
	for (uint32_t round = 0; round < 3; round++) {
		const double thick = round == 0 ? 0.08 : 0.04;
		double sums[8] = { 0.0 };
		double n = 0.0;
		for (uint32_t place = 0; place < OUTLINE_PLACES; place++) {
			if (!outline->mm[place] || outline->player[place])
				continue;
			const double x = outline->x[place];
			const double y = outline->y[place] - outline->high;
			const double z = outline->z[place];
			if (fabs(y - plane[0] - plane[1] * x - plane[2] * z) > thick)
				continue;
			sums[0] += x;
			sums[1] += y;
			sums[2] += z;
			sums[3] += x * x;
			sums[4] += x * z;
			sums[5] += z * z;
			sums[6] += x * y;
			sums[7] += z * y;
			n += 1.0;
		}
		if (n < 60.0 || !solve_plane(n, sums, plane))
			return false;
		if (fabs(plane[1]) > LEAN_MOST || fabs(plane[2]) > LEAN_MOST)
			return false;
	}
	// The plane's own way up. z runs against `away`.
	const Vec leant = vec_along(outline->up, outline->right, (float)-plane[1]);
	const Vec up = vec_unit(vec_along(leant, outline->away, (float)plane[2]), outline->up);
	const float high = (float)(-plane[0] / sqrt(1.0 + plane[1] * plane[1] + plane[2] * plane[2]));
	if (high < 0.1f || high > 2.6f)
		return false;
	set_up(outline, up);
	outline->high = high;
	return true;
}

// How far apart two readings of one thing may be: some three of the sensor's own steps, which grow with the distance.
static uint32_t slack(uint32_t mm)
{
	return 12 + (uint32_t)((float)mm * (float)mm * 9.2e-6f);
}

static bool same(uint32_t a, uint32_t b)
{
	const uint32_t apart = a > b ? a - b : b - a;
	return apart <= slack(a > b ? a : b);
}

// Neighbours belong together that are no farther apart than this.
static uint32_t link(uint32_t mm)
{
	return 70 + mm * 6 / 1000;
}

// Whether a place may be somebody: before the room, or, where that isn't known, above the floor.
static bool may_be(const Outline *outline, uint32_t place)
{
	const uint32_t mm = outline->mm[place];
	if (!mm || -outline->z[place] > FARTHEST || outline->y[place] > 2.6f)
		return false;
	if (outline->room[place])
		return mm + slack(outline->room[place]) < outline->room[place];
	return outline->y[place] > FLOOR_THICK;
}

static void take_in(Group *group, const Outline *outline, uint32_t place, float across)
{
	const Vec at = vec(outline->x[place], outline->y[place], outline->z[place]);
	const float side = (float)outline->mm[place] * across;
	group->count++;
	group->before += outline->player[place];
	group->area += side * side;
	group->sum = vec_add(group->sum, at);
	group->least = vec(fminf(group->least.x, at.x), fminf(group->least.y, at.y), fminf(group->least.z, at.z));
	group->most = vec(fmaxf(group->most.x, at.x), fmaxf(group->most.y, at.y), fmaxf(group->most.z, at.z));
}

// The groups of places that hang together, from 1; returns how many there are.
static uint32_t find_groups(Outline *outline, Group groups[GROUPS_MAX])
{
	static const int32_t beside[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
	float left;
	float right;
	float unused;
	depth_place(0.0f, 0.0f, 1.0f, &left, &unused, &unused);
	depth_place(1.0f, 0.0f, 1.0f, &right, &unused, &unused);
	uint32_t count = 1;
	memset(outline->group, 0, sizeof outline->group);
	for (uint32_t first = 0; first < OUTLINE_PLACES && count < GROUPS_MAX; first++) {
		if (outline->group[first] || !may_be(outline, first))
			continue;
		Group *const group = &groups[count];
		*group = (Group){ .least = { 1e9f, 1e9f, 1e9f }, .most = { -1e9f, -1e9f, -1e9f } };
		uint32_t head = 0;
		uint32_t tail = 0;
		outline->queue[tail++] = (uint16_t)first;
		outline->group[first] = (uint16_t)count;
		while (head < tail) {
			const uint32_t place = outline->queue[head++];
			const int32_t column = (int32_t)(place % DEPTH_COLUMNS);
			const int32_t row = (int32_t)(place / DEPTH_COLUMNS);
			const uint32_t mm = outline->mm[place];
			take_in(group, outline, place, left - right);
			for (uint32_t i = 0; i < 4; i++) {
				const int32_t x = column + beside[i][0];
				const int32_t y = row + beside[i][1];
				if (x < 0 || y < 0 || x >= DEPTH_COLUMNS || y >= DEPTH_ROWS)
					continue;
				const uint32_t other = (uint32_t)(y * DEPTH_COLUMNS + x);
				const uint32_t there = outline->mm[other];
				if (!there || outline->group[other] == count)
					continue;
				if (there > mm + link(mm)) {
					group->farther++;
				} else if (there + link(mm) < mm) {
					group->nearer++;
				} else if (!outline->group[other] && may_be(outline, other)) {
					outline->group[other] = (uint16_t)count;
					outline->queue[tail++] = (uint16_t)other;
				}
			}
		}
		if (group->count >= GROUP_LEAST) {
			count++;
			continue;
		}
		// Too few: they stay marked so that they aren't gone through again.
		for (uint32_t i = 0; i < tail; i++)
			outline->group[outline->queue[i]] = UINT16_MAX;
	}
	return count - 1;
}

static Vec middle_of(const Group *group)
{
	return vec_scale(group->sum, 1.0f / (float)group->count);
}

// Whether a group nobody has pointed out yet is a person on their feet: as tall, as wide and with as much skin to be
// seen, and standing before what is around it, not behind.
static bool like_a_person(const Group *group)
{
	return group->most.y > 0.95f && group->most.y < 2.35f && group->least.y < 0.75f && group->area > 0.18f &&
		group->area < AREA_MOST && group->most.x - group->least.x > 0.2f && group->most.x - group->least.x < 2.2f &&
		group->most.z - group->least.z < 1.5f && -middle_of(group).z > 0.9f && group->farther > 2 * group->nearer;
}

// The group that is the player, or 0.
static uint32_t find_player(const Outline *outline, const Group *groups, uint32_t count)
{
	uint32_t best = 0;
	float most = 0.0f;
	const bool known = outline->unseen < UNSEEN_MOST;
	for (uint32_t i = 1; i <= count; i++) {
		const Group *const group = &groups[i];
		const Vec middle = middle_of(group);
		float worth = 0.0f;
		if (known) {
			// Whoever was there before, by where they were: as much of them as can be, and little else.
			const float off = vec_length(vec_sub(middle, outline->middle));
			const uint32_t either = group->count > outline->count ? group->count : outline->count;
			if (group->area > 0.03f && group->area < AREA_MOST && (group->before > 0 || off < 0.7f))
				worth = (float)group->before / (float)(either + 1) + 0.3f * fminf(group->area, outline->area) / (0.3f + off);
		} else if (like_a_person(group)) {
			worth = group->area / (1.0f + fabsf(middle.x));
		} else if (outline->pictures > 45 && group->area > 0.2f && group->area < AREA_MOST && middle.y > 0.12f) {
			// In a known room whatever has come into it is somebody, in any posture, though less surely.
			worth = 0.3f * group->area / (1.0f + fabsf(middle.x));
		}
		if (worth > most) {
			most = worth;
			best = i;
		}
	}
	return best;
}

// Whether another group is a part of the player that what hangs between them doesn't show: a hand held out before the
// chest, a foot beyond a shadow. What was the player's a picture ago stays so, however large: an arm held across the hips
// parts the legs from the rest. But two who each look like a person are two.
static bool belongs(const Group *part, const Group *whole)
{
	const bool theirs = part->before * 2 > part->count && !(like_a_person(part) && like_a_person(whole));
	const float near = theirs ? 0.35f : 0.10f;
	return (theirs || part->area < whole->area * 0.5f) && part->most.x > whole->least.x - near &&
		part->least.x < whole->most.x + near && part->most.y > whole->least.y - near && part->least.y < whole->most.y + near &&
		part->least.z > whole->least.z - (theirs ? 0.85f : 0.25f) && part->most.z < whole->most.z + 0.85f;
}

static void mark_player(Outline *outline, const Group *groups, uint32_t count, uint32_t player)
{
	bool is[GROUPS_MAX] = { false };
	for (uint32_t i = 1; i <= count; i++)
		is[i] = i == player || belongs(&groups[i], &groups[player]);
	uint32_t talls[TALLS] = { 0 };
	Vec sum = vec(0.0f, 0.0f, 0.0f);
	outline->least = vec(1e9f, 1e9f, 1e9f);
	outline->most = vec(-1e9f, -1e9f, -1e9f);
	outline->count = 0;
	for (uint32_t place = 0; place < OUTLINE_PLACES; place++) {
		const uint32_t group = outline->group[place];
		outline->player[place] = group && group <= count && is[group];
		if (!outline->player[place])
			continue;
		const Vec at = vec(outline->x[place], outline->y[place], outline->z[place]);
		outline->count++;
		sum = vec_add(sum, at);
		outline->least = vec(fminf(outline->least.x, at.x), fminf(outline->least.y, at.y), fminf(outline->least.z, at.z));
		outline->most = vec(fmaxf(outline->most.x, at.x), fmaxf(outline->most.y, at.y), fmaxf(outline->most.z, at.z));
		const float tall = at.y * 100.0f;
		talls[tall <= 0.0f ? 0 : tall >= TALLS - 1 ? TALLS - 1 : (uint32_t)tall]++;
	}
	outline->area = 0.0f;
	for (uint32_t i = 1; i <= count; i++)
		outline->area += is[i] ? groups[i].area : 0.0f;
	outline->middle = vec_scale(sum, 1.0f / (float)(outline->count ? outline->count : 1));
	uint32_t above = 0;
	uint32_t tall = TALLS;
	while (tall > 1 && above * 200 <= outline->count)
		above += talls[--tall];
	outline->top = ((float)tall + 0.5f) / 100.0f;
}

static void learn_place(Outline *outline, uint32_t place)
{
	const uint32_t mm = outline->mm[place];
	const uint32_t room = outline->room[place];
	if (room && same(mm, room)) {
		outline->room[place] = (uint16_t)((room * 15 + mm + 8) / 16);
		outline->stood[place] = 0;
		return;
	}
	if (!outline->next[place] || !same(mm, outline->next[place])) {
		outline->next[place] = (uint16_t)mm;
		outline->stood[place] = 0;
		return;
	}
	const uint32_t wait = !room ? WAIT_FIRST : mm > room ? WAIT_FARTHER : WAIT_NEARER;
	if (++outline->stood[place] >= wait) {
		outline->room[place] = (uint16_t)mm;
		outline->stood[place] = 0;
	}
}

// The room, wherever the player isn't, nor beside them, where the sensor says now this and now that.
static void learn_room(Outline *outline)
{
	enum { BESIDE = 3 };
	uint8_t *const beside = (uint8_t *)outline->queue;
	for (uint32_t place = 0; place < OUTLINE_PLACES; place++) {
		uint32_t steps = outline->player[place] ? 0 : BESIDE;
		if (steps && place % DEPTH_COLUMNS && beside[place - 1] + 1u < steps)
			steps = beside[place - 1] + 1u;
		if (steps && place >= DEPTH_COLUMNS && beside[place - DEPTH_COLUMNS] + 1u < steps)
			steps = beside[place - DEPTH_COLUMNS] + 1u;
		beside[place] = (uint8_t)steps;
	}
	for (uint32_t place = OUTLINE_PLACES; place-- > 0;) {
		uint32_t steps = beside[place];
		if (steps && place % DEPTH_COLUMNS != DEPTH_COLUMNS - 1 && beside[place + 1] + 1u < steps)
			steps = beside[place + 1] + 1u;
		if (steps && place + DEPTH_COLUMNS < OUTLINE_PLACES && beside[place + DEPTH_COLUMNS] + 1u < steps)
			steps = beside[place + DEPTH_COLUMNS] + 1u;
		beside[place] = (uint8_t)steps;
		if (steps == BESIDE && outline->mm[place])
			learn_place(outline, place);
	}
}

bool outline_take(Outline *outline, const uint16_t mm[OUTLINE_PLACES], Vec up)
{
	// Where the player was and something much farther off is now, they have gone from.
	for (uint32_t place = 0; place < OUTLINE_PLACES; place++) {
		if (mm[place] > outline->mm[place] + 250)
			outline->player[place] = 0;
	}
	memcpy(outline->mm, mm, sizeof outline->mm);
	if (!outline->floor) {
		set_up(outline, up);
		place_all(outline);
		outline->floor = find_floor(outline);
	}
	place_all(outline);
	static Group groups[GROUPS_MAX];
	const uint32_t count = find_groups(outline, groups);
	const uint32_t player = find_player(outline, groups, count);
	outline->seen = player != 0;
	if (player) {
		mark_player(outline, groups, count, player);
		outline->unseen = 0;
	} else {
		memset(outline->player, 0, sizeof outline->player);
		outline->count = 0;
		outline->unseen++;
	}
	learn_room(outline);
	outline->pictures++;
	return outline->seen;
}

Vec outline_place(const Outline *outline, uint32_t column, uint32_t row, float mm)
{
	Vec lens;
	depth_place((float)column, (float)row, mm, &lens.x, &lens.y, &lens.z);
	return vec(vec_dot(lens, outline->right), vec_dot(lens, outline->up) + outline->high, -vec_dot(lens, outline->away));
}

Vec outline_to_lens(const Outline *outline, Vec at)
{
	return vec_along(vec_along(vec_scale(outline->right, at.x), outline->up, at.y - outline->high), outline->away, -at.z);
}

bool outline_seen_at(const Outline *outline, Vec at, float *column, float *row, float *far)
{
	const Vec lens = outline_to_lens(outline, at);
	*far = lens.z;
	return depth_seen(lens.x, lens.y, lens.z, column, row) && *column > -0.5f && *row > -0.5f &&
		*column < DEPTH_COLUMNS - 0.5f && *row < DEPTH_ROWS - 0.5f;
}
