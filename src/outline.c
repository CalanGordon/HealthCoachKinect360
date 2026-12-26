#include "outline.h"

#include <math.h>
#include <string.h>

#include "four.h"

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

static inline void place_four(Outline *outline, uint32_t place, Four mm, const OutlineColumns *columns, uint32_t column,
	const Four row[3], Four high)
{
	four_store(mm * (row[0] + four_load(&columns->x[column])), &outline->x[place]);
	four_store(mm * (row[1] + four_load(&columns->y[column])) + high, &outline->y[place]);
	four_store(mm * (row[2] + four_load(&columns->z[column])), &outline->z[place]);
}

static void place_all(Outline *outline)
{
	OutlineColumns columns;
	outline_columns(outline, &columns);
	const Four high = four_all(outline->high);
	for (uint32_t row = 0; row < DEPTH_ROWS; row++) {
		const Vec way = outline_row(outline, row);
		const Four ways[3] = { four_all(way.x), four_all(way.y), four_all(way.z) };
		for (uint32_t column = 0; column < DEPTH_COLUMNS; column += 8) {
			const uint32_t place = row * DEPTH_COLUMNS + column;
			const Eight mm = eight_load(&outline->mm[place]);
			place_four(outline, place, four_from_whole(eight_first(mm)), &columns, column, ways, high);
			place_four(outline, place + 4, four_from_whole(eight_last(mm)), &columns, column + 4, ways, high);
		}
	}
}

// Counts how often each number comes in a list. Neighbours are often the same: those are counted before they are added, as the
// console's processor is slow to read what it has only just written.
static void count_alike(const uint32_t *list, uint32_t count, uint32_t *counts)
{
	uint32_t alike = 1;
	for (uint32_t i = 1; i < count; i++) {
		if (list[i] != list[i - 1]) {
			counts[list[i - 1]] += alike;
			alike = 0;
		}
		alike++;
	}
	counts[list[count - 1]] += alike;
}

// What the points of a plane add up to: x, y and z, their products, and how many there are.
enum { SUM_X, SUM_Y, SUM_Z, SUM_XX, SUM_XZ, SUM_ZZ, SUM_XY, SUM_ZY, SUM_ONES, SUMS };

