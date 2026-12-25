#include "outline.h"

#include <math.h>
#include <string.h>

enum {
	GROUPS_MAX = 200,
	// A group of fewer places is nothing.
	GROUP_LEAST = 5,
	// Beside what stands before something else the sensor says nothing, over so many places at the most.
	SHADOW_MOST = 6,
	// How many pictures something must stand before it is the room: where nothing was known; behind what was; and before
	// it, which a player who stands still may be.
	WAIT_FIRST = 6,
	WAIT_FARTHER = 12,
	WAIT_NEARER = 900,
	// Where nothing is said for so many pictures on end nothing is: where nothing was known; and where the room was, which may
	// have been somebody who sat there for long.
	WAIT_SILENT = 30,
	WAIT_SILENCED = 60,
	// Nobody for so many pictures, and whoever comes next is new.
	UNSEEN_MOST = 30,
	// Whoever has been the player for so many pictures, hasn't been seen to move at all and didn't come in on their feet may be
	// furniture, and gives way to somebody who comes in; and what hasn't for as many as WAIT_NEARER is.
	SINCE_LEAST = 30,
	// Whoever came in and hasn't moved since, or has shown no sign of life for so many pictures, gives way as well, but only to
	// somebody who has been there for so many; and so does whoever is much less likely to be the player: a child on the carpet,
	// while the player fetched a drink.
	STILL_MOST = 1800,
	RIVAL_MOST = 90,
	// A floor that isn't found within so many pictures is looked for in every so manyth of them only; and the feet are under
	// one for so many on end before it is none.
	FLOOR_FIRST = 30,
	FLOOR_EVERY = 15,
	UNDER_MOST = 10,
	// The lens is as high as the floor that is seen tells once the sensor has stood there for so many pictures.
	STOOD_LEAST = 300,
	// Whoever's legs furniture has hidden has them hidden until they have been seen in as many pictures again, or in so many.
	LEGS_HIDDEN_MOST = 30,
	// Heights from the lens in steps of 2 cm, from this far below it.
	HEIGHTS = 160,
	// Heights in steps of 1 cm, from a metre below the floor on.
	TALLS = 360,
	TALLS_BELOW = 100,
	// A picture that says less than this isn't one: the sensor is only beginning, or something is right before it.
	SAID_LEAST = OUTLINE_PLACES / 10,
	// Nobody comes nearer by so much from one picture to the next, millimetres, or goes back by so much: something else has
	// come before them, or they have gone.
	NEARER_MOST = 450,
	FARTHER_MOST = 250,
	// Whoever has been hidden for so many pictures has gone.
	HIDDEN_MOST = 90,
};

static const float BELOW = -2.7f;
static const float HEIGHT_STEP = 0.02f;
// The farthest a player may be, metres from the sensor.
static const float FARTHEST = 4.8f;
// Where the room isn't known, what lies lower than this is the floor.
static const float FLOOR_THICK = 0.06f;
// Of somebody who lies flat on it, what is seen is higher than this in the mean; a mat or a blanket isn't.
static const float LIES_LEAST = 0.09f;
// How far the floor may tell the way up to be off: 6 degrees.
static const float LEAN_MOST = 0.105f;
// The skin of a player that the sensor can see, square metres, at most; what is larger is the room.
static const float AREA_MOST = 1.7f;
// And of somebody of middle size who stands facing it.
static const float AREA_USUAL = 0.6f;
// How much likelier somebody must be than whoever is taken for the player, to take their place.
static const float LIKELIER = 1.5f;
// The top of somebody of whom neither the feet nor the floor they stand on can be seen, metres.
static const float TOP_SUPPOSED = 1.72f;
// So far under the floor are the feet of whoever stands on another one, metres.
static const float UNDER_LEAST = 0.12f;
// Of whoever is seen from top to toe this much shows, metres.
static const float WHOLE_LEAST = 1.55f;
// Two readings of how high the lens is are of one place where they are no farther apart than this, metres.
static const float STOOD_WITHIN = 0.15f;
// Beyond this a room that was silent may begin to say something while nobody is there, metres.
static const float SILENT_FROM = 3.5f;
// Nobody moves a limb farther than this from one picture to the next, metres.
static const float LIMB_MOVES = 0.32f;
// So much of the player hidden, and the picture is no good look at them; and with so much of them hidden nothing is learnt of
// it.
static const float HIDDEN_MUCH = 0.35f;
static const float HIDDEN_SOME = 0.10f;
// How much of the box around it a person fills at the most: a door or a cupboard fills all of it.
static const float FILLS_MOST = 0.86f;
// Nobody stands so still that they don't sway by this, millimetres, all of them together; the sensor's noise is nothing over so
// many places.
static const float SWAYS_LEAST = 6.0f;

typedef struct {
	uint32_t count;
	// Of its places, those that were the player's in the last picture; and those where what is behind is known.
	uint32_t before, ahead;
	// Its neighbours that are farther off, or say nothing as far as can be seen, and those that are nearer; and those that it goes
	// on in, though they are known to be the room.
	uint32_t farther, nearer, level;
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
	// Nobody has just carried it in: the first floor that is seen tells how high it stands.
	outline->stood_for = STOOD_LEAST;
	outline->unseen = UNSEEN_MOST;
}

void outline_expect(Outline *outline, const OutlineLimb *limbs, uint32_t count)
{
	outline->limbs = count < OUTLINE_LIMBS ? count : OUTLINE_LIMBS;
	memcpy(outline->limb, limbs, sizeof *limbs * outline->limbs);
}