// Solves for the plane y = a + b x + c z through the sums of its points, or false if they don't lie widely enough.
static bool solve_plane(const double sums[SUMS], double plane[3])
{
	const double n = sums[SUM_ONES];
	const double x = sums[SUM_X] / n;
	const double y = sums[SUM_Y] / n;
	const double z = sums[SUM_Z] / n;
	const double xx = sums[SUM_XX] / n - x * x;
	const double xz = sums[SUM_XZ] / n - x * z;
	const double zz = sums[SUM_ZZ] / n - z * z;
	const double xy = sums[SUM_XY] / n - x * y;
	const double zy = sums[SUM_ZY] / n - z * y;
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

// Which of eight places say something that isn't the player's, `player` being theirs of outline->player; or that is, with `theirs`.
static inline Eight others_at(const Outline *outline, uint32_t place, Eight player, Eight theirs)
{
	const Eight none = eight_all(0);
	return eight_more(eight_load(&outline->mm[place]), none) & (eight_same(player, none) | theirs);
}

// What is taken for the player isn't the floor, unless it only seems to be higher than it was.
static inline Eight theirs_too(const Outline *outline)
{
	return eight_all(outline->floor == FLOOR_KEPT ? UINT16_MAX : 0);
}

// Which of `HEIGHTS` steps up from BELOW four places are in, from the lens; or HEIGHTS for those that aren't asked for, or in none.
static inline FourBits step_of(const Outline *outline, uint32_t place, FourBits which, Four from)
{
	const Four all = four_all(HEIGHTS);
	const Four step = (four_load(&outline->y[place]) - from) * four_all(1.0f / HEIGHT_STEP);
	const FourBits in = which & ~four_more(four_all(0.0f), step) & four_more(all, step);
	return four_whole(four_pick(in, step, all));
}

// The middle of the lowest of these steps in which much of the picture lies that may be the floor, metres from the lens; or 0.
static double find_level(const Outline *outline)
{
	uint32_t heights[HEIGHTS + 1] = { 0 };
	const Eight theirs = theirs_too(outline);
	Eight counts = eight_all(0);
	const Four from = four_all(outline->high + BELOW);
	for (uint32_t row = 0; row < DEPTH_ROWS; row++) {
		_Alignas(16) uint32_t steps[DEPTH_COLUMNS];
		for (uint32_t column = 0; column < DEPTH_COLUMNS; column += 16) {
			const uint32_t place = row * DEPTH_COLUMNS + column;
			const Sixteen player = sixteen_load(&outline->player[place]);
			const Eight first = others_at(outline, place, sixteen_first(player), theirs);
			const Eight last = others_at(outline, place + 8, sixteen_last(player), theirs);
			counts -= first;
			counts -= last;
			four_store_bits(step_of(outline, place, eight_first_which(first), from), &steps[column]);
			four_store_bits(step_of(outline, place + 4, eight_last_which(first), from), &steps[column + 4]);
			four_store_bits(step_of(outline, place + 8, eight_first_which(last), from), &steps[column + 8]);
			four_store_bits(step_of(outline, place + 12, eight_last_which(last), from), &steps[column + 12]);
		}
		count_alike(steps, DEPTH_COLUMNS, heights);
	}
	const uint32_t said = eight_total(counts);
	uint32_t below = 0;
	for (uint32_t i = 1; i + 1 < HEIGHTS; i++) {
		const uint32_t here = heights[i - 1] + heights[i] + heights[i + 1];
		if (here >= 80 && here * 100 >= said && below * 4 < here && heights[i] >= heights[i + 1])
			return BELOW + ((double)i + 0.5) * HEIGHT_STEP;
		below += heights[i - 1];
	}
	return 0.0;
}

// A plane, how far off it a point may be and the lens's height, for four places at once; and their sums, as solve_plane's.
typedef struct {
	Four a, b, c, thick, high;
} WidePlane;

typedef struct {
	Four x, y, z, xx, xz, zz, xy, zy, ones;
} WideSums;

static inline void add_near(WideSums *sums, const WidePlane *plane, const Outline *outline, uint32_t place, FourBits which)
{
	const Four x = four_load(&outline->x[place]);
	const Four y = four_load(&outline->y[place]) - plane->high;
	const Four z = four_load(&outline->z[place]);
	const Four off = four_size(y - plane->a - plane->b * x - plane->c * z);
	const FourBits near = which & ~four_more(off, plane->thick);
	const Four its_x = four_only(x, near);
	const Four its_y = four_only(y, near);
	const Four its_z = four_only(z, near);
	sums->x += its_x;
	sums->y += its_y;
	sums->z += its_z;
	sums->xx += its_x * x;
	sums->xz += its_x * z;
	sums->zz += its_z * z;
	sums->xy += its_x * y;
	sums->zy += its_z * y;
	sums->ones += four_only(four_all(1.0f), near);
}

// Adds up the places near a plane that may be the floor's.
static void add_all_near(const Outline *outline, const double plane[3], float thick, double sums[SUMS])
{
	const WidePlane wide = { four_all((float)plane[0]), four_all((float)plane[1]), four_all((float)plane[2]), four_all(thick),
		four_all(outline->high) };
	const Four zero = four_all(0.0f);
	const Eight theirs = theirs_too(outline);
	memset(sums, 0, sizeof *sums * SUMS);
	for (uint32_t row = 0; row < DEPTH_ROWS; row++) {
		WideSums its = { zero, zero, zero, zero, zero, zero, zero, zero, zero };
		for (uint32_t column = 0; column < DEPTH_COLUMNS; column += 16) {
			const uint32_t place = row * DEPTH_COLUMNS + column;
			const Sixteen player = sixteen_load(&outline->player[place]);
			const Eight first = others_at(outline, place, sixteen_first(player), theirs);
			const Eight last = others_at(outline, place + 8, sixteen_last(player), theirs);
			add_near(&its, &wide, outline, place, eight_first_which(first));
			add_near(&its, &wide, outline, place + 4, eight_last_which(first));
			add_near(&its, &wide, outline, place + 8, eight_first_which(last));
			add_near(&its, &wide, outline, place + 12, eight_last_which(last));
		}
		// Only a row's are few enough for numbers as small as these to add them up well.
		_Alignas(16) float row_sums[12];
		four_store(four_sums(its.x, its.y, its.z, its.xx), &row_sums[SUM_X]);
		four_store(four_sums(its.xz, its.zz, its.xy, its.zy), &row_sums[SUM_XZ]);
		four_store(four_sums(its.ones, zero, zero, zero), &row_sums[SUM_ONES]);
		for (uint32_t i = 0; i < SUMS; i++)
			sums[i] += row_sums[i];
	}
}

// The lowest height at which much of the picture lies, then the plane through it, which also puts right what the
// accelerometer is off by. Heights are from the lens here.
static bool find_floor(Outline *outline)
{
	double plane[3] = { find_level(outline), 0.0, 0.0 };
	if (plane[0] == 0.0)
		return false;
	for (uint32_t round = 0; round < 3; round++) {
		double sums[SUMS];
		add_all_near(outline, plane, round == 0 ? 0.08f : 0.04f, sums);
		if (sums[SUM_ONES] < 60.0 || !solve_plane(sums, plane))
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

// How far apart two readings of one thing may be: some three of the sensor's own steps, which grow with the distance, by 9.2
// millionths of its square. Millimetres, for four places at once.
static const float SLACK_LEAST = 12.0f;
static const float SLACK_GROWS = 39514.0f / 4294967296.0f;

static inline Four slack(Four mm)
{
	return four_all(SLACK_LEAST) + mm * mm * four_all(SLACK_GROWS);
}

static inline FourBits past_slack(FourBits apart, FourBits larger)
{
	return four_more(four_from_whole(apart), slack(four_from_whole(larger)));
}

// Whether eight places show the same thing in one picture and in another.
static inline Eight same(Eight a, Eight b)
{
	const Eight larger = eight_most(a, b);
	const Eight apart = larger - eight_least(a, b);
	return ~eight_of(past_slack(eight_first(apart), eight_first(larger)), past_slack(eight_last(apart), eight_last(larger)));
}

// Neighbours belong together that are no farther apart than this.
static uint32_t link(uint32_t mm)
{
	return 70 + mm * 6 / 1000;
}

// Whether four places may be somebody: before the room, or, where that isn't known, above the floor. What is farther off than the
// room was says that this was none, but somebody, or a door: while there is a player, it may be theirs. There is `nobody`, or
// the floor isn't known and it may be `anywhere`: all bits or none.
static inline FourBits may_be(FourBits mm, FourBits room, Four y, Four z, FourBits nobody, FourBits anywhere)
{
	const Four none = four_all(0.0f);
	const Four here = four_from_whole(mm);
	const Four there = four_from_whole(room);
	const FourBits seen = four_more(here, none) & ~four_more(four_all(-FARTHEST), z) & ~four_more(y, four_all(2.6f));
	const FourBits known = four_more(there, none) & four_more(four_all(OUTLINE_SILENT), there);
	const FourBits before = four_more(there - here, slack(there));
	const FourBits beyond = four_more(here - there, slack(here)) & ~nobody;
	return seen & four_pick_bits(known & ~beyond, before, anywhere | four_more(y, four_all(FLOOR_THICK)));
}

static inline Eight may_be_eight(const Outline *outline, uint32_t place, FourBits nobody, FourBits anywhere)
{
	const Eight mm = eight_load(&outline->mm[place]);
	const Eight room = eight_load(&outline->room[place]);
	const float *const y = &outline->y[place];
	const float *const z = &outline->z[place];
	return eight_of(may_be(eight_first(mm), eight_first(room), four_load(y), four_load(z), nobody, anywhere),
		may_be(eight_last(mm), eight_last(room), four_load(y + 4), four_load(z + 4), nobody, anywhere));
}

// What is known of a place before its group is looked for: whether it may be somebody, and whether the picture ends there.
enum { POSSIBLE = 1, RIM = 2 };

static void look_at_all(const Outline *outline, uint8_t looks[OUTLINE_PLACES])
{
	const FourBits nobody = four_whether(outline->unseen >= UNSEEN_MOST);
	const FourBits anywhere = four_whether(outline->floor == FLOOR_SUPPOSED);
	const Sixteen possible = sixteen_all(POSSIBLE);
	for (uint32_t place = 0; place < OUTLINE_PLACES; place += 16) {
		const Sixteen may = sixteen_of(may_be_eight(outline, place, nobody, anywhere),
			may_be_eight(outline, place + 8, nobody, anywhere));
		sixteen_store(may & possible, &looks[place]);
	}
	for (uint32_t column = 0; column < DEPTH_COLUMNS; column++) {
		looks[column] |= RIM;
		looks[OUTLINE_PLACES - 1 - column] |= RIM;
	}
	for (uint32_t row = 0; row < DEPTH_ROWS; row++) {
		looks[row * DEPTH_COLUMNS] |= RIM;
		looks[row * DEPTH_COLUMNS + DEPTH_COLUMNS - 1] |= RIM;
	}
}

// What the places of a group are together. `across` is how wide a place is for every millimetre that it is off, metres.
static void take_in(Group *group, const Outline *outline, const uint16_t *places, uint32_t count, float across)
{
	Vec sum = vec(0.0f, 0.0f, 0.0f);
	Vec least = vec(1e9f, 1e9f, 1e9f);
	Vec most = vec(-1e9f, -1e9f, -1e9f);
	uint32_t before = 0;
	uint32_t ahead = 0;
	uint64_t squares = 0;
	for (uint32_t i = 0; i < count; i++) {
		const uint32_t place = places[i];
		const uint32_t mm = outline->mm[place];
		const Vec at = vec(outline->x[place], outline->y[place], outline->z[place]);
		before += outline->player[place];
		ahead += outline->room[place] != 0;
		squares += mm * mm;
		sum = vec_add(sum, at);
		least = vec(fminf(least.x, at.x), fminf(least.y, at.y), fminf(least.z, at.z));
		most = vec(fmaxf(most.x, at.x), fmaxf(most.y, at.y), fmaxf(most.z, at.z));
	}
	group->count = count;
	group->before = before;
	group->ahead = ahead;
	group->area = (float)squares * across * across;
	group->sum = sum;
	group->least = least;
	group->most = most;
}

// How wide a place of the picture is for every millimetre that it is off, metres.
static float place_width(void)
{
	float left;
	float right;
	float unused;
	depth_place(0.0f, 0.0f, 1.0f, &left, &unused, &unused);
	depth_place(1.0f, 0.0f, 1.0f, &right, &unused, &unused);
	return left - right;
}

// The ways to a place's neighbours: columns and rows, and places.
typedef struct {
	int32_t column, row, places;
} Step;

static const Step beside[4] = { { 1, 0, 1 }, { -1, 0, -1 }, { 0, 1, DEPTH_COLUMNS }, { 0, -1, -DEPTH_COLUMNS } };

// Whether the picture ends before so many steps from a place.
static bool ends_before(uint32_t place, const Step *step, uint32_t many)
{
	const int32_t column = (int32_t)(place % DEPTH_COLUMNS) + step->column * (int32_t)many;
	const int32_t row = (int32_t)(place / DEPTH_COLUMNS) + step->row * (int32_t)many;
	return column < 0 || row < 0 || column >= DEPTH_COLUMNS || row >= DEPTH_ROWS;
}

// How far off the first place is that says something, from one on that says nothing, going on by a step; or 0 if the next ones say
// nothing either. The shadow beside a hand or a chair is only a few places wide, and tells nothing of what lies behind.
static uint32_t across_silence(const Outline *outline, uint32_t place, const Step *step)
{
	for (uint32_t i = 1; i <= SHADOW_MOST; i++) {
		if (ends_before(place, step, i))
			return 0;
		const uint32_t mm = outline->mm[(int32_t)place + step->places * (int32_t)i];
		if (mm)
			return mm;
	}
	return 0;
}

// The groups of places that hang together, from 1; returns how many there are.
static uint32_t find_groups(Outline *outline, Group groups[GROUPS_MAX])
{
	static _Alignas(16) uint8_t looks[OUTLINE_PLACES];
	look_at_all(outline, looks);
	const float across = place_width();
	uint32_t count = 1;
	memset(outline->group, 0, sizeof outline->group);
	for (uint32_t first = 0; first < OUTLINE_PLACES && count < GROUPS_MAX; first++) {
		if (!(looks[first] & POSSIBLE) || outline->group[first])
			continue;
		uint32_t farther = 0;
		uint32_t nearer = 0;
		uint32_t level = 0;
		uint32_t head = 0;
		uint32_t tail = 0;
		outline->queue[tail++] = (uint16_t)first;
		outline->group[first] = (uint16_t)count;
		while (head < tail) {
			const uint32_t place = outline->queue[head++];
			const bool rim = looks[place] & RIM;
			const uint32_t mm = outline->mm[place];
			const uint32_t linked = link(mm);
			for (uint32_t i = 0; i < 4; i++) {
				if (rim && ends_before(place, &beside[i], 1))
					continue;
				const uint32_t other = place + (uint32_t)beside[i].places;
				const uint32_t group = outline->group[other];
				if (group == count)
					continue;
				const uint32_t here = outline->mm[other];
				const uint32_t there = here ? here : across_silence(outline, other, &beside[i]);
				if (!there || there > mm + linked) {
					farther++;
				} else if (there + linked < mm) {
					nearer++;
				} else if (!here) {
					// A hole in it.
					continue;
				} else if (!group && looks[other] & POSSIBLE) {
					outline->group[other] = (uint16_t)count;
					outline->queue[tail++] = (uint16_t)other;
				} else {
					level++;
				}
			}
		}
		if (tail >= GROUP_LEAST) {
			Group *const group = &groups[count++];
			*group = (Group){ .farther = farther, .nearer = nearer, .level = level };
			take_in(group, outline, outline->queue, tail, across);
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

// A limb for four places at once: `over` is `along` over the square of its length, and `reach` the square of how far from its
// axis a place can be that it has moved to.
typedef struct {
	Four x, y, z;
	Four along_x, along_y, along_z;
	Four over_x, over_y, over_z;
	Four reach;
} WideLimb;

static void widen(const OutlineLimb *limb, WideLimb *wide)
{
	const Vec along = vec_sub(limb->to, limb->from);
	const Vec over = vec_scale(along, 1.0f / (vec_dot(along, along) + 1e-6f));
	const float reach = limb->thick + LIMB_MOVES;
	*wide = (WideLimb){ four_all(limb->from.x), four_all(limb->from.y), four_all(limb->from.z),
		four_all(along.x), four_all(along.y), four_all(along.z), four_all(over.x), four_all(over.y), four_all(over.z),
		four_all(reach * reach) };
}

// Which of four places a limb can't have come to since the last picture.
static inline FourBits out_of_reach(const WideLimb *limb, const Outline *outline, uint32_t place)
{
	const Four x = four_load(&outline->x[place]) - limb->x;
	const Four y = four_load(&outline->y[place]) - limb->y;
	const Four z = four_load(&outline->z[place]) - limb->z;
	const Four along = x * limb->over_x + y * limb->over_y + z * limb->over_z;
	const Four t = four_least(four_most(along, four_all(0.0f)), four_all(1.0f));
	const Four out_x = x - limb->along_x * t;
	const Four out_y = y - limb->along_y * t;
	const Four out_z = z - limb->along_z * t;
	return four_more(out_x * out_x + out_y * out_y + out_z * out_z, limb->reach);
}

// Marks the places of a group that are farther from where the player's limbs were than those move from one picture to the next.
static void find_far(const Outline *outline, uint32_t group, uint8_t far[OUTLINE_PLACES])
{
	WideLimb limbs[OUTLINE_LIMBS];
	for (uint32_t i = 0; i < outline->limbs; i++)
		widen(&outline->limb[i], &limbs[i]);
	const Eight its = eight_all((uint16_t)group);
	for (uint32_t place = 0; place < OUTLINE_PLACES; place += 16) {
		const Eight first = eight_same(eight_load(&outline->group[place]), its);
		const Eight last = eight_same(eight_load(&outline->group[place + 8]), its);
		Sixteen out = sixteen_of(first, last);
		if (sixteen_any(out)) {
			FourBits a = four_whether(true), b = a, c = a, d = a;
			for (uint32_t i = 0; i < outline->limbs; i++) {
				a &= out_of_reach(&limbs[i], outline, place);
				b &= out_of_reach(&limbs[i], outline, place + 4);
				c &= out_of_reach(&limbs[i], outline, place + 8);
				d &= out_of_reach(&limbs[i], outline, place + 12);
			}
			out &= sixteen_of(eight_of(a, b), eight_of(c, d));
		}
		sixteen_store(out, &far[place]);
	}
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
	static _Alignas(16) uint8_t far[OUTLINE_PLACES];
	find_far(outline, player, far);
	// Theirs from the front of the list on, and the others' from its back.
	uint16_t *const places = outline->queue;
	uint32_t near = 0;
	uint32_t others = OUTLINE_PLACES;
	for (uint32_t place = 0; place < OUTLINE_PLACES; place++) {
		if (outline->group[place] == player)
			places[far[place] ? --others : near++] = (uint16_t)place;
	}
	// All of it is somewhere else: then it is they who have moved, or never were where they were thought to be.
	if (!near || others == OUTLINE_PLACES)
		return count;
	Group theirs = { .farther = whole->farther, .nearer = whole->nearer, .level = whole->level };
	Group other = { .farther = whole->farther, .level = whole->level };
	take_in(&theirs, outline, places, near, place_width());
	take_in(&other, outline, &places[others], OUTLINE_PLACES - others, place_width());
	for (uint32_t i = others; i < OUTLINE_PLACES; i++)
		outline->group[places[i]] = (uint16_t)(count + 1);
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

// The row below the lowest place of each column that is the player's, or 0; and the first and the last of the columns that they are in.
static void find_columns(Outline *outline, uint8_t lowest[DEPTH_COLUMNS])
{
	const Sixteen none = sixteen_all(0);
	for (uint32_t column = 0; column < DEPTH_COLUMNS; column += 16) {
		Sixteen below = none;
		for (uint32_t row = 0; row < DEPTH_ROWS; row++) {
			const Sixteen theirs = sixteen_more(sixteen_load(&outline->player[row * DEPTH_COLUMNS + column]), none);
			below = sixteen_pick(theirs, sixteen_all((uint8_t)(row + 1)), below);
		}
		sixteen_store(below, &lowest[column]);
	}
	outline->first = 0;
	while (outline->first < DEPTH_COLUMNS && !lowest[outline->first])
		outline->first++;
	outline->last = DEPTH_COLUMNS - 1;
	while (outline->last > 0 && !lowest[outline->last])
		outline->last--;
}

// Which of eight places are in one of some groups; `some` has the number of each eight times.
static inline Eight in_any(Eight group, const Eight *some, uint32_t count)
{
	Eight in = eight_all(0);
	for (uint32_t i = 0; i < count; i++)
		in |= eight_same(group, some[i]);
	return in;
}

// What the player's places are together, four sums, least ones and most ones side by side.
typedef struct {
	Four x, y, z;
	Four least_x, least_y, least_z;
	Four most_x, most_y, most_z;
} Span;

// Takes in those of four places that are the player's. Returns which step of the heights each of them is in, TALLS for the others.
static inline FourBits span_four(Span *span, const Outline *outline, uint32_t place, FourBits theirs)
{
	const Four far = four_all(1e9f);
	const Four x = four_load(&outline->x[place]);
	const Four y = four_load(&outline->y[place]);
	const Four z = four_load(&outline->z[place]);
	span->x += four_only(x, theirs);
	span->y += four_only(y, theirs);
	span->z += four_only(z, theirs);
	span->least_x = four_least(span->least_x, four_pick(theirs, x, far));
	span->least_y = four_least(span->least_y, four_pick(theirs, y, far));
	span->least_z = four_least(span->least_z, four_pick(theirs, z, far));
	span->most_x = four_most(span->most_x, four_pick(theirs, x, -far));
	span->most_y = four_most(span->most_y, four_pick(theirs, y, -far));
	span->most_z = four_most(span->most_z, four_pick(theirs, z, -far));
	const Four tall = four_least(four_most(y * four_all(100.0f) + four_all(TALLS_BELOW), four_all(0.0f)), four_all(TALLS - 1));
	return four_whole(four_pick(theirs, tall, four_all(TALLS)));
}

static Vec first_three(Four of)
{
	_Alignas(16) float each[4];
	four_store(of, each);
	return vec(each[0], each[1], each[2]);
}

static void mark_player(Outline *outline, const Group *groups, uint32_t count, uint32_t player, bool new)
{
	Eight theirs[GROUPS_MAX];
	uint32_t many = 0;
	float area = 0.0f;
	for (uint32_t i = 1; i <= count; i++) {
		if (i != player && !belongs(outline, &groups[i], &groups[player], new))
			continue;
		theirs[many++] = eight_all((uint16_t)i);
		area += groups[i].area;
	}
	const Four none = four_all(0.0f);
	const Four far = four_all(1e9f);
	Span span = { none, none, none, far, far, far, -far, -far, -far };
	Eight found = eight_all(0);
	uint32_t talls[TALLS + 1] = { 0 };
	outline->top_cut = false;
	outline->low_cut = false;
	for (uint32_t row = 0; row < DEPTH_ROWS; row++) {
		_Alignas(16) uint32_t steps[DEPTH_COLUMNS];
		uint32_t some = 0;
		for (uint32_t column = 0; column < DEPTH_COLUMNS; column += 16) {
			const uint32_t place = row * DEPTH_COLUMNS + column;
			const Eight first = in_any(eight_load(&outline->group[place]), theirs, many);
			const Eight last = in_any(eight_load(&outline->group[place + 8]), theirs, many);
			const Sixteen all = sixteen_of(first, last);
			sixteen_store(all & sixteen_all(1), &outline->player[place]);
			if (!sixteen_any(all))
				continue;
			found -= first;
			found -= last;
			four_store_bits(span_four(&span, outline, place, eight_first_which(first)), &steps[some]);
			four_store_bits(span_four(&span, outline, place + 4, eight_last_which(first)), &steps[some + 4]);
			four_store_bits(span_four(&span, outline, place + 8, eight_first_which(last)), &steps[some + 8]);
			four_store_bits(span_four(&span, outline, place + 12, eight_last_which(last)), &steps[some + 12]);
			some += 16;
		}
		if (!some)
			continue;
		count_alike(steps, some, talls);
		outline->top_cut = outline->top_cut || row < 2;
		outline->low_cut = outline->low_cut || row >= DEPTH_ROWS - 2;
	}
	outline->count = eight_total(found);
	outline->area = area;
	const Vec sum = first_three(four_sums(span.x, span.y, span.z, none));
	outline->middle = vec_scale(sum, 1.0f / (float)(outline->count ? outline->count : 1));
	outline->least = first_three(four_leasts(span.least_x, span.least_y, span.least_z, none));
	outline->most = first_three(four_mosts(span.most_x, span.most_y, span.most_z, none));
	outline->top = height_past(talls, outline->count, true);
	outline->low = height_past(talls, outline->count, false);
	_Alignas(16) uint8_t lowest[DEPTH_COLUMNS];
	find_columns(outline, lowest);
	bool hides;
	look_below(outline, lowest, &hides, &outline->stands);
	outline->legs_hidden_for = new ? 0 : outline->legs_hidden_for;
	if (hides)
		outline->legs_hidden_for += outline->legs_hidden_for < LEGS_HIDDEN_MOST;
	else if (outline->legs_hidden_for)
		outline->legs_hidden_for--;
}

// Those of eight places that are in one of some groups, and aren't the player's, get another instead.
static inline void regroup(uint16_t *groups, Eight player, const Eight *some, const Eight *instead, uint32_t count)
{
	const Eight none = eight_all(0);
	const Eight group = eight_load(groups);
	Eight now = none;
	for (uint32_t i = 0; i < count; i++)
		now |= eight_same(group, some[i]) & instead[i];
	now &= eight_same(player, none);
	eight_store(eight_pick(eight_more(now, none), now, group), groups);
}

// Marks the places of those who look like a person and aren't the player, and of whatever has come to stand before a room that
// is known: none of it is the room, wherever that isn't known yet. But only what is both is somebody: else it may be a tree that
// has stood there from the first picture on.
static void mark_others(Outline *outline, const Group *groups, uint32_t count)
{
	Eight others[GROUPS_MAX];
	Eight are[GROUPS_MAX];
	uint32_t many = 0;
	for (uint32_t i = 1; i <= count; i++) {
		if (groups[i].area <= 0.08f)
			continue;
		const Group whole = whole_of(groups, count, i);
		const bool person = like_a_person(outline, &whole);
		const bool came = person ? whole.ahead * 2 > whole.count : groups[i].ahead * 2 > groups[i].count;
		if (!person && !came)
			continue;
		others[many] = eight_all((uint16_t)i);
		are[many++] = eight_all(person && came ? OUTLINE_SOMEBODY : OUTLINE_THING);
	}
	for (uint32_t place = 0; many && place < OUTLINE_PLACES; place += 16) {
		const Sixteen player = sixteen_load(&outline->player[place]);
		regroup(&outline->group[place], sixteen_first(player), others, are, many);
		regroup(&outline->group[place + 8], sixteen_last(player), others, are, many);
	}
}

static inline Eight reaches(Eight mm, Eight from, Eight span)
{
	return ~eight_more(mm - from, span);
}

// The largest reading that may be of the same thing as a lesser one: that which is just its own slack larger. By the root of a
// square equation, whose other one is beyond anything that the sensor says.
static inline FourBits farthest_alike(Four mm)
{
	const Four past = mm + four_all(SLACK_LEAST);
	const Four square = four_all(1.0f) - past * four_all(4.0f * SLACK_GROWS);
	return four_whole((past + past) * four_over(four_all(1.0f) + square * four_over_root(square)));
}

// Whether the player was at the distances of eight places here, or hardly beside them, when they were last seen to move: at the
// edge of whatever stands before something else the sensor says now the one and now the other.
static inline Eight were_here(const Outline *outline, uint32_t row, uint32_t column)
{
	enum { BESIDE = 2 };
	const Eight none = eight_all(0);
	const Eight mm = eight_load(&outline->mm[row * DEPTH_COLUMNS + column]);
	const Four first = four_from_whole(eight_first(mm));
	const Four last = four_from_whole(eight_last(mm));
	const Eight from = mm - eight_of(four_whole(slack(first)), four_whole(slack(last)));
	const Eight span = eight_of(farthest_alike(first), farthest_alike(last)) - from;
	Eight were = none;
	for (uint32_t y = row < BESIDE ? 0 : row - BESIDE; y <= row + BESIDE && y < DEPTH_ROWS; y++) {
		const uint16_t *const next = &outline->next[y * DEPTH_COLUMNS + column];
		const Eight before = column > 0 ? eight_load(next - 8) : none;
		const Eight here = eight_load(next);
		const Eight after = column + 8 < DEPTH_COLUMNS ? eight_load(next + 8) : none;
		were |= reaches(here, from, span) | reaches(eight_slid(before, here, 6), from, span) |
			reaches(eight_slid(before, here, 7), from, span) | reaches(eight_slid(here, after, 1), from, span) |
			reaches(eight_slid(here, after, 2), from, span);
	}
	return were;
}

// Of the player's places, those that are as far off as when the player was last seen to move, how far all of these are now and
// were then, and those that are where something else was.
typedef struct {
	Eight stayed, moved;
	FourBits now, then;
} Stays;

static inline void watch_eight(const Outline *outline, uint32_t row, uint32_t column, Eight theirs, Stays *stays)
{
	const Eight mm = eight_load(&outline->mm[row * DEPTH_COLUMNS + column]);
	const Eight next = eight_load(&outline->next[row * DEPTH_COLUMNS + column]);
	const Eight stayed = theirs & same(mm, next);
	stays->stayed -= stayed;
	stays->now += eight_first(mm & stayed) + eight_last(mm & stayed);
	stays->then += eight_first(next & stayed) + eight_last(next & stayed);
	const Eight elsewhere = theirs & ~stayed;
	if (eight_any(elsewhere))
		stays->moved -= elsewhere & ~were_here(outline, row, column);
}

// Whether the player has moved since that was last seen: a quarter of them is where something else was, or nothing. Even
// whoever stands still sways, all of them together, now this way and now that, and no armchair does.
static void watch_still(Outline *outline, bool new)
{
	// Once the room has been forgotten, so has where they were when they moved last; and that is no longer where a sensor that is
	// turned sees them.
	const bool first = outline->pictures == 0 || outline->turns;
	const Eight none = eight_all(0);
	Stays stays = { none, none, eight_first(none), eight_first(none) };
	for (uint32_t row = 0; row < DEPTH_ROWS; row++) {
		for (uint32_t column = 0; column < DEPTH_COLUMNS; column += 16) {
			const Sixteen theirs = sixteen_load(&outline->player[row * DEPTH_COLUMNS + column]);
			if (!sixteen_any(theirs))
				continue;
			watch_eight(outline, row, column, eight_more(sixteen_first(theirs), none), &stays);
			watch_eight(outline, row, column + 8, eight_more(sixteen_last(theirs), none), &stays);
		}
	}
	const uint32_t stayed = eight_total(stays.stayed);
	const float nearer_now = (float)(int32_t)(four_total(stays.then) - four_total(stays.now)) / (float)(stayed ? stayed : 1);
	const bool moves = !first && eight_total(stays.moved) * 4 > outline->count;
	outline->since = new ? 0 : outline->since + 1;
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
	const Four all = four_all(by);
	outline->high += by;
	for (uint32_t place = 0; place < OUTLINE_PLACES; place += 4)
		four_store(four_load(&outline->y[place]) + all, &outline->y[place]);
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

// What is the same for every place while the room is learnt. A room of which nothing was known shows itself at a place, and not
// somebody who passes before it, where that is the floor, or farther off than the player; the floor counts only where it is known
// to be: all bits or none.
typedef struct {
	Four farther;
	FourBits floor;
} Shows;

static inline FourBits shows_room(const Shows *shows, const float *y, const float *z)
{
	return four_more(shows->farther, four_load(z)) | (shows->floor & four_more(four_all(FLOOR_THICK), four_load(y)));
}

// What eight places learn, those of them that are to; `theirs` may be hidden by the player, and `silent` is outline->silent's.
// Each step is taken for all of them and kept where it holds.
static inline void learn_eight(Outline *outline, uint32_t place, const Shows *shows, Eight learnt, Eight theirs, Eight *silent)
{
	const Eight none = eight_all(0);
	const Eight one = eight_all(1);
	const Eight nothing = eight_all(OUTLINE_SILENT);
	const Eight mm = eight_load(&outline->mm[place]);
	const Eight room = eight_load(&outline->room[place]);
	const Eight next = eight_load(&outline->next[place]);
	const Eight stood = eight_load(&outline->stood[place]);
	const Eight group = eight_load(&outline->group[place]);
	const Eight says = learnt & eight_more(mm, none);
	const Eight known = eight_more(room, none);
	const Eight still = eight_same(room, nothing);

	// Nothing is said. Above or below the player it may be they who say nothing, by what they wear.
	const Eight longer = learnt & ~says & ~still & ~theirs;
	const Eight waited = *silent + (longer & one);
	const Eight silenced = longer & ~eight_more(eight_pick(known, eight_all(WAIT_SILENCED), eight_all(WAIT_SILENT)), waited);
	*silent = waited & ~(says | silenced);

	// It is the room as it was, or a little nearer or farther: a sixteenth of that is taken.
	const Eight as_was = says & known & ~still & same(mm, room);
	const Eight smoothed = room + ((mm - room + eight_all(256 * 16 + 8)) >> 4) - eight_all(256);

	// Something else, which was there in the last picture, too, and stays.
	const Eight again = says & ~as_was & eight_more(next, none) & same(mm, next);
	const Eight others = eight_same(group, eight_all(OUTLINE_SOMEBODY)) | eight_same(group, eight_all(OUTLINE_THING));
	const Eight shown = eight_of(shows_room(shows, &outline->y[place], &outline->z[place]),
		shows_room(shows, &outline->y[place + 4], &outline->z[place + 4]));
	const Eight farther = eight_pick(still, shown, eight_more(mm, room));
	const Eight nearer = eight_all(WAIT_NEARER);
	const Eight wait = eight_pick(known, eight_pick(farther, eight_all(WAIT_FARTHER), nearer),
		eight_pick(others, nearer, eight_all(WAIT_FIRST)));
	const Eight longer_stood = stood + one;
	const Eight taken = again & ~eight_more(wait, longer_stood);
	const Eight new = says & ~as_was & ~again;

	const Eight room_now = eight_pick(as_was, smoothed, eight_pick(taken, mm, room)) | silenced;
	eight_store(room_now, &outline->room[place]);
	eight_store(eight_pick(new, mm, next) & ~silenced, &outline->next[place]);
	eight_store(eight_pick(again, longer_stood, stood) & ~(as_was | new | taken | silenced), &outline->stood[place]);
}

// Marks what is marked, and whatever lies right beside, above or below that.
static void grow(const uint8_t from[OUTLINE_PLACES], uint8_t to[OUTLINE_PLACES])
{
	for (uint32_t row = 0; row < DEPTH_ROWS; row++) {
		const uint8_t *const line = &from[row * DEPTH_COLUMNS];
		const uint8_t *const above = row > 0 ? line - DEPTH_COLUMNS : line;
		const uint8_t *const below = row + 1 < DEPTH_ROWS ? line + DEPTH_COLUMNS : line;
		Sixteen before = sixteen_all(0);
		Sixteen here = sixteen_load(line);
		for (uint32_t column = 0; column < DEPTH_COLUMNS; column += 16) {
			const Sixteen after = column + 16 < DEPTH_COLUMNS ? sixteen_load(&line[column + 16]) : sixteen_all(0);
			const Sixteen beside = sixteen_slid(before, here, 15) | sixteen_slid(here, after, 1);
			sixteen_store(here | beside | sixteen_load(&above[column]) | sixteen_load(&below[column]),
				&to[row * DEPTH_COLUMNS + column]);
			before = here;
			here = after;
		}
	}
}

// The room, wherever the player isn't, nor within two steps of them, where the sensor says now this and now that.
static void learn_room(Outline *outline)
{
	const Eight none = eight_all(0);
	// The queue has done its work, and has room for twice as many marks as there are places.
	uint8_t *const beside = (uint8_t *)outline->queue;
	uint8_t *const near = &beside[OUTLINE_PLACES];
	grow(outline->player, beside);
	grow(beside, near);
	_Alignas(16) uint16_t theirs[DEPTH_COLUMNS];
	for (uint32_t column = 0; column < DEPTH_COLUMNS; column++)
		theirs[column] = outline->seen && column + 2 >= outline->first && column <= outline->last + 2 ? UINT16_MAX : 0;
	const Shows shows = { four_all(outline->seen ? outline->least.z - 0.2f : -SILENT_FROM),
		four_whether(outline->floor != FLOOR_SUPPOSED) };
	for (uint32_t row = 0; row < DEPTH_ROWS; row++) {
		for (uint32_t column = 0; column < DEPTH_COLUMNS; column += 16) {
			const uint32_t place = row * DEPTH_COLUMNS + column;
			const Sixteen left_out = sixteen_load(&near[place]);
			const Sixteen silent = sixteen_load(&outline->silent[place]);
			Eight first = sixteen_first(silent);
			Eight last = sixteen_last(silent);
			learn_eight(outline, place, &shows, eight_same(sixteen_first(left_out), none), eight_load(&theirs[column]), &first);
			learn_eight(outline, place + 8, &shows, eight_same(sixteen_last(left_out), none), eight_load(&theirs[column + 8]),
				&last);
			sixteen_store(sixteen_of(first, last), &outline->silent[place]);
		}
	}
}

// Which of eight of the player's places show something else now: it has come before them, or they have gone. Adds up in `said`
// how many say anything.
static inline Eight have_gone(Eight before, Eight now, Eight *said)
{
	const Eight says = eight_more(now, eight_all(0));
	*said -= says;
	return eight_more(now, before + eight_all(FARTHER_MOST)) | (says & eight_more(before, now + eight_all(NEARER_MOST)));
}

bool outline_take(Outline *outline, const uint16_t mm[OUTLINE_PLACES], Vec up)
{
	Eight said = eight_all(0);
	for (uint32_t place = 0; place < OUTLINE_PLACES; place += 16) {
		const Eight first = have_gone(eight_load(&outline->mm[place]), eight_load_loose(&mm[place]), &said);
		const Eight last = have_gone(eight_load(&outline->mm[place + 8]), eight_load_loose(&mm[place + 8]), &said);
		sixteen_store(sixteen_load(&outline->player[place]) & ~sixteen_of(first, last), &outline->player[place]);
	}
	outline->dark = eight_total(said) < SAID_LEAST;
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

void outline_columns(const Outline *outline, OutlineColumns *columns)
{
	for (uint32_t column = 0; column < DEPTH_COLUMNS; column++) {
		float across;
		float unused;
		depth_place((float)column, 0.0f, 1.0f, &across, &unused, &unused);
		columns->x[column] = across * outline->right.x;
		columns->y[column] = across * outline->up.x;
		columns->z[column] = -across * outline->away.x;
	}
}

Vec outline_row(const Outline *outline, uint32_t row)
{
	float unused;
	float upward;
	float ahead;
	depth_place(0.0f, (float)row, 1.0f, &unused, &upward, &ahead);
	return vec(upward * outline->right.y + ahead * outline->right.z, upward * outline->up.y + ahead * outline->up.z,
		-upward * outline->away.y - ahead * outline->away.z);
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