void outline_carried(Outline *outline)
{
	outline->stood_at = 0.0f;
	outline->stood_for = 0;
	outline->floor = outline->floor == FLOOR_KEPT ? FLOOR_SUPPOSED : outline->floor;
}

void outline_forget_room(Outline *outline)
{
	memset(outline->room, 0, sizeof outline->room);
	memset(outline->next, 0, sizeof outline->next);
	memset(outline->stood, 0, sizeof outline->stood);
	memset(outline->silent, 0, sizeof outline->silent);
	// Whoever tilts a sensor leaves it as high as it stood, unless it has been seen to be elsewhere meanwhile.
	const bool there = outline->floor == FLOOR_KEPT ||
		(outline->floor == FLOOR_SEEN && fabsf(outline->high - outline->stood_at) < STOOD_WITHIN);
	outline->stood_at = there ? outline->stood_at : 0.0f;
	outline->high = outline->stood_at > 0.0f ? outline->stood_at : outline->high;
	outline->floor = outline->stood_at > 0.0f ? FLOOR_KEPT : FLOOR_SUPPOSED;
	outline->stood_for = 0;
	outline->under = 0;
	outline->pictures = 0;
	// A sensor that is turned makes a tree sway, too.
	outline->came = false;
	outline->alive = false;
	outline->since = 0;
	outline->still = 0;
	outline->sways = 0.0f;
	outline->swayed = 0.0f;
	outline->rival = 0;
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

// Whether a place of the picture lies on a plane, whose heights are from the lens.
static bool lies_on(const Outline *outline, uint32_t place, const double plane[3])
{
	static const double THICK = 0.04;
	const double y = outline->y[place] - outline->high;
	return outline->mm[place] && fabs(y - plane[0] - plane[1] * outline->x[place] - plane[2] * outline->z[place]) <= THICK;
}

// Whether a plane that is higher than the floor was is the floor for certain, as the sensor was put lower down: so much of it is seen, square
// metres, and so far from side to side and from near to far, metres squared in the mean, as of no table, seat or bed. Or much of what is taken for
// the player lies on it: they stand on it, and it has been taken for a part of them. A wall goes through every height. So a place counts only if what
// is above it in the picture, by as many rows as take a wall out of the plane, lies on it as well.
static bool is_floor(const Outline *outline, const double plane[3])
{
	static const double AREA_LEAST = 1.2;
	static const double ACROSS_LEAST = 0.25;
	static const double DEEP_LEAST = 0.05;
	static const double WALL_OUT = 0.085;
	float unused;
	float upper;
	float lower;
	depth_place(0.0f, 0.0f, 1.0f, &unused, &upper, &unused);
	depth_place(0.0f, 1.0f, 1.0f, &unused, &lower, &unused);
	const double row = upper - lower;
	double area = 0.0;
	double n = 0.0;
	double sums[4] = { 0.0 };
	uint32_t theirs = 0;
	for (uint32_t place = 0; place < OUTLINE_PLACES; place++) {
		if (!lies_on(outline, place, plane))
			continue;
		// A row is so high there, metres.
		const double high = row * outline->mm[place];
		const uint32_t up = (1 + (uint32_t)(WALL_OUT / high)) * DEPTH_COLUMNS;
		if (place < up || !lies_on(outline, place - up, plane))
			continue;
		const double x = outline->x[place];
		const double z = outline->z[place];
		n += 1.0;
		theirs += outline->player[place];
		// The flatter it is looked at, the more of it a place shows.
		area += high * high * outline->mm[place] / (1000.0 * -plane[0]);
		sums[0] += x;
		sums[1] += z;
		sums[2] += x * x;
		sums[3] += z * z;
	}
	if (outline->count > 0 && theirs * 4 > outline->count)
		return true;
	return area > AREA_LEAST && sums[2] / n - sums[0] / n * (sums[0] / n) > ACROSS_LEAST &&
		sums[3] / n - sums[1] / n * (sums[1] / n) > DEEP_LEAST;
}

// The lowest height at which much of the picture lies, then the plane through it, which also puts right what the
// accelerometer is off by. Heights are from the lens here.
static bool find_floor(Outline *outline)
{
	uint32_t heights[HEIGHTS] = { 0 };
	uint32_t said = 0;
	// What is taken for the player isn't the floor, unless it only seems to be higher than it was.
	const bool theirs = outline->floor == FLOOR_KEPT;
	for (uint32_t place = 0; place < OUTLINE_PLACES; place++) {
		if (!outline->mm[place] || (outline->player[place] && !theirs))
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
			if (!outline->mm[place] || (outline->player[place] && !theirs))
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
	// A table, or a sofa's seat, is above where the player stands; and above where the floor was, unless the sensor was put lower down.
	const float above = outline->floor == FLOOR_BY_FEET ? UNDER_LEAST
		: outline->floor == FLOOR_BY_HEAD || outline->floor == FLOOR_KEPT ? 0.25f : 9.0f;
	if (high < 0.1f || high > 2.6f)
		return false;
	if (high < outline->high - above && !(outline->floor == FLOOR_KEPT && is_floor(outline, plane)))
		return false;
	set_up(outline, up);
	outline->high = high;
	return true;
}

// How far apart two readings of one thing may be: some three of the sensor's own steps, which grow with the distance: 9.2
// millionths of its square, millimetres. In whole numbers, as the console's processor is slow to go from those to others.
static uint32_t slack(uint32_t mm)
{
	return 12 + (uint32_t)((uint64_t)(mm * mm) * 39514 >> 32);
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

// Whether a place may be somebody: before the room, or, where that isn't known, above the floor. What is farther off than the
// room was says that this was none, but somebody, or a door: while there is a player, it may be theirs.
static bool may_be(const Outline *outline, uint32_t place)
{
	const uint32_t mm = outline->mm[place];
	const uint32_t room = outline->room[place];
	if (!mm || -outline->z[place] > FARTHEST || outline->y[place] > 2.6f)
		return false;
	if (room && room != OUTLINE_SILENT && (mm <= room + slack(mm) || outline->unseen >= UNSEEN_MOST))
		return mm + slack(room) < room;
	return outline->floor == FLOOR_SUPPOSED || outline->y[place] > FLOOR_THICK;
}

static void take_in(Group *group, const Outline *outline, uint32_t place, float across)
{
	const Vec at = vec(outline->x[place], outline->y[place], outline->z[place]);
	const float side = (float)outline->mm[place] * across;
	group->count++;
	group->before += outline->player[place];
	group->ahead += outline->room[place] != 0;
	group->area += side * side;
	group->sum = vec_add(group->sum, at);
	group->least = vec(fminf(group->least.x, at.x), fminf(group->least.y, at.y), fminf(group->least.z, at.z));
	group->most = vec(fmaxf(group->most.x, at.x), fmaxf(group->most.y, at.y), fmaxf(group->most.z, at.z));
}

// How far off the first place is that says something, from one on that says nothing, going on by a step; or 0 if the next ones say
// nothing either. The shadow beside a hand or a chair is only a few places wide, and tells nothing of what lies behind.
static uint32_t across_silence(const Outline *outline, int32_t column, int32_t row, const int32_t step[2])
{
	for (uint32_t i = 0; i < SHADOW_MOST; i++) {
		column += step[0];
		row += step[1];
		if (column < 0 || row < 0 || column >= DEPTH_COLUMNS || row >= DEPTH_ROWS)
			return 0;
		const uint32_t mm = outline->mm[(uint32_t)(row * DEPTH_COLUMNS + column)];
		if (mm)
			return mm;
	}
	return 0;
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
				if (outline->group[other] == count)
					continue;
				const bool silent = !outline->mm[other];
				const uint32_t there = silent ? across_silence(outline, x, y, beside[i]) : outline->mm[other];
				if (!there || there > mm + link(mm)) {
					group->farther++;
				} else if (there + link(mm) < mm) {
					group->nearer++;
				} else if (silent) {
					// A hole in it.
					continue;
				} else if (!outline->group[other] && may_be(outline, other)) {
					outline->group[other] = (uint16_t)count;
					outline->queue[tail++] = (uint16_t)other;
				} else {
					group->level++;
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

// Whether the sensor says nothing of what is right below a group, which black trousers swallow.
static bool dark_below(const Outline *outline, const Group *group)
{
	const Vec middle = middle_of(group);
	uint32_t places = 0;
	uint32_t silent = 0;
	for (float y = group->least.y - 0.05f; y > 0.15f; y -= 0.05f) {
		for (int32_t i = -1; i <= 1; i++) {
			float column;
			float row;
			float far;
			if (!outline_seen_at(outline, vec(middle.x + 0.09f * (float)i, y, middle.z), &column, &row, &far))
				continue;
			places++;
			silent += !outline->mm[(uint32_t)(row + 0.5f) * DEPTH_COLUMNS + (uint32_t)(column + 0.5f)];
		}
	}
	return places >= 6 && silent * 2 > places;
}

// Whether a group stands before what is around it: neither behind that, nor as the piece of wall that somebody hid until now.
static bool stands_out(const Group *group)
{
	return group->farther > 2 * group->nearer && group->farther * 3 > group->level;
}

// Whether a group nobody has pointed out yet is a person on their feet: as tall, as wide and with as much skin to be
// seen, not as square as furniture, and standing before what is around it.
static bool like_a_person(const Outline *outline, const Group *group)
{
	// Where the floor is only supposed, no height above it is known, and their legs may be out of the picture. Where it is, the
	// back of a chair is lower than anybody's head.
	const bool known = outline->floor != FLOOR_SUPPOSED;
	const float tall = known ? group->most.y : group->most.y - group->least.y;
	const float wide = group->most.x - group->least.x;
	return tall > (known ? 1.10f : 0.95f) && tall < 2.35f && wide > 0.2f && wide < 2.2f &&
		group->area > 0.18f && group->area < AREA_MOST && group->area < FILLS_MOST * wide * (group->most.y - group->least.y) &&
		group->most.z - group->least.z < 1.5f && -middle_of(group).z > 0.9f && stands_out(group) &&
		(!known || group->least.y < 0.75f || (group->least.y < 1.15f && dark_below(outline, group)));
}

// Whether two groups are what is seen of somebody above and below the arms that they hold before them, with a controller in
// their hands, say: the one hangs in the air where the other ends.
static bool halves(const Group *upper, const Group *lower)
{
	if (upper->area < 0.08f || lower->area < 0.08f || upper->area + lower->area > AREA_MOST)
		return false;
	const Vec over = middle_of(upper);
	const Vec under = middle_of(lower);
	return fabsf(over.x - under.x) < 0.20f && fabsf(over.z - under.z) < 0.45f && upper->least.y > lower->least.y + 0.35f &&
		upper->least.y > lower->most.y - 0.35f && upper->least.y < lower->most.y + 0.25f && upper->most.y > lower->most.y + 0.15f;
}

// A group with its other half, if it has one.
static Group whole_of(const Group *groups, uint32_t count, uint32_t one)
{
	Group whole = groups[one];
	for (uint32_t i = 1; i <= count; i++) {
		const Group *const other = &groups[i];
		if (i == one || !(halves(other, &groups[one]) || halves(&groups[one], other)))
			continue;
		whole.count += other->count;
		whole.before += other->before;
		whole.ahead += other->ahead;
		whole.farther += other->farther;
		whole.nearer += other->nearer;
		whole.level += other->level;
		whole.area += other->area;
		whole.sum = vec_add(whole.sum, other->sum);
		whole.least = vec(fminf(whole.least.x, other->least.x), fminf(whole.least.y, other->least.y),
			fminf(whole.least.z, other->least.z));
		whole.most = vec(fmaxf(whole.most.x, other->most.x), fmaxf(whole.most.y, other->most.y), fmaxf(whole.most.z, other->most.z));
	}
	return whole;
}

// How likely it is that somebody nobody has pointed out is the player, by their skin and their middle: the larger, as far as
// anybody is as large, the nearer and the more in the middle.
static float likely_at(float area, Vec middle)
{
	return fminf(area, AREA_USUAL) / ((1.0f + fabsf(middle.x)) * fmaxf(middle.z * middle.z, 1.0f));
}

static float likely(const Group *group)
{
	return likely_at(group->area, middle_of(group));
}

// Whether somebody else is there who is much more likely to be the player than whoever was in the last picture, or there at
// all while those only seem to stand there.
static bool outdone(const Outline *outline, const Group *groups, uint32_t count, uint32_t player)
{
	// Of whoever is on the mat or bends down little shows, but they are as likely as on their feet. A child or a dog never was.
	const float own = likely_at(outline->upright ? AREA_USUAL : outline->area, outline->middle);
	for (uint32_t i = 1; i <= count; i++) {
		if (i == player || groups[i].area <= 0.08f || groups[i].before * 4 >= groups[i].count)
			continue;
		const Group whole = whole_of(groups, count, i);
		if (whole.ahead * 2 > whole.count && like_a_person(outline, &whole) &&
			(!outline->alive || outline->still >= STILL_MOST || likely(&whole) > LIKELIER * own))
			return true;
	}
	return false;
}

// The group that is the player, or 0.
static uint32_t find_player(const Outline *outline, const Group *groups, uint32_t count)
{
	uint32_t best = 0;
	float most = 0.0f;
	const bool known = outline->unseen < UNSEEN_MOST;
	const bool doubted = known && outline->since >= SINCE_LEAST &&
		((!outline->alive && !outline->came) || outline->rival >= RIVAL_MOST);
	for (uint32_t i = 1; i <= count; i++) {
		const Group *const group = &groups[i];
		float worth = 0.0f;
		if (known && group->area > 0.03f && group->area < AREA_MOST) {
			// Whoever was there before, by where they were: as much of them as can be, and little else. Somebody right before them
			// is another.
			const Vec from = vec_sub(middle_of(group), outline->middle);
			const float off = vec_length(from);
			const uint32_t either = group->count > outline->count ? group->count : outline->count;
			if (group->before * 4 > group->count || (off < 0.7f && fabsf(from.z) < 0.5f))
				worth = (float)group->before / (float)(either + 1) + 0.3f * fminf(group->area, outline->area) / (0.3f + off);
			// Rather they than the table they have pushed aside.
			if (group->before * 4 > group->count && like_a_person(outline, group))
				worth += 0.5f;
		}
		if (group->area > 0.08f && (!known || (doubted && group->before * 4 < group->count))) {
			const Group whole = whole_of(groups, count, i);
			const bool person = like_a_person(outline, &whole);
			if (known) {
				// Somebody has come in, and what was taken for the player only stands there.
				worth = person && whole.ahead * 2 > whole.count ? 3.0f + likely(&whole) : worth;
			} else if (person) {
				worth = 1.0f + likely(&whole);
			} else if (outline->pictures > 45 && whole.area > 0.2f && whole.area < AREA_MOST && middle_of(&whole).y > LIES_LEAST &&
				stands_out(&whole)) {
				// In a known room whatever has come into it is somebody, in any posture, though less surely.
				worth = likely(&whole);
			}
		}
		if (worth > most) {
			most = worth;
			best = i;
		}
	}
	return best;
}

// Whether the sensor has been moved by so little that only this shows it: the floor has come before the room as it was, all of
// it at once, and hangs together with the player's feet. Nobody grows so large from one picture to the next.
static bool floor_came_nearer(const Outline *outline, const Group *groups, uint32_t count)
{
	if (outline->unseen >= UNSEEN_MOST || outline->area <= 0.5f * outline->usual)
		return false;
	for (uint32_t i = 1; i <= count; i++) {
		const Group *const group = &groups[i];
		if (group->before * 2 > outline->count && group->ahead * 2 > group->count &&
			(group->area >= AREA_MOST || group->before * 4 <= group->count))
			return true;
	}
	return false;
}

// How far a point is from the skin of the player's limbs as they were in the last picture, metres.
static float off_limbs(const Outline *outline, Vec at)
{
	float least = 1e9f;
	for (uint32_t i = 0; i < outline->limbs; i++) {
		const OutlineLimb *const limb = &outline->limb[i];
		const Vec along = vec_sub(limb->to, limb->from);
		const Vec from = vec_sub(at, limb->from);
		const float t = vec_dot(from, along) / (vec_dot(along, along) + 1e-6f);
		const Vec out = vec_along(from, along, -(t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t));
		least = fminf(least, vec_length(out) - limb->thick);
	}
	return least;
}

// Parts the player from whoever or whatever has come to touch them: what is farther from where their limbs were than a limb
// moves from one picture to the next goes into a group of its own. Returns how many groups there are now.
static uint32_t part_from_others(Outline *outline, Group *groups, uint32_t count, uint32_t player)
{
	const Group *const whole = &groups[player];
	const bool larger = whole->area > 1.3f * outline->usual + 0.10f;
	const bool newer = whole->before * 10 < whole->count * 7;
	if (!outline->limbs || (!larger && !newer) || count + 1 >= GROUPS_MAX)
		return count;
	float left;
	float right;
	float unused;
	depth_place(0.0f, 0.0f, 1.0f, &left, &unused, &unused);
	depth_place(1.0f, 0.0f, 1.0f, &right, &unused, &unused);
	Group theirs = { .least = { 1e9f, 1e9f, 1e9f }, .most = { -1e9f, -1e9f, -1e9f } };
	Group other = theirs;
	for (uint32_t place = 0; place < OUTLINE_PLACES; place++) {
		if (outline->group[place] != player)
			continue;
		const bool far = off_limbs(outline, vec(outline->x[place], outline->y[place], outline->z[place])) > LIMB_MOVES;
		take_in(far ? &other : &theirs, outline, place, left - right);
		outline->queue[place] = far;
	}
	// All of it is somewhere else: then it is they who have moved, or never were where they were thought to be.
	if (!other.count || !theirs.count)
		return count;
	for (uint32_t place = 0; place < OUTLINE_PLACES; place++) {
		if (outline->group[place] == player && outline->queue[place])
			outline->group[place] = (uint16_t)(count + 1);
	}
	other.farther = whole->farther;
	theirs.farther = whole->farther;
	theirs.nearer = whole->nearer;
	other.level = whole->level;
	theirs.level = whole->level;
	groups[player] = theirs;
	groups[count + 1] = other;
	return count + 1;
}

// Which share of the player's limbs, as they were in the last picture, something hides that is much nearer than they are and
// isn't theirs.
static float hidden_share(const Outline *outline)
{
	uint32_t all = 0;
	uint32_t hidden = 0;
	for (uint32_t i = 0; i < outline->limbs; i++) {
		const OutlineLimb *const limb = &outline->limb[i];
		for (uint32_t k = 0; k < 4; k++) {
			float column;
			float row;
			float far;
			if (!outline_seen_at(outline, vec_mix(limb->from, limb->to, (float)k / 3.0f), &column, &row, &far))
				continue;
			const uint32_t place = (uint32_t)(row + 0.5f) * DEPTH_COLUMNS + (uint32_t)(column + 0.5f);
			const float there = (float)outline->mm[place] / 1000.0f;
			all++;
			hidden += there > 0.0f && !outline->player[place] && there < far - limb->thick - 0.30f;
		}
	}
	return all ? (float)hidden / (float)all : 0.0f;
}

// Whether another group is a part of the player that what hangs between them doesn't show: a hand held out before the
// chest, a foot beyond a shadow. What was the player's a picture ago stays so, however large: an arm held across the hips
// parts the legs from the rest. But whoever is whole from the head down has nothing else as large beside them: that is the
// chair they have put down, or somebody else. What stands on the floor before them, and wasn't theirs, is a stool.
static bool belongs(const Outline *outline, const Group *part, const Group *whole, bool new)
{
	if (halves(part, whole) || halves(whole, part))
		return true;
	const bool beside = part->area > 0.08f && like_a_person(outline, whole);
	const bool theirs = !new && part->before * 2 > part->count && !(beside && part->area > 0.18f);
	if (!theirs && !new && outline->limbs && off_limbs(outline, middle_of(part)) > LIMB_MOVES)
		return false;
	const bool stands = part->least.y < 0.10f && !theirs;
	const float near = theirs ? 0.35f : 0.10f;
	const float usual = !new && outline->count > 0 ? outline->usual : 0.0f;
	// Somebody who drops into a plank falls apart into pieces of like size, which needn't touch: where they were a picture ago
	// tells as much as the largest piece does.
	const bool joined = !new && outline->count > 0 && !beside;
	const Vec least = vec(joined ? fminf(whole->least.x, outline->least.x) : whole->least.x,
		joined ? fminf(whole->least.y, outline->least.y) : whole->least.y, whole->least.z);
	const Vec most = vec(joined ? fmaxf(whole->most.x, outline->most.x) : whole->most.x,
		joined ? fmaxf(whole->most.y, outline->most.y) : whole->most.y, whole->most.z);
	return (theirs || part->area < 0.5f * fmaxf(whole->area, usual)) && part->most.x > least.x - near &&
		part->least.x < most.x + near && part->most.y > least.y - near && part->least.y < most.y + near &&
		part->least.z > least.z - (theirs ? 0.85f : 0.25f) && part->most.z < most.z + (stands ? 0.35f : 0.85f);
}

// The height that no more than one in two hundred of the player's places are above, or below, metres.
static float height_past(const uint32_t talls[TALLS], uint32_t count, bool above)
{
	uint32_t past = 0;
	uint32_t i = 0;
	while (i < TALLS && past * 200 <= count)
		past += talls[above ? TALLS - 1 - i++ : i++];
	return ((float)(above ? TALLS - i : i - 1) + 0.5f - TALLS_BELOW) / 100.0f;
}

// The place in a column that is the player's own, going by the lowest that was taken for theirs, `below` rows down: at its edge a table is
// now a little nearer and now what is behind it, and a hand may lie there.
static uint32_t own_place(const Outline *outline, uint32_t column, uint32_t below)
{
	enum { EDGE = 3 };
	static const float BEFORE = 0.30f;
	uint32_t own = (below - 1) * DEPTH_COLUMNS + column;
	for (uint32_t i = 0; i < EDGE && own >= DEPTH_COLUMNS && outline->z[own] > outline->middle.z + BEFORE; i++)
		own -= DEPTH_COLUMNS;
	return own;
}

// What begins right below the player, by what is lowest of them in each column: whether most of it is nearer than they are, as furniture is
// that hides their legs, or far behind them, so that they don't end there either; and whether it is the floor, if they stand on that.
// What says nothing is neither.
static void look_below(const Outline *outline, const uint8_t lowest[DEPTH_COLUMNS], bool *hides, bool *floor)
{
	enum { NEARER = 150 };
	// Hands that hang down end higher than this above what is lowest, metres.
	static const float LOWEST = 0.12f;
	uint32_t all = 0;
	uint32_t before = 0;
	uint32_t under = 0;
	for (uint32_t column = outline->first; column <= outline->last; column++) {
		const uint32_t below = lowest[column];
		if (!below || outline->y[(below - 1) * DEPTH_COLUMNS + column] > outline->low + LOWEST)
			continue;
		all++;
		uint32_t row = below;
		while (row < DEPTH_ROWS && row < below + SHADOW_MOST && !outline->mm[row * DEPTH_COLUMNS + column])
			row++;
		const uint32_t place = row * DEPTH_COLUMNS + column;
		if (row >= DEPTH_ROWS || !outline->mm[place])
			continue;
		// The way there comes down to where they stand so far off.
		const float there = (float)outline->mm[place];
		const float drop = outline->high - outline->y[place];
		const float stands = drop > 0.01f ? there * (outline->high - outline->low) / drop : 1e9f;
		const float theirs = (float)outline->mm[own_place(outline, column, below)];
		const bool other = there + NEARER < fminf(stands, theirs) || there > theirs + NEARER;
		before += other;
		under += !other && fabsf(stands - there) <= NEARER;
	}
	*hides = before * 5 > all * 3;
	*floor = under * 5 > all * 3;
}

static void mark_player(Outline *outline, const Group *groups, uint32_t count, uint32_t player, bool new)
{
	bool is[GROUPS_MAX] = { false };
	for (uint32_t i = 1; i <= count; i++)
		is[i] = i == player || belongs(outline, &groups[i], &groups[player], new);
	uint32_t talls[TALLS] = { 0 };
	uint8_t lowest[DEPTH_COLUMNS] = { 0 };
	Vec sum = vec(0.0f, 0.0f, 0.0f);
	outline->least = vec(1e9f, 1e9f, 1e9f);
	outline->most = vec(-1e9f, -1e9f, -1e9f);
	outline->count = 0;
	outline->top_cut = false;
	outline->low_cut = false;
	outline->first = DEPTH_COLUMNS;
	outline->last = 0;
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
		const float tall = at.y * 100.0f + TALLS_BELOW;
		talls[tall <= 0.0f ? 0 : tall >= TALLS - 1 ? TALLS - 1 : (uint32_t)tall]++;
		outline->top_cut = outline->top_cut || place < 2 * DEPTH_COLUMNS;
		outline->low_cut = outline->low_cut || place >= (DEPTH_ROWS - 2) * DEPTH_COLUMNS;
		const uint32_t column = place % DEPTH_COLUMNS;
		outline->first = column < outline->first ? column : outline->first;
		outline->last = column > outline->last ? column : outline->last;
		lowest[column] = (uint8_t)(place / DEPTH_COLUMNS + 1);
	}
	outline->area = 0.0f;
	for (uint32_t i = 1; i <= count; i++)
		outline->area += is[i] ? groups[i].area : 0.0f;
	outline->middle = vec_scale(sum, 1.0f / (float)(outline->count ? outline->count : 1));
	outline->top = height_past(talls, outline->count, true);
	outline->low = height_past(talls, outline->count, false);
	bool hides;
	look_below(outline, lowest, &hides, &outline->stands);
	outline->legs_hidden_for = new ? 0 : outline->legs_hidden_for;
	if (hides)
		outline->legs_hidden_for += outline->legs_hidden_for < LEGS_HIDDEN_MOST;
	else if (outline->legs_hidden_for)
		outline->legs_hidden_for--;
}

// Marks the places of those who look like a person and aren't the player, and of whatever has come to stand before a room that
// is known: none of it is the room, wherever that isn't known yet. But only what is both is somebody: else it may be a tree that
// has stood there from the first picture on.
static void mark_others(Outline *outline, const Group *groups, uint32_t count)
{
	uint16_t is[GROUPS_MAX] = { 0 };
	bool any = false;
	for (uint32_t i = 1; i <= count; i++) {
		if (groups[i].area <= 0.08f)
			continue;
		const Group whole = whole_of(groups, count, i);
		const bool person = like_a_person(outline, &whole);
		const bool came = person ? whole.ahead * 2 > whole.count : groups[i].ahead * 2 > groups[i].count;
		is[i] = person && came ? OUTLINE_SOMEBODY : person || came ? OUTLINE_THING : 0;
		any = any || is[i];
	}
	for (uint32_t place = 0; any && place < OUTLINE_PLACES; place++) {
		const uint32_t group = outline->group[place];
		if (group && group <= count && is[group] && !outline->player[place])
			outline->group[place] = is[group];
	}
}

// Whether the player was at a place's distance here, or hardly beside it, when they were last seen to move: at the edge of
// whatever stands before something else the sensor says now the one and now the other.
static bool was_here(const Outline *outline, uint32_t place)
{
	enum { BESIDE = 2 };
	const uint32_t mm = outline->mm[place];
	const int32_t column = (int32_t)(place % DEPTH_COLUMNS);
	const int32_t row = (int32_t)(place / DEPTH_COLUMNS);
	for (int32_t y = row - BESIDE; y <= row + BESIDE; y++) {
		for (int32_t x = column - BESIDE; x <= column + BESIDE; x++) {
			if (x >= 0 && y >= 0 && x < DEPTH_COLUMNS && y < DEPTH_ROWS && same(mm, outline->next[(uint32_t)(y * DEPTH_COLUMNS + x)]))
				return true;
		}
	}
	return false;
}

// Whether the player has moved since that was last seen: a quarter of them is where something else was, or nothing. Even
// whoever stands still sways, all of them together, now this way and now that, and no armchair does.
static void watch_still(Outline *outline, bool new)
{
	// Once the room has been forgotten, so has where they were when they moved last; and that is no longer where a sensor that is
	// turned sees them.
	const bool first = outline->pictures == 0 || outline->turns;
	uint32_t moved = 0;
	int32_t nearer = 0;
	uint32_t stayed = 0;
	for (uint32_t place = 0; place < OUTLINE_PLACES; place++) {
		if (!outline->player[place])
			continue;
		if (same(outline->mm[place], outline->next[place])) {
			nearer += (int32_t)outline->next[place] - (int32_t)outline->mm[place];
			stayed++;
		} else {
			moved += !was_here(outline, place);
		}
	}
	const bool moves = !first && moved * 4 > outline->count;
	outline->since = new ? 0 : outline->since + 1;
	const float nearer_now = (float)nearer / (float)(stayed ? stayed : 1);
	outline->sways = new || moves || first ? 0.0f : outline->sways + 0.2f * (nearer_now - outline->sways);
	outline->alive = !new && (outline->alive || moves || fabsf(outline->sways) > SWAYS_LEAST);
	const bool sways = fabsf(outline->sways - outline->swayed) > SWAYS_LEAST;
	outline->swayed = new || moves || sways ? outline->sways : outline->swayed;
	outline->still = new || moves || sways ? 0 : outline->still + 1;
	for (uint32_t place = 0; (new || moves || first) && place < OUTLINE_PLACES; place++) {
		if (outline->player[place]) {
			outline->next[place] = outline->mm[place];
			outline->stood[place] = 0;
		}
	}
}

// What was taken for the player and never moved is the room's.
static void give_back(Outline *outline)
{
	for (uint32_t place = 0; place < OUTLINE_PLACES; place++) {
		if (outline->player[place]) {
			outline->room[place] = outline->mm[place];
			outline->stood[place] = 0;
		}
	}
	memset(outline->player, 0, sizeof outline->player);
	outline->count = 0;
	outline->seen = false;
	outline->unseen = UNSEEN_MOST;
}

static void raise(Outline *outline, float by)
{
	outline->high += by;
	for (uint32_t place = 0; place < OUTLINE_PLACES; place++)
		outline->y[place] += by;
	outline->middle.y += by;
	outline->least.y += by;
	outline->most.y += by;
	outline->top += by;
	outline->low += by;
}

// Where the floor can't be seen it is where the player's feet are; and what was taken for it was a table if they are below it.
// Of somebody whose feet can't be seen either, the head says about where it is.
static void stand_on_floor(Outline *outline)
{
	const float seen = outline->top - outline->low;
	// What is lowest of somebody behind a table isn't their feet, however much of them there is with their hands up.
	const bool hidden = outline->legs_hidden_for > 0;
	// Whoever is seen whole, and to stand on something above the floor, stands on that: the sensor was put lower down.
	const bool floats = outline->floor == FLOOR_KEPT && !outline->low_cut && !outline->top_cut && seen > WHOLE_LEAST &&
		outline->low > UNDER_LEAST && !hidden && outline->stands;
	outline->under = outline->low < -UNDER_LEAST || floats ? outline->under + 1 : 0;
	if (outline->floor >= FLOOR_KEPT) {
		if (outline->under < UNDER_MOST)
			return;
		outline_carried(outline);
		outline->floor = FLOOR_SUPPOSED;
	}
	const bool known = outline->floor == FLOOR_BY_FEET;
	if (!outline->low_cut && !hidden && (known || seen > 1.1f)) {
		// Down to them at once, and up only slowly, as whoever jumps isn't standing on it.
		raise(outline, !known || outline->low < 0.0f ? -outline->low : -0.02f * outline->low);
		outline->floor = FLOOR_BY_FEET;
	} else if (known) {
		raise(outline, outline->low < 0.0f ? -outline->low : 0.0f);
	} else if (!outline->top_cut && seen > 0.8f) {
		// Whoever bends down for a while isn't any shorter.
		const float by = TOP_SUPPOSED - outline->top;
		const bool new = outline->floor != FLOOR_BY_HEAD;
		raise(outline, new || by < 0.0f ? by : 0.003f * by);
		outline->floor = FLOOR_BY_HEAD;
	}
}

// Whether a room of which nothing was known shows itself at a place, and not somebody who passes before it: it is the floor,
// or farther off than the player.
static bool shows_room(const Outline *outline, uint32_t place)
{
	const float far = -outline->z[place];
	return far > (outline->seen ? 0.2f - outline->least.z : SILENT_FROM) ||
		(outline->floor != FLOOR_SUPPOSED && outline->y[place] < FLOOR_THICK);
}

static void learn_place(Outline *outline, uint32_t place)
{
	const uint32_t mm = outline->mm[place];
	const uint32_t room = outline->room[place];
	if (!mm) {
		// Above or below the player it may be they who say nothing, by what they wear.
		const uint32_t column = place % DEPTH_COLUMNS;
		const bool theirs = outline->seen && column + 2 >= outline->first && column <= outline->last + 2;
		if (room != OUTLINE_SILENT && !theirs && ++outline->silent[place] >= (room ? WAIT_SILENCED : WAIT_SILENT)) {
			outline->room[place] = OUTLINE_SILENT;
			outline->next[place] = 0;
			outline->stood[place] = 0;
			outline->silent[place] = 0;
		}
		return;
	}
	outline->silent[place] = 0;
	if (room && room != OUTLINE_SILENT && same(mm, room)) {
		outline->room[place] = (uint16_t)((room * 15 + mm + 8) / 16);
		outline->stood[place] = 0;
		return;
	}
	if (!outline->next[place] || !same(mm, outline->next[place])) {
		outline->next[place] = (uint16_t)mm;
		outline->stood[place] = 0;
		return;
	}
	const bool farther = room == OUTLINE_SILENT ? shows_room(outline, place) : mm > room;
	const bool others = outline->group[place] == OUTLINE_SOMEBODY || outline->group[place] == OUTLINE_THING;
	const uint32_t wait = !room && !others ? WAIT_FIRST : room && farther ? WAIT_FARTHER : WAIT_NEARER;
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
	// The last place's steps are kept in hand: the console's processor is slow to read what it has only just written.
	uint32_t last = BESIDE;
	for (uint32_t place = 0; place < OUTLINE_PLACES; place++) {
		uint32_t steps = outline->player[place] ? 0 : BESIDE;
		if (steps && place % DEPTH_COLUMNS && last + 1u < steps)
			steps = last + 1u;
		if (steps && place >= DEPTH_COLUMNS && beside[place - DEPTH_COLUMNS] + 1u < steps)
			steps = beside[place - DEPTH_COLUMNS] + 1u;
		beside[place] = (uint8_t)steps;
		last = steps;
	}
	last = BESIDE;
	for (uint32_t place = OUTLINE_PLACES; place-- > 0;) {
		uint32_t steps = beside[place];
		if (steps && place % DEPTH_COLUMNS != DEPTH_COLUMNS - 1 && last + 1u < steps)
			steps = last + 1u;
		if (steps && place + DEPTH_COLUMNS < OUTLINE_PLACES && beside[place + DEPTH_COLUMNS] + 1u < steps)
			steps = beside[place + DEPTH_COLUMNS] + 1u;
		beside[place] = (uint8_t)steps;
		last = steps;
		if (steps == BESIDE)
			learn_place(outline, place);
	}
}

bool outline_take(Outline *outline, const uint16_t mm[OUTLINE_PLACES], Vec up)
{
	uint32_t said = 0;
	for (uint32_t place = 0; place < OUTLINE_PLACES; place++) {
		const uint32_t before = outline->mm[place];
		const uint32_t now = mm[place];
		said += now != 0;
		if (now > before + FARTHER_MOST || (now && now + NEARER_MOST < before))
			outline->player[place] = 0;
	}
	outline->dark = said < SAID_LEAST;
	if (outline->dark) {
		outline->seen = false;
		outline->unseen++;
		outline->hidden = 0.0f;
		return false;
	}
	memcpy(outline->mm, mm, sizeof outline->mm);
	if (outline->floor != FLOOR_SEEN)
		set_up(outline, up);
	place_all(outline);
	if (outline->floor != FLOOR_SEEN && (outline->pictures < FLOOR_FIRST || outline->pictures % FLOOR_EVERY == 0) &&
		find_floor(outline)) {
		outline->floor = FLOOR_SEEN;
		place_all(outline);
	}
	static Group groups[GROUPS_MAX];
	uint32_t count = find_groups(outline, groups);
	const uint32_t player = find_player(outline, groups, count);
	if (!player && floor_came_nearer(outline, groups, count)) {
		// The next picture finds the floor and the player again.
		outline_carried(outline);
		outline_forget_room(outline);
		return outline->seen;
	}
	outline->seen = player != 0;
	if (player && outdone(outline, groups, count, player))
		outline->rival++;
	else if (outline->rival)
		outline->rival--;
	if (player) {
		const bool here = vec_length(vec_sub(middle_of(&groups[player]), outline->middle)) < 0.7f;
		if (outline->unseen < UNSEEN_MOST && (here || groups[player].before * 4 > groups[player].count))
			count = part_from_others(outline, groups, count, player);
		const bool new = outline->unseen >= UNSEEN_MOST || groups[player].before * 4 < groups[player].count;
		mark_player(outline, groups, count, player, new);
		outline->usual = new ? outline->area : outline->usual + 0.1f * (outline->area - outline->usual);
		const Group whole = whole_of(groups, count, player);
		const bool person = like_a_person(outline, &whole);
		outline->came = new ? person && whole.ahead * 2 > whole.count : outline->came;
		outline->upright = (!new && outline->upright) || person;
		outline->rival = new ? 0 : outline->rival;
		watch_still(outline, new);
	} else {
		memset(outline->player, 0, sizeof outline->player);
		outline->count = 0;
	}
	mark_others(outline, groups, count);
	outline->hidden = hidden_share(outline);
	outline->hidden_for = outline->hidden > HIDDEN_MUCH ? outline->hidden_for + 1 : 0;
	if (outline->hidden_for > HIDDEN_MOST)
		outline->hidden = 0.0f;
	outline->unseen = player ? 0 : outline->unseen + (outline->hidden <= HIDDEN_MUCH);
	if (player && !outline->alive && outline->since >= WAIT_NEARER)
		give_back(outline);
	if (outline->hidden <= HIDDEN_SOME) {
		if (outline->seen)
			stand_on_floor(outline);
		learn_room(outline);
	}
	if (outline->floor == FLOOR_SEEN && outline->stood_for >= STOOD_LEAST)
		outline->stood_at = outline->high;
	outline->stood_for += outline->stood_for < STOOD_LEAST;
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
