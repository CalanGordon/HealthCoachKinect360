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
	// Together with how long somebody else who sits there has been at a place.
	THEIRS = 0x8000,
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
	// Whoever sits gives way sooner to somebody who stands there; and if nothing of them has stirred for so many pictures, it is a
	// bear that somebody has put there. Somebody who has only fallen asleep is found again as soon as their head moves.
	RIVAL_SITS = 20,
	SITS_MOST = 3600,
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
	// What has stood there for so many is furniture, and doesn't pass by. No more than so many are counted, and each in which the place
	// says something else takes away some. And of the player at least so many places of their limbs must be where furniture hides nothing,
	// else it is no good look at them either.
	FURNITURE_LEAST = 45,
	FURNITURE_MOST = 75,
	FURNITURE_LOSES = 15,
	OPEN_LEAST = 12,
	// The legs count as hidden once they have been for so many pictures, less those in which they weren't.
	LEGS_HIDDEN_LEAST = 15,
	// Heads are looked for in every so manyth picture. How whoever has been there from the first holds themselves is told once
	// theirs has been seen so often, or, if it can't be told by then, they stand.
	LOOK_EVERY = 4,
	LOOKS_POSTURE = 2,
	LOOKS_MOST = 30,
	// Whoever has only their head and their trunk above a table sits there once they have had in so many looks on end. That is two seconds:
	// whoever squats behind it is up again by then.
	LOOKS_SAT = 14,
	// A head that has been seen so often may be somebody's who sits there, of whom there are more places than this.
	LOOKS_LEAST = 4,
	SITTER_LEAST = 100,
	// What has come to stand before the room may be an arm if it has so many places; and is one if so many of them have it on all sides,
	// which the edges of the room, seen from where somebody has nudged the sensor to, don't.
	STIRS_LEAST = 20,
	ARM_LEAST = 12,
	// Of whoever has been still for so many pictures an arm is looked for again, which isn't a part of what tells that they moved.
	STIRS_SOON = 300,
	// What has come down at once, and shows no sign of life for so many pictures there where somebody sat who has got up, is what they
	// sat on.
	SEAT_STILL = 45,
	// Whoever is seen again before so many pictures are over, where they were, is who they were.
	BACK_MOST = 300,
	// Whoever has been cut off by the picture's upper edge isn't any more once their top has been seen up there in so many pictures.
	OVER_MOST = 15,
	// The floor is under the soles of a figure that has stood upright for so many pictures, if nothing else tells where it is.
	SOLES_LEAST = 15,
	// What `other` says of a place while somebody is being put together who sits there, and which group they are then.
	SITTER = 2,
	SITTER_GROUP = GROUPS_MAX,
};

static const float BELOW = -2.7f;
static const float HEIGHT_STEP = 0.02f;
// The farthest a player may be, metres from the sensor.
static const float FARTHEST = 4.8f;
// Where the room isn't known, what lies lower than this is the floor.
static const float FLOOR_THICK = 0.06f;
// Of somebody who lies flat on it, what is seen is higher than this in the mean; a mat or a blanket isn't.
static const float LIES_LEAST = 0.09f;
// How far the floor may tell the way up to be off: 6 degrees sideways, which nothing else tells (src/player_watch.c), but only 3.5
// forwards or backwards, as the accelerometer is hardly further off than that.
static const float LEAN_MOST = 0.105f;
static const float PITCH_MOST = 0.061f;
// And how flat it is: of all that is within 4 cm of it more than this lies within 12 mm. What stands about under a table isn't.
static const double FLAT_WITHIN = 0.012;
static const double FLAT_LEAST = 0.42;
// The skin of a player that the sensor can see, square metres, at most; what is larger is the room.
static const float AREA_MOST = 1.7f;
// And of somebody of middle size who stands facing it.
static const float AREA_USUAL = 0.6f;
// How much likelier somebody must be than whoever is taken for the player, to take their place.
static const float LIKELIER = 1.5f;
// The top of somebody of whom neither the feet nor the floor they stand on can be seen, metres; and the least of whoever reaches beyond the
// picture's edge there.
static const float TOP_SUPPOSED = 1.72f;
static const float TOP_LEAST = 1.45f;
// Somebody is about as tall as people are if they are no more than so much shorter than supposed, or taller, metres.
static const float SHORTER = 0.30f;
static const float TALLER = 0.20f;
// What is highest of the player has come to rest if it is within so much, metres, of where it was of late; and the share of each picture in that.
static const float REACH_RESTS = 0.015f;
static const float REACH_LATE = 0.2f;
// Nobody's feet are so much higher than the lowest that is seen of the room, metres: it is something that hides them which ends there.
static const float GOES_BELOW = 0.25f;
// How far above the floor's thickness what is lowest of whoever stands on it may seem to be.
static const float LOW_ROUGH = 0.03f;
// The lowest is only known by steps, metres: what is told by it stays as it is for less.
static const float LOWEST_STEP = 0.03f;
// Whoever is so much smaller than the head supposes, by the figure that is followed, is taken to be, metres; and stays so down to the other. What
// is told by the figure then stays as it is for less than the last, as whoever rises onto their toes isn't on another floor.
static const float SMALL_FROM = 0.15f;
static const float SMALL_STAYS = 0.08f;
static const float SOLES_STEP = 0.10f;
// The middle of the face of somebody who sits, between a child on a sofa and a tall man on a chair.
static const float FACE_SITS = 1.00f;
// Whoever has their face lower than this is on the mat, or a cat.
static const float FACE_LEAST = 0.65f;
// So much higher is the head of whoever has got up, and it is at least so far above the lowest that is seen of them.
static const float RISES_LEAST = 0.12f;
static const float STANDS_LEAST = 0.65f;
// Behind a table there is more to be seen than this of whoever stands, and less than that of whoever sits.
static const float STANDS_BEHIND = 0.80f;
static const float SITS_BEHIND = 0.72f;
// A face so near where somebody sat, in the room, is theirs; and what is so near that, along the floor, is what they sat on.
static const float SEAT_FACE = 0.30f;
static const float SEAT_WIDE = 0.60f;
// Nobody's top comes down by so much, metres, against where it was a moment ago, of which each picture takes away a third.
static const float FALLS_LEAST = 0.45f;
// The knees and the shins of whoever sits are nearer than the face by so much, and those of whoever stands aren't by as much.
static const float KNEES_SIT = 0.20f;
static const float KNEES_STAND = 0.12f;
// So much of their height above the floor is hidden of whoever's legs are, up to above the knees; and lower than this, metres, is somebody on
// the mat.
static const float LEGS_SHARE = 0.29f;
static const float UP_LEAST = 0.90f;
// The skin that shows of somebody who sits, square metres, and how far down from their face it is seen, metres, at the least.
static const float SITTER_AREA = 0.05f;
static const float SITTER_TALL = 0.30f;
// Lower than this below their face it can't be told what is their legs and what they sit on, metres.
static const float LAP_BELOW = 0.66f;
// The skin of a hand and a wrist; and of what is within their edges. They are an arm if they are no lower below the face than this, and
// farther from it than a head goes to the sides and up.
static const float STIRS_AREA = 0.008f;
static const float ARM_AREA = 0.005f;
static const float ARM_BELOW = 0.15f;
static const float ARM_ASIDE = 0.18f;
// How far whoever sits there reaches to the sides and up, metres; and one whose head is no farther behind or before theirs, but so far
// beside it, is somebody else beside them.
static const float REACH = 0.90f;
static const float BESIDE_DEEP = 0.60f;
static const float BESIDE_LEAST = 0.35f;
// So far under the floor are the feet of whoever stands on another one, metres.
static const float UNDER_LEAST = 0.12f;
// Of whoever is seen from top to toe this much shows, metres; and of nobody who sits more than this.
static const float WHOLE_LEAST = 1.55f;
static const float STANDING_LEAST = 1.1f;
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
// Whoever is so much higher than their limbs were, metres, has stood up behind it.
static const float RISEN = 0.15f;
// How much of the box around it a person fills at the most: a door or a cupboard fills all of it.
static const float FILLS_MOST = 0.86f;
// What lies in one plane but for the sensor's own steps is a piece of a wall or a door, and nobody: so much off it as a rule, in inverse metres, in
// which those steps are as large near by as far off; and in metres, where they are larger than what is round about somebody.
static const double EVEN_MOST = 0.0022;
static const double EVEN_FAR = 0.026;
// The largest piece of somebody of whom only patches say anything shows more than this, square metres.
static const float PIECE_LEAST = 0.03f;
// And a piece of them that is flat is no larger than this: what is, is the wall beside them.
static const float BOARD_LEAST = 0.15f;
// Whatever comes within so much of the picture's upper edge goes on beyond it, metres.
static const float EDGE_WITHIN = 0.06f;
// Nobody stands so still that they don't sway by this, millimetres, all of them together; the sensor's noise is nothing over so
// many places.
static const float SWAYS_LEAST = 6.0f;

// The sums by which it is known how far places are off one plane: of their columns, their rows and the inverse of how far off they are, metres,
// and of the squares and products of those.
typedef struct {
	double x, y, z, xx, xy, yy, xz, yz, zz;
} Plane;

typedef struct {
	uint32_t count;
	// Of its places, those that were the player's in the last picture; and those where what is behind is known.
	uint32_t before, ahead;
	// Its neighbours that are farther off, or say nothing as far as can be seen, and those that are nearer; and those that it goes
	// on in, though they are known to be the room.
	uint32_t farther, nearer, level;
	// Those that are somebody else's who sits there; and whether it is the player's.
	uint32_t others;
	bool theirs;
	// The first of those that go on in each other beyond places that say nothing, itself for most; 0 of one that has been parted since.
	uint32_t with;
	float area;
	Vec sum, least, most;
	Plane plane;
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

void outline_stands(Outline *outline, float soles)
{
	outline->soles_for = soles > 0.0f ? outline->soles_for + 1 : 0;
	outline->soles += (outline->soles_for > 1 ? 0.1f : 1.0f) * (soles - outline->soles);
}

void outline_carried(Outline *outline)
{
	outline->stood_at = 0.0f;
	outline->stood_for = 0;
	outline->soles_for = 0;
	outline->small = false;
	outline->lowest = 0.0f;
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
	outline->lowest = 0.0f;
	outline->reached = BELOW;
	outline->over_for = 0;
	outline->soles_for = 0;
	outline->small = false;
	outline->pictures = 0;
	// A sensor that is turned makes a tree sway, too.
	outline->on_feet = outline->on_feet || outline->came;
	outline->came = false;
	outline->sank = 0;
	outline->towers = 0;
	outline->seat_known = SEAT_NONE;
	outline->alive = false;
	outline->since = 0;
	outline->still = 0;
	outline->sways = 0.0f;
	outline->swayed = 0.0f;
	outline->rival = 0;
	// Nor are those known who only sit there.
	memset(outline->other, 0, sizeof outline->other);
	outline->others = 0;
	outline->heads.count = 0;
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

// What the points of a plane add up to: x, y and z, their products, how many there are, and how many of them are within FLAT_WITHIN of it.
enum { SUM_X, SUM_Y, SUM_Z, SUM_XX, SUM_XZ, SUM_ZZ, SUM_XY, SUM_ZY, SUM_ONES, SUM_WITHIN, SUMS };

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

// Puts the lens higher above the floor by so much, and all that is seen with it.
static void raise(Outline *outline, float by)
{
	if (by == 0.0f)
		return;
	const Four all = four_all(by);
	outline->high += by;
	for (uint32_t place = 0; place < OUTLINE_PLACES; place += 4)
		four_store(four_load(&outline->y[place]) + all, &outline->y[place]);
	outline->middle.y += by;
	outline->least.y += by;
	outline->most.y += by;
	outline->top += by;
	outline->low += by;
	outline->face.y += by;
	outline->seat.y += by;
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
	Four x, y, z, xx, xz, zz, xy, zy, ones, within;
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
	sums->within += four_only(four_all(1.0f), near & four_more(four_all(FLAT_WITHIN), off));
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
		WideSums its = { zero, zero, zero, zero, zero, zero, zero, zero, zero, zero };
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
		four_store(four_sums(its.ones, its.within, zero, zero), &row_sums[SUM_ONES]);
		for (uint32_t i = 0; i < SUMS; i++)
			sums[i] += row_sums[i];
	}
}

// The lowest height at which much of the picture lies, then the plane through it, which also puts right what the
// accelerometer is off by. Heights are from the lens here. Returns whether those above the floor are others from now on.
static bool find_floor(Outline *outline)
{
	double plane[3] = { find_level(outline), 0.0, 0.0 };
	if (plane[0] == 0.0)
		return false;
	double flat = 0.0;
	bool steep = false;
	// The floor is no higher than that, whatever it is: a table, or a wall down to the picture's edge.
	outline->lowest = (float)-plane[0];
	if (outline->floor == FLOOR_SUPPOSED && !outline->seen)
		raise(outline, fmaxf(outline->lowest - outline->high, 0.0f));
	for (uint32_t round = 0; round < 3; round++) {
		double sums[SUMS];
		add_all_near(outline, plane, round == 0 ? 0.08f : 0.04f, sums);
		if (sums[SUM_ONES] < 60.0 || !solve_plane(sums, plane))
			return false;
		if (fabs(plane[1]) > LEAN_MOST || fabs(plane[2]) > LEAN_MOST)
			return false;
		steep = steep || fabs(plane[2]) > PITCH_MOST;
		flat = sums[SUM_WITHIN] / sums[SUM_ONES];
	}
	// One that is too steep or too uneven is what stands about under a table, unless there is as much of it as of no such thing.
	if ((steep || flat < FLAT_LEAST) && !is_floor(outline, plane))
		return false;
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
	outline->seat.y += high - outline->high;
	outline->high = high;
	outline->floor = FLOOR_SEEN;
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

// The same for one.
static uint32_t slack_at(uint32_t mm)
{
	return (uint32_t)SLACK_LEAST + (uint32_t)((float)(mm * mm) * SLACK_GROWS);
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
	uint32_t others = 0;
	uint64_t squares = 0;
	Plane plane = { .x = 0.0 };
	for (uint32_t i = 0; i < count; i++) {
		const uint32_t place = places[i];
		const uint32_t mm = outline->mm[place];
		const double x = (double)(place % DEPTH_COLUMNS);
		const double y = (double)(place / DEPTH_COLUMNS);
		const double z = (double)(1000.0f / (float)mm);
		plane = (Plane){ plane.x + x, plane.y + y, plane.z + z, plane.xx + x * x, plane.xy + x * y, plane.yy + y * y, plane.xz + x * z,
			plane.yz + y * z, plane.zz + z * z };
		const Vec at = vec(outline->x[place], outline->y[place], outline->z[place]);
		before += outline->player[place];
		ahead += outline->room[place] != 0;
		others += outline->other[place];
		squares += mm * mm;
		sum = vec_add(sum, at);
		least = vec(fminf(least.x, at.x), fminf(least.y, at.y), fminf(least.z, at.z));
		most = vec(fmaxf(most.x, at.x), fmaxf(most.y, at.y), fmaxf(most.z, at.z));
	}
	group->count = count;
	group->before = before;
	group->ahead = ahead;
	group->others = others;
	group->area = (float)squares * across * across;
	group->sum = sum;
	group->least = least;
	group->most = most;
	group->plane = plane;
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

// How far off the first place is that says something, from one on that says nothing, going on by a step, and which it is; or 0 if the next ones
// say nothing either. The shadow beside a hand or a chair is only a few places wide, and tells nothing of what lies behind.
static uint32_t across_silence(const Outline *outline, uint32_t place, const Step *step, uint32_t *beyond)
{
	for (uint32_t i = 1; i <= SHADOW_MOST; i++) {
		if (ends_before(place, step, i))
			return 0;
		*beyond = (uint32_t)((int32_t)place + step->places * (int32_t)i);
		if (outline->mm[*beyond])
			return outline->mm[*beyond];
	}
	return 0;
}

// Whether a place is of the one of two people who sit beside each other, and touch, while a group is of the other: so many of its places so
// far were the player's `before`, and so many the `others`'.
static bool parts_two(const Outline *outline, uint32_t before, uint32_t others, uint32_t place)
{
	return outline->other[place] ? before > others : outline->player[place] && others > before;
}

static uint32_t first_of(const uint32_t with[GROUPS_MAX], uint32_t group)
{
	while (with[group] != group)
		group = with[group];
	return group;
}

// The groups of places that hang together, from 1; returns how many there are.
static uint32_t find_groups(Outline *outline, Group groups[GROUPS_MAX])
{
	static _Alignas(16) uint8_t looks[OUTLINE_PLACES];
	look_at_all(outline, looks);
	const bool parted = outline->others > 0;
	const float across = place_width();
	uint32_t count = 1;
	uint32_t with[GROUPS_MAX] = { 0 };
	memset(outline->group, 0, sizeof outline->group);
	for (uint32_t first = 0; first < OUTLINE_PLACES && count < GROUPS_MAX; first++) {
		if (!(looks[first] & POSSIBLE) || outline->group[first])
			continue;
		uint32_t farther = 0;
		uint32_t nearer = 0;
		uint32_t level = 0;
		uint32_t before = 0;
		uint32_t others = 0;
		uint32_t head = 0;
		uint32_t tail = 0;
		outline->queue[tail++] = (uint16_t)first;
		outline->group[first] = (uint16_t)count;
		with[count] = count;
		while (head < tail) {
			const uint32_t place = outline->queue[head++];
			const bool rim = looks[place] & RIM;
			const uint32_t mm = outline->mm[place];
			const uint32_t linked = link(mm);
			if (parted) {
				before += outline->player[place];
				others += outline->other[place];
			}
			for (uint32_t i = 0; i < 4; i++) {
				if (rim && ends_before(place, &beside[i], 1))
					continue;
				const uint32_t other = place + (uint32_t)beside[i].places;
				const uint32_t group = outline->group[other];
				if (group == count)
					continue;
				const uint32_t here = outline->mm[other];
				uint32_t beyond = other;
				const uint32_t there = here ? here : across_silence(outline, other, &beside[i], &beyond);
				if (!there || there > mm + linked) {
					farther++;
				} else if (there + linked < mm) {
					nearer++;
				} else if (!here) {
					// A hole in it, or what they wear says nothing there.
					const uint32_t next = outline->group[beyond];
					if (next && next < count) {
						const uint32_t one = first_of(with, count);
						const uint32_t two = first_of(with, next);
						with[one > two ? one : two] = one > two ? two : one;
					}
					continue;
				} else if (!group && looks[other] & POSSIBLE && !(parted && parts_two(outline, before, others, other))) {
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
	for (uint32_t i = 1; i < count; i++)
		groups[i].with = first_of(with, i);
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

// Whether all of a group lies in one plane, in which the inverse of how far off it is goes up or down evenly from each column to the next and from
// each row. Behind whoever has stood there from the first the wall isn't known, and once they are gone it shows there in their very shape, among
// whatever says nothing right before the lens as well.
static bool is_flat(const Group *group)
{
	const Plane *const sums = &group->plane;
	const double all = (double)group->count;
	if (group->count < 3)
		return false;
	const double xx = sums->xx - sums->x * sums->x / all;
	const double xy = sums->xy - sums->x * sums->y / all;
	const double yy = sums->yy - sums->y * sums->y / all;
	const double xz = sums->xz - sums->x * sums->z / all;
	const double yz = sums->yz - sums->y * sums->z / all;
	const double zz = sums->zz - sums->z * sums->z / all;
	const double whole = xx * yy - xy * xy;
	if (whole < 1.0)
		return false;
	const double left = zz - (xz * (xz * yy - yz * xy) + yz * (yz * xx - xz * xy)) / whole;
	const double off = sqrt(fmax(left, 0.0) / all);
	const double far = all / sums->z;
	return off < EVEN_MOST && off * far * far < EVEN_FAR;
}

// Whether a group goes on beyond the picture's upper edge, as far as can be told by how high that is where the group is.
static bool goes_beyond(const Outline *outline, const Group *group)
{
	Vec edge;
	depth_place(0.5f * DEPTH_COLUMNS, 1.0f, 1000.0f, &edge.x, &edge.y, &edge.z);
	const float away = -middle_of(group).z;
	return group->most.y > outline->high + away * vec_dot(edge, outline->up) / vec_dot(edge, outline->away) - EDGE_WITHIN;
}

// Whether a group nobody has pointed out yet is a person on their feet: as tall, as wide and with as much skin to be
// seen, not as square as furniture nor as flat, and standing before what is around it.
static bool like_a_person(const Outline *outline, const Group *group)
{
	// Where the floor is only supposed, no height above it is known, and their legs may be out of the picture. Where it is, the
	// back of a chair is lower than anybody's head, if all of it is in the picture. And of whoever stands so near that their head and their
	// shins are out of it no more shows than their skirt and what is above that.
	const bool known = outline->floor != FLOOR_SUPPOSED;
	const bool beyond = goes_beyond(outline, group);
	const float tall = known ? group->most.y : group->most.y - group->least.y;
	const float least = known ? (beyond ? 0.95f : 1.10f) : (beyond ? 0.80f : 0.95f);
	const float wide = group->most.x - group->least.x;
	return tall > least && tall < 2.35f && wide > 0.2f && wide < 2.2f &&
		group->area > 0.18f && group->area < AREA_MOST && group->area < FILLS_MOST * wide * (group->most.y - group->least.y) &&
		group->most.z - group->least.z < 1.5f && -middle_of(group).z > 0.9f && stands_out(group) &&
		(!known || group->least.y < 0.75f || (group->least.y < 1.15f && dark_below(outline, group))) && !is_flat(group);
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

static void join_group(Group *whole, const Group *other)
{
	whole->count += other->count;
	whole->before += other->before;
	whole->ahead += other->ahead;
	whole->others += other->others;
	whole->farther += other->farther;
	whole->nearer += other->nearer;
	whole->level += other->level;
	whole->area += other->area;
	whole->sum = vec_add(whole->sum, other->sum);
	whole->least = vec(fminf(whole->least.x, other->least.x), fminf(whole->least.y, other->least.y), fminf(whole->least.z, other->least.z));
	whole->most = vec(fmaxf(whole->most.x, other->most.x), fmaxf(whole->most.y, other->most.y), fmaxf(whole->most.z, other->most.z));
	const Plane *const a = &whole->plane;
	const Plane *const b = &other->plane;
	whole->plane = (Plane){ a->x + b->x, a->y + b->y, a->z + b->z, a->xx + b->xx, a->xy + b->xy, a->yy + b->yy, a->xz + b->xz, a->yz + b->yz,
		a->zz + b->zz };
}

// A group with its other half, if it has one.
static Group whole_of(const Group *groups, uint32_t count, uint32_t one)
{
	Group whole = groups[one];
	for (uint32_t i = 1; i <= count; i++)
		if (i != one && (halves(&groups[i], &groups[one]) || halves(&groups[one], &groups[i])))
			join_group(&whole, &groups[i]);
	return whole;
}

// Whether a group is no piece of anybody, but of the wall that shows beside them: that is flat, and what is before it is nearer.
static bool is_board(const Group *group)
{
	return group->farther < 2 * group->nearer || (group->area > BOARD_LEAST && is_flat(group));
}

// Whether two groups go on in each other beyond places that say nothing, and the one is a piece of somebody.
static bool piece_of(const Group *one, const Group *other)
{
	return one->with && one->with == other->with && !is_board(one);
}

// A group with its other half; or, if that is no person, all that goes on in it beyond places that say nothing, if this is the largest piece and they
// are one together: black stuff may say nothing in so many patches that no piece of them is.
static Group person_of(const Outline *outline, const Group *groups, uint32_t count, uint32_t one)
{
	const Group whole = whole_of(groups, count, one);
	if (is_board(&groups[one]) || like_a_person(outline, &whole))
		return whole;
	Group pieces = groups[one];
	for (uint32_t i = 1; i <= count; i++) {
		if (i == one || !piece_of(&groups[i], &groups[one]))
			continue;
		if (groups[i].count > groups[one].count)
			return whole;
		join_group(&pieces, &groups[i]);
	}
	return like_a_person(outline, &pieces) ? pieces : whole;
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

// Whether a group is somebody else who sits there, as most of it was in the last picture.
static bool sits_there(const Group *group)
{
	return !group->theirs && group->others * 2 > group->count && group->area > 0.02f && group->area < AREA_MOST;
}

// Whether somebody else is there who is much more likely to be the player than whoever was in the last picture, or there at
// all while those only seem to stand there.
static bool outdone(const Outline *outline, const Group *groups, uint32_t count, uint32_t player)
{
	// Of whoever is on the mat or bends down little shows, but they are as likely as on their feet. A child or a dog never was.
	// And whoever sits is less likely to be the player than anybody on their feet.
	const float area = outline->sits ? 0.5f * outline->area : outline->upright ? AREA_USUAL : outline->area;
	const float own = likely_at(area, outline->middle);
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
		((!outline->alive && !outline->came) || outline->rival >= (outline->sits ? RIVAL_SITS : RIVAL_MOST));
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
		if (group->area > (known ? 0.08f : PIECE_LEAST) && (!known || (doubted && group->before * 4 < group->count))) {
			// Pieces are put together only as long as there is nobody.
			const Group whole = known ? whole_of(groups, count, i) : person_of(outline, groups, count, i);
			const bool person = like_a_person(outline, &whole);
			if (known) {
				// Somebody has come in, and what was taken for the player only stands there.
				worth = person && whole.ahead * 2 > whole.count ? 3.0f + likely(&whole) : worth;
			} else if (person) {
				worth = 1.0f + likely(&whole);
			} else if (outline->pictures > 45 && whole.area > 0.2f && whole.area < AREA_MOST && middle_of(&whole).y > LIES_LEAST &&
				stands_out(&whole) && !is_flat(&whole)) {
				// In a known room whatever has come into it is somebody, in any posture, though less surely.
				worth = likely(&whole);
			}
		}
		// Somebody else who has sat there all the while is the player once nobody else is.
		if (!known && sits_there(group))
			worth = fmaxf(worth, 1.0f + likely(group));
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

// Whether something is where whoever has got up sat.
static bool at_seat(const Outline *outline, Vec at)
{
	return outline->seat_known == SEAT_LEFT && fabsf(at.x - outline->seat.x) < SEAT_WIDE && fabsf(at.z - outline->seat.z) < SEAT_WIDE;
}

// Gives the room what whoever has got up sat on, as soon as it is apart from them. Nothing was known there but them, and so it would
// stay a part of them, and be all of them once they have gone.
static void leave_seat(Outline *outline, Group *groups, uint32_t count)
{
	bool is[GROUPS_MAX] = { false };
	bool any = false;
	// While somebody is there and nobody knows where their limbs are, it may be them.
	for (uint32_t i = 1; i <= count && (outline->limbs || !outline->seen); i++) {
		const Vec middle = middle_of(&groups[i]);
		is[i] = groups[i].ahead * 2 < groups[i].count && at_seat(outline, middle) && off_limbs(outline, middle) > LIMB_MOVES;
		any = any || is[i];
	}
	for (uint32_t place = 0; any && place < OUTLINE_PLACES; place++) {
		const uint32_t group = outline->group[place];
		if (group && group <= count && is[group]) {
			outline->room[place] = outline->mm[place];
			outline->stood[place] = 0;
			outline->player[place] = 0;
			outline->group[place] = 0;
		}
	}
	for (uint32_t i = 1; any && i <= count; i++) {
		if (is[i])
			groups[i] = (Group){ .count = 1 };
	}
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

static bool as_far(uint32_t mm, uint32_t other)
{
	return (mm > other ? mm - other : other - mm) < link(mm);
}

// Whether what a place shows has been there for long, or is the room as it is known.
static bool has_stood(const Outline *outline, uint32_t place)
{
	const uint32_t mm = outline->mm[place];
	return (outline->stays[place] >= FURNITURE_LEAST && as_far(mm, outline->kept[place])) || as_far(mm, outline->room[place]);
}

// Finds which share of the player's limbs, as they were in the last picture, something hides that is much nearer than they are and isn't
// theirs, and returns that. As long as enough of them is left to see, a table that they stand behind doesn't count for `hidden`, nor what
// it hides: only what has come between.
static float find_hidden(Outline *outline)
{
	uint32_t all = 0;
	uint32_t behind = 0;
	uint32_t furniture = 0;
	float top = -1e9f;
	for (uint32_t i = 0; i < outline->limbs; i++) {
		const OutlineLimb *const limb = &outline->limb[i];
		top = fmaxf(top, fmaxf(limb->from.y, limb->to.y) + limb->thick);
		for (uint32_t k = 0; k < 4; k++) {
			float column;
			float row;
			float far;
			if (!outline_seen_at(outline, vec_mix(limb->from, limb->to, (float)k / 3.0f), &column, &row, &far))
				continue;
			const uint32_t place = (uint32_t)(row + 0.5f) * DEPTH_COLUMNS + (uint32_t)(column + 0.5f);
			const float there = (float)outline->mm[place] / 1000.0f;
			all++;
			if (there > 0.0f && !outline->player[place] && there < far - limb->thick - 0.30f) {
				behind++;
				furniture += has_stood(outline, place);
			}
		}
	}
	const float share = all ? (float)behind / (float)all : 0.0f;
	const uint32_t open = all - furniture;
	const bool risen = outline->seen && furniture > 0 && outline->top > top + RISEN;
	outline->hidden = risen ? 0.0f : open >= OPEN_LEAST ? (float)(behind - furniture) / (float)open : share;
	return share;
}

// Whether another group is a part of the player that what hangs between them doesn't show: a hand held out before the
// chest, a foot beyond a shadow. What was the player's a picture ago stays so, however large: an arm held across the hips
// parts the legs from the rest. But whoever is whole from the head down has nothing else as large beside them: that is the
// chair they have put down, or somebody else. What stands on the floor before them, and wasn't theirs, is a stool.
static bool belongs(const Outline *outline, const Group *part, const Group *whole, bool new)
{
	if (sits_there(part))
		return false;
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

// What begins right below the player, by what is lowest of them in each column: whether most of it is `other`, nearer than they are or far
// behind them, so that they don't end there; whether that is `furniture`, which hides their legs, and not somebody who has only come before
// them; and whether it is the floor, if they stand on that. What says nothing is neither.
typedef struct {
	bool other, furniture, floor;
} Below;

static Below look_below(const Outline *outline, const uint8_t lowest[DEPTH_COLUMNS])
{
	// At its edge a thing is now a little nearer and now what is behind it: so many rows below that it is as far off as the room is known
	// to be there.
	enum { NEARER = 150, WITHIN = 2 };
	// Hands that hang down end higher than this above what is lowest, metres.
	static const float LOWEST = 0.12f;
	uint32_t all = 0;
	uint32_t before = 0;
	uint32_t hidden = 0;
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
		if (there + NEARER >= theirs)
			continue;
		const uint32_t within = (row + WITHIN < DEPTH_ROWS ? row + WITHIN : row) * DEPTH_COLUMNS + column;
		const uint32_t mm = outline->mm[within];
		hidden += !mm || !outline->room[within] || mm + slack_at(mm) >= outline->room[within];
	}
	return (Below){ .other = before * 5 > all * 3, .furniture = hidden * 5 > all * 3, .floor = under * 5 > all * 3 };
}

// Whether the player is about as tall as people are if the lowest that is seen of the room is the floor. Then it is, and they don't grow shorter
// however long they sit there.
static bool stood_on_lowest(const Outline *outline)
{
	const float tall = outline->lowest + outline->reached;
	return outline->lowest > 0.0f && tall > TOP_SUPPOSED - SHORTER && tall < TOP_SUPPOSED + TALLER;
}

// Sees how far above the lens the player reaches. Whoever bends down for a while isn't any shorter. Of whoever goes on beyond the picture's edge
// only that is known, until their top has come to rest up there for longer than it does as they come up from a squat: whoever gets up off a sofa
// is seen whole on the way, too.
static void watch_reach(Outline *outline, bool new)
{
	static const float NEAR = 0.05f;
	const float reaches = outline->top - outline->high;
	const bool up = new || reaches > outline->reached - NEAR;
	outline->reached_late += (new ? 1.0f : REACH_LATE) * (reaches - outline->reached_late);
	const bool rests = fabsf(reaches - outline->reached_late) < REACH_RESTS;
	if (new || reaches > outline->reached)
		outline->reached = reaches;
	else if (!outline->top_cut && !outline->coach_low && !stood_on_lowest(outline))
		outline->reached += 0.003f * (reaches - outline->reached);
	if (up && outline->top_cut)
		outline->over_for = OVER_MOST;
	else if (new)
		outline->over_for = 0;
	else if (up && rests && outline->over_for)
		outline->over_for--;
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

// Counts for how many pictures, less those without, the player hasn't ended where they seem to; and furniture has hidden what is below them.
static void watch_below(Outline *outline, bool new)
{
	_Alignas(16) uint8_t lowest[DEPTH_COLUMNS];
	find_columns(outline, lowest);
	const Below below = look_below(outline, lowest);
	outline->stands = below.floor;
	outline->legs_hidden_for = new ? 0 : outline->legs_hidden_for;
	if (below.other)
		outline->legs_hidden_for += outline->legs_hidden_for < LEGS_HIDDEN_MOST;
	else if (outline->legs_hidden_for)
		outline->legs_hidden_for--;
	outline->behind_for = new ? 0 : outline->behind_for;
	if (below.furniture)
		outline->behind_for += outline->behind_for < LEGS_HIDDEN_MOST;
	else if (outline->behind_for)
		outline->behind_for--;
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

// Makes the player of all places that are in one of some groups; `theirs` has the number of each eight times.
static void take_player(Outline *outline, const Eight *theirs, uint32_t many, bool new)
{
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
	const Vec sum = first_three(four_sums(span.x, span.y, span.z, none));
	outline->middle = vec_scale(sum, 1.0f / (float)(outline->count ? outline->count : 1));
	outline->least = first_three(four_leasts(span.least_x, span.least_y, span.least_z, none));
	outline->most = first_three(four_mosts(span.most_x, span.most_y, span.most_z, none));
	outline->top = height_past(talls, outline->count, true);
	outline->low = height_past(talls, outline->count, false);
	watch_reach(outline, new);
	watch_below(outline, new);
}

static void mark_player(Outline *outline, Group *groups, uint32_t count, uint32_t player, bool new)
{
	Eight theirs[GROUPS_MAX];
	uint32_t many = 0;
	outline->area = 0.0f;
	// Of somebody in patches that is all that hangs together with the largest of them, and not the wall that shows in between.
	const bool patches = new && person_of(outline, groups, count, player).count > whole_of(groups, count, player).count;
	for (uint32_t i = 1; i <= count; i++) {
		groups[i].theirs = i == player ||
			(patches ? piece_of(&groups[i], &groups[player]) : belongs(outline, &groups[i], &groups[player], new));
		if (!groups[i].theirs)
			continue;
		theirs[many++] = eight_all((uint16_t)i);
		outline->area += groups[i].area;
	}
	take_player(outline, theirs, many, new);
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

// Marks where whoever else sits there is, who are in some groups. Returns how many places that are.
static uint32_t mark_sitting(Outline *outline, const Eight *some, uint32_t count)
{
	const Eight none = eight_all(0);
	Eight found = none;
	for (uint32_t place = 0; place < OUTLINE_PLACES; place += 16) {
		const Sixteen player = sixteen_load(&outline->player[place]);
		const Eight first = in_any(eight_load(&outline->group[place]), some, count) & eight_same(sixteen_first(player), none);
		const Eight last = in_any(eight_load(&outline->group[place + 8]), some, count) & eight_same(sixteen_last(player), none);
		found -= first;
		found -= last;
		sixteen_store(sixteen_of(first, last) & sixteen_all(1), &outline->other[place]);
	}
	return eight_total(found);
}

// Marks the places of those who look like a person and aren't the player, and of whatever has come to stand before a room that
// is known: none of it is the room, wherever that isn't known yet. But only what is both is somebody: else it may be a tree that
// has stood there from the first picture on.
static void mark_others(Outline *outline, const Group *groups, uint32_t count)
{
	Eight others[GROUPS_MAX];
	Eight are[GROUPS_MAX];
	uint32_t many = 0;
	Eight sitting[GROUPS_MAX];
	uint32_t sit = 0;
	for (uint32_t i = 1; i <= count; i++) {
		// Those who only sit there are both, however little shows of them.
		if (sits_there(&groups[i])) {
			sitting[sit++] = eight_all((uint16_t)i);
			others[many] = eight_all((uint16_t)i);
			are[many++] = eight_all(OUTLINE_SOMEBODY);
			continue;
		}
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
	// Whoever sits there is where they are seen now, or, if they aren't in this one picture, where they were.
	outline->others_unseen = sit ? 0 : outline->others_unseen + 1;
	if (sit || (outline->others && outline->others_unseen > UNSEEN_MOST))
		outline->others = mark_sitting(outline, sitting, sit);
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
	outline->alive = !new && (outline->alive || moves || (!outline->by_head && fabsf(outline->sways) > SWAYS_LEAST));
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

// Sees whether the player's top comes down at once.
static void watch_top(Outline *outline, bool new)
{
	const bool falls = outline->seat_known == SEAT_LEFT && outline->topped - outline->top > FALLS_LEAST;
	outline->fell = !new && (outline->fell || falls) && outline->top < outline->seat.y + RISES_LEAST;
	outline->topped = new ? outline->top : outline->topped + 0.33f * (outline->top - outline->topped);
}

// What was taken for the player and never moved, or doesn't any more, is the room's.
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

// Where the floor is by the head of whoever stands there: as far below it as somebody of middling height is tall, but no higher than the lowest
// that is seen of the room. If their head is out of the picture it may be anywhere above that: then the floor is as low as the lowest, unless they
// would be too short. Returns whether it can be told.
static bool lens_by_head(const Outline *outline, float *high)
{
	*high = outline->over_for ? outline->lowest : fmaxf(TOP_SUPPOSED - outline->reached, outline->lowest);
	if (outline->floor == FLOOR_BY_HEAD && fabsf(*high - outline->high) < LOWEST_STEP)
		*high = outline->high;
	return !outline->over_for || (outline->lowest > 0.0f && outline->lowest + outline->reached > TOP_LEAST);
}

// Where the floor can't be seen it is where the player's feet are; and what was taken for it was a table if they are below it.
// Of somebody whose feet can't be seen either, the head says about where it is, or the figure if it is a small one, or the head can't be seen.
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
	if (outline->sits) {
		// The lap or a table's edge is the lowest that is seen of them, and a hand may be the highest. What may be a bear on a shelf tells
		// nothing.
		if (outline->floor == FLOOR_SUPPOSED && outline->alive) {
			raise(outline, fmaxf(FACE_SITS - outline->face.y, outline->lowest - outline->high));
			outline->floor = FLOOR_BY_HEAD;
		}
		return;
	}
	const bool known = outline->floor == FLOOR_BY_FEET;
	const bool feet = seen > STANDING_LEAST && outline->high - outline->low > outline->lowest - GOES_BELOW;
	float high = 0.0f;
	if (!outline->low_cut && !hidden && (known || feet)) {
		// Down to them at once, and up only slowly, as whoever jumps isn't standing on it. What is lower than the floor is thick isn't taken
		// for theirs: that nothing of them is seen there doesn't say that they stand higher.
		const float hangs = fmaxf(outline->low - FLOOR_THICK - LOW_ROUGH, 0.0f);
		raise(outline, !known || outline->low < 0.0f ? -outline->low : -0.02f * hangs);
		outline->floor = FLOOR_BY_FEET;
	} else if (known) {
		raise(outline, outline->low < 0.0f ? -outline->low : 0.0f);
	} else {
		const bool head = seen > 0.8f && lens_by_head(outline, &high);
		const bool told = outline->soles_for >= SOLES_LEAST;
		const float soles = fmaxf(outline->soles, outline->lowest);
		outline->small = outline->small && outline->floor == FLOOR_BY_HEAD;
		if (head && told)
			outline->small = high - soles > (outline->small ? SMALL_STAYS : SMALL_FROM);
		const bool other = told && (outline->floor == FLOOR_SUPPOSED || fabsf(soles - outline->high) > SOLES_STEP);
		if ((outline->small || !head) && other) {
			// Neither their head nor their feet are in the picture, nor anything of the floor, and what the head told while it was may have been
			// of somebody who sat; or they are far smaller than the head supposes.
			raise(outline, soles - outline->high);
			outline->floor = FLOOR_BY_HEAD;
		} else if (head && !outline->small) {
			raise(outline, high - outline->high);
			outline->floor = FLOOR_BY_HEAD;
		}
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

// What eight places learn, those of them that are to; `theirs` may be hidden by the player, `sits` are of whoever else sits there, and `silent`
// is outline->silent's. Each step is taken for all of them and kept where it holds.
static inline void learn_eight(Outline *outline, uint32_t place, const Shows *shows, Eight learnt, Eight theirs, Eight sits,
	Eight *silent)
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
	// An arm that whoever else sits there waves hangs together with the rest of them in most pictures, but not in all: what was a
	// moment ago theirs isn't the room at once.
	const Eight mark = eight_all(THEIRS);
	const Eight marked = eight_more(stood, mark - one);
	const Eight longer_stood = (stood & ~mark & (sits | ~marked)) + one;
	const Eight taken = again & ~eight_more(wait, longer_stood);
	const Eight new = says & ~as_was & ~again;

	const Eight room_now = eight_pick(as_was, smoothed, eight_pick(taken, mm, room)) | silenced;
	eight_store(room_now, &outline->room[place]);
	eight_store(eight_pick(new, mm, next) & ~silenced, &outline->next[place]);
	eight_store(eight_pick(again, longer_stood | (sits & mark), stood) & ~(as_was | new | taken | silenced), &outline->stood[place]);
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
			const Sixteen sits = sixteen_more(sixteen_load(&outline->other[place]), sixteen_all(0));
			const Sixteen silent = sixteen_load(&outline->silent[place]);
			Eight first = sixteen_first(silent);
			Eight last = sixteen_last(silent);
			learn_eight(outline, place, &shows, eight_same(sixteen_first(left_out), none), eight_load(&theirs[column]),
				sixteen_first_which(sits), &first);
			learn_eight(outline, place + 8, &shows, eight_same(sixteen_last(left_out), none), eight_load(&theirs[column + 8]),
				sixteen_last_which(sits), &last);
			sixteen_store(sixteen_of(first, last), &outline->silent[place]);
		}
	}
}

// Whoever sits ----------------------------------------------------------------------------------------------------------
//
// Somebody who sits behind a table from the first picture on is the room, as a sofa is, and little of them shows, so nothing above
// knows them for a person. But there is a head (src/heads.h), and in the end it moves, or they raise an arm beside it.

static Vec place_at(const Outline *outline, float column, float row, float mm)
{
	Vec lens;
	depth_place(column, row, mm, &lens.x, &lens.y, &lens.z);
	return vec(vec_dot(lens, outline->right), vec_dot(lens, outline->up) + outline->high, -vec_dot(lens, outline->away));
}

static Vec face_at(const Outline *outline, const Head *head)
{
	return place_at(outline, head->column, head->row, head->mm);
}

static uint32_t place_of(const Head *head)
{
	return (uint32_t)(head->row + 0.5f) * DEPTH_COLUMNS + (uint32_t)(head->column + 0.5f);
}

// Where what is seen of somebody between two heights is on average, metres along the way to the sensor; 0 for nothing. Their places are
// those of which `are` says `so`.
static float between(const Outline *outline, const uint8_t *are, uint8_t so, float from, float to)
{
	const Four least = four_all(from);
	const Four most = four_all(to);
	const Four none = four_all(0.0f);
	const Four one = four_all(1.0f);
	Four sum = none;
	Four ones = none;
	for (uint32_t place = 0; place < OUTLINE_PLACES; place += 16) {
		const Sixteen theirs = sixteen_same(sixteen_load(&are[place]), sixteen_all(so));
		if (!sixteen_any(theirs))
			continue;
		const Eight first = sixteen_first_which(theirs);
		const Eight last = sixteen_last_which(theirs);
		const FourBits which[4] = { eight_first_which(first), eight_last_which(first), eight_first_which(last), eight_last_which(last) };
		for (uint32_t i = 0; i < 4; i++) {
			const Four high = four_load(&outline->y[place + 4 * i]);
			const FourBits there = which[i] & four_more(most, high) & four_more(high, least);
			sum += four_only(four_load(&outline->z[place + 4 * i]), there);
			ones += four_only(one, there);
		}
	}
	const Vec all = first_three(four_sums(sum, ones, none, none));
	return all.y > 0.0f ? all.x / all.y : 0.0f;
}

// By how much the lowest third of somebody, of whom `low` is the lowest that is seen, is nearer than their face, metres: the knees and the
// shins of whoever sits.
static float knees_before(const Outline *outline, const uint8_t *are, uint8_t so, float low, Vec face)
{
	const float knees = between(outline, are, so, -1e9f, low + (face.y - low) / 3.0f);
	return knees != 0.0f ? knees - face.z : 0.0f;
}

static void sit_down(Outline *outline, const Head *head)
{
	outline->sits = true;
	outline->on_feet = false;
	outline->sank = 0;
	outline->head = *head;
	outline->face = face_at(outline, head);
	outline->hides = 1.0f;
	outline->seat = outline->face;
	outline->seat_known = outline->alive ? SEAT_TAKEN : SEAT_NONE;
	stand_on_floor(outline);
}

// Follows the head of whoever sits, and sees whether they have got up: it is higher then, and their legs are below it. Or they never
// sat, but stood behind something, and all of their legs are there now.
static void watch_sitter(Outline *outline, const Head *head)
{
	outline->head = *head;
	outline->face = face_at(outline, head);
	const float tall = outline->face.y - outline->low;
	const bool higher = outline->face.y - outline->seat.y >= RISES_LEAST;
	if (!higher)
		outline->seat = vec_mix(outline->seat, outline->face, 0.04f);
	if (tall > (higher ? STANDS_LEAST : FACE_SITS) &&
		knees_before(outline, outline->player, true, outline->low, outline->face) < (higher ? KNEES_SIT : KNEES_STAND)) {
		outline->sits = false;
		outline->on_feet = true;
		outline->seat_known = SEAT_LEFT;
	} else if (outline->alive) {
		outline->seat_known = SEAT_TAKEN;
	}
}

// The face of somebody who sits there, and how far they go on to the left and to the right of it, metres.
typedef struct {
	Vec face;
	float left, right;
} Reach;

// Where one sits beside another, each goes on to half way between their heads: they may touch.
static Reach reach_of(const Outline *outline, const Head *head)
{
	Reach reach = { face_at(outline, head), REACH, REACH };
	for (uint32_t i = 0; i < outline->heads.count; i++) {
		const HeadSeen *const seen = &outline->heads.one[i];
		const Vec from = vec_sub(face_at(outline, &seen->head), reach.face);
		if (seen->seen < LOOKS_LEAST || fabsf(from.x) < BESIDE_LEAST || fabsf(from.z) > BESIDE_DEEP)
			continue;
		float *const side = from.x < 0.0f ? &reach.left : &reach.right;
		*side = fminf(*side, 0.5f * fabsf(from.x));
	}
	return reach;
}

// Whether something is there before what was, as an arm is that is raised.
static bool before_room(const Outline *outline, uint32_t place)
{
	const uint32_t mm = outline->mm[place];
	return mm && outline->room[place] && mm + slack_at(mm) < outline->room[place];
}

// Whether that is so on all sides of a place, too.
static bool within_before(const Outline *outline, uint32_t place)
{
	return place >= DEPTH_COLUMNS && place + DEPTH_COLUMNS < OUTLINE_PLACES && before_room(outline, place) &&
		before_room(outline, place - 1) && before_room(outline, place + 1) && before_room(outline, place - DEPTH_COLUMNS) &&
		before_room(outline, place + DEPTH_COLUMNS);
}

// Whether a place is of whoever sits there, if it hangs together with their face: of their trunk or their lap, or something before
// what was there, which is an arm.
static bool of_sitter(const Outline *outline, uint32_t place, const Reach *reach)
{
	const float across = outline->x[place] - reach->face.x;
	const float above = outline->y[place] - reach->face.y;
	const float nearer = outline->z[place] - reach->face.z;
	if (!outline->mm[place] || nearer < -0.25f || nearer > 0.60f || above < -FACE_SITS || across < -reach->left || across > reach->right)
		return false;
	if (outline->floor != FLOOR_SUPPOSED && outline->y[place] < FLOOR_THICK)
		return false;
	return (fabsf(across) < 0.32f && above < 0.17f) || (above < REACH && before_room(outline, place));
}

// Somebody who sits there: how many places are theirs, which the queue holds; the skin that shows, square metres; the lowest that is
// seen below their face; what there is within the edges of an arm beside their head that hasn't been there all the while; and whether
// they are on their feet instead.
typedef struct {
	uint32_t count;
	float area;
	float low;
	uint32_t arm;
	float arm_area;
	bool on_feet;
} Sitter;

// Finds all that hangs together with a face, from the place in the middle of it on, says SITTER of each place and queues it.
// Returns how many there are.
static uint32_t spread_out(Outline *outline, uint32_t middle, const Reach *reach, bool as_player)
{
	static const int32_t beside[4] = { 1, -1, DEPTH_COLUMNS, -DEPTH_COLUMNS };
	uint32_t from = 0;
	uint32_t to = 0;
	outline->queue[to++] = (uint16_t)middle;
	outline->other[middle] = SITTER;
	while (from < to) {
		const uint32_t place = outline->queue[from++];
		const uint32_t mm = outline->mm[place];
		for (uint32_t i = 0; i < 4; i++) {
			// Beyond the upper edge that is a very large number. The first and the last column would lead to others, and are left out.
			const uint32_t other = place + (uint32_t)beside[i];
			const uint32_t column = other % DEPTH_COLUMNS;
			if (other >= OUTLINE_PLACES || column == 0 || column == DEPTH_COLUMNS - 1 || outline->other[other])
				continue;
			const uint32_t there = outline->mm[other];
			const bool apart = there > mm + link(mm) || mm > there + link(mm);
			if (apart || (!as_player && outline->player[other]) || !of_sitter(outline, other, reach))
				continue;
			outline->other[other] = SITTER;
			outline->queue[to++] = (uint16_t)other;
		}
	}
	return to;
}

// Puts together whoever has their face there.
static Sitter gather_sitter(Outline *outline, uint32_t middle, const Reach *reach, bool as_player)
{
	const uint32_t count = spread_out(outline, middle, reach, as_player);
	const Vec face = reach->face;
	const float across = place_width();
	// Whoever has come before the room, with a chair that they brought, say, has all of it behind them, and no arm is told by that.
	const bool came = before_room(outline, middle);
	Sitter sitter = { .low = face.y };
	for (uint32_t i = 0; i < count; i++)
		sitter.low = fminf(sitter.low, outline->y[outline->queue[i]]);
	// Their legs go straight down as far as can be seen, or to the floor.
	const bool down = face.y - sitter.low > FACE_SITS - 0.05f || (outline->floor != FLOOR_SUPPOSED && sitter.low < 0.30f);
	sitter.on_feet = down && knees_before(outline, outline->other, SITTER, sitter.low, face) < KNEES_STAND;
	for (uint32_t i = 0; i < count; i++) {
		const uint32_t place = outline->queue[i];
		const uint32_t mm = outline->mm[place];
		if (outline->y[place] < face.y - LAP_BELOW) {
			outline->other[place] = 0;
			continue;
		}
		const float side = (float)mm * across;
		sitter.area += side * side;
		outline->queue[sitter.count++] = (uint16_t)place;
		const float above = outline->y[place] - face.y;
		if (!came && above > -ARM_BELOW && (above > ARM_ASIDE || fabsf(outline->x[place] - face.x) > ARM_ASIDE) && within_before(outline, place)) {
			sitter.arm++;
			sitter.arm_area += side * side;
		}
	}
	return sitter;
}

static bool has_arm(const Sitter *sitter)
{
	return sitter->arm >= ARM_LEAST && sitter->arm_area > ARM_AREA;
}

// Whether the player raises an arm beside their head.
static bool shows_arm(Outline *outline, const Head *head)
{
	const uint32_t middle = place_of(head);
	const Reach reach = reach_of(outline, head);
	if (!of_sitter(outline, middle, &reach))
		return false;
	const Sitter sitter = gather_sitter(outline, middle, &reach, true);
	for (uint32_t i = 0; i < sitter.count; i++)
		outline->other[outline->queue[i]] = 0;
	return has_arm(&sitter);
}

// Forgets what was the room where whoever has just been put together was until now and isn't any more, as they have leant aside or
// lowered an arm: around them, as far off as they are, where something farther is to be seen now, or nothing.
static void forget_sitter(Outline *outline, const Head *head)
{
	enum { ASIDE = 450, ABOVE = 700, NEARER = 600, FARTHER = 250 };
	const uint32_t far = (uint32_t)head->mm;
	const int32_t aside = heads_places(ASIDE, far);
	const int32_t above = heads_places(ABOVE, far);
	for (uint32_t place = 0; place < OUTLINE_PLACES; place++) {
		const uint32_t mm = outline->mm[place];
		const uint32_t room = outline->room[place];
		const int32_t off = (int32_t)(place % DEPTH_COLUMNS) - (int32_t)head->column;
		if (off < -aside || off > aside || (int32_t)(place / DEPTH_COLUMNS) + above < (int32_t)head->row)
			continue;
		if (room + NEARER > far && room < far + FARTHER && (!mm || mm > room + slack_at(mm))) {
			outline->room[place] = (uint16_t)mm;
			outline->stood[place] = 0;
		}
	}
}

// Whoever has just been put together is the player from now on. If they were a part of what was taken for the player, the rest of
// that is what they sit on, and the room.
static void put_player(Outline *outline, const Head *head, const Sitter *sitter)
{
	const bool before = outline->player[place_of(head)];
	outline->alive = has_arm(sitter) || (before && outline->alive);
	outline->by_head = !before || outline->by_head;
	if (!before) {
		outline->since = 0;
	} else if (outline->floor == FLOOR_BY_HEAD) {
		// Whatever it was supposed by was somebody on their feet.
		outline->floor = FLOOR_SUPPOSED;
	}
	for (uint32_t place = 0; before && place < OUTLINE_PLACES; place++) {
		if (outline->player[place] && outline->other[place] != SITTER) {
			outline->room[place] = outline->mm[place];
			outline->stood[place] = 0;
		}
	}
	// A group of their own.
	for (uint32_t i = 0; i < sitter->count; i++)
		outline->group[outline->queue[i]] = SITTER_GROUP;
	const Eight theirs = eight_all(SITTER_GROUP);
	take_player(outline, &theirs, 1, !before);
	outline->area = sitter->area;
	outline->usual = sitter->area;
	outline->seen = true;
	outline->unseen = 0;
	outline->still = 0;
	outline->sways = 0.0f;
	outline->swayed = 0.0f;
	outline->came = false;
	outline->upright = false;
	outline->rival = 0;
	outline->hidden = 0.0f;
	outline->hidden_for = 0;
	sit_down(outline, head);
}

// Takes whoever has a head for somebody who sits there, if enough of them shows: for the player, or for somebody else beside them.
// Until now they were a part of the room. If nothing else tells that they are somebody and sit, it is `needed` that they raise an arm,
// or at least that their head `moves`, and that they aren't on their feet: those are found by their shape.
static bool take_sitter(Outline *outline, const Head *head, bool as_player, bool moves, bool needed)
{
	const uint32_t middle = place_of(head);
	const Reach reach = reach_of(outline, head);
	const Vec face = reach.face;
	if (!of_sitter(outline, middle, &reach) || (outline->floor >= FLOOR_KEPT && face.y < FACE_LEAST))
		return false;
	const Sitter sitter = gather_sitter(outline, middle, &reach, as_player);
	const bool enough = sitter.count >= SITTER_LEAST && sitter.area > SITTER_AREA && face.y - sitter.low > SITTER_TALL &&
		(((moves || has_arm(&sitter)) && !sitter.on_feet) || !needed);
	if (enough && as_player)
		put_player(outline, head, &sitter);
	for (uint32_t i = 0; i < sitter.count; i++) {
		const uint32_t place = outline->queue[i];
		const uint32_t mm = outline->mm[place];
		outline->other[place] = enough && !as_player;
		if (!enough)
			continue;
		outline->group[place] = as_player ? 0 : OUTLINE_SOMEBODY;
		outline->next[place] = (uint16_t)mm;
		outline->stood[place] = 0;
		// What is behind an arm that is raised is known; what is behind the rest of them never was.
		if (mm + slack_at(mm) >= outline->room[place])
			outline->room[place] = 0;
	}
	if (enough)
		forget_sitter(outline, head);
	if (enough && !as_player) {
		outline->others += sitter.count;
		outline->others_unseen = 0;
	}
	return enough;
}

// Tells whether the player sits or stands, by a head that is theirs.
static void tell_posture(Outline *outline, const HeadSeen *seen)
{
	if (seen->seen < LOOKS_POSTURE)
		return;
	const Vec face = face_at(outline, &seen->head);
	const float tall = face.y - outline->low;
	const bool known_up = outline->came || outline->on_feet;
	// Without a table they are followed as whoever bends their knees is. And while the coach is down as well it says nothing that they are: they have
	// as long to get up in once the coach has.
	const bool low = outline->legs_hidden && !outline->coach_low && tall < (known_up ? STANDS_LEAST : SITS_BEHIND);
	outline->sank = low ? outline->sank + 1 : 0;
	if (known_up) {
		if (outline->sank >= LOOKS_SAT)
			(void)take_sitter(outline, &seen->head, true, false, false);
		return;
	}
	// Whoever is seen again where somebody sat who never got up still sits there, whoever has passed before them meanwhile.
	const bool again = outline->seat_known == SEAT_TAKEN && vec_length(vec_sub(face, outline->seat)) < SEAT_FACE;
	const bool known = outline->floor != FLOOR_SUPPOSED;
	const bool legs = tall > STANDS_BEHIND || (known && outline->low < 0.30f && tall > STANDS_LEAST);
	const float knees = knees_before(outline, outline->player, true, outline->low, face);
	if (!again && ((known && face.y < FACE_LEAST) || (legs && knees < KNEES_STAND) || seen->seen >= LOOKS_MOST)) {
		outline->on_feet = true;
	} else if (again || outline->sat_there ||
		(!outline->coach_low && (outline->legs_hidden ? outline->sank >= LOOKS_SAT : knees > KNEES_SIT))) {
		outline->alive = outline->alive || again;
		(void)take_sitter(outline, &seen->head, true, false, false);
	}
}

// Whether so much of the player is to be seen as of nobody who sits, and the lowest third of them is no nearer than the uppermost.
static bool stands_tall(const Outline *outline)
{
	const float tall = outline->top - outline->low;
	if (outline->legs_hidden_for > 0 || tall < STANDING_LEAST)
		return false;
	const Vec upper = { .y = outline->top, .z = between(outline, outline->player, true, outline->top - tall / 3.0f, 1e9f) };
	return upper.z != 0.0f && knees_before(outline, outline->player, true, outline->low, upper) < KNEES_STAND;
}

// The same of whoever's face isn't in the picture, as its upper edge cuts them off, say. Else they would be taken to sit as soon as it comes into it, on
// their way down to the mat or along a wall. Whoever sat has got up if they reach beyond that edge now; an arm that they hold up there is
// no farther off than their knees.
static void tell_without_face(Outline *outline)
{
	outline->towers = (outline->top_cut || !outline->sits) && stands_tall(outline) ? outline->towers + 1 : 0;
	if (outline->towers < LOOKS_POSTURE)
		return;
	outline->seat_known = outline->sits ? SEAT_LEFT : outline->seat_known;
	outline->sits = false;
	outline->on_feet = true;
}

// The head that is the player's, or NULL: of more than one that of whoever sits, or the one that moves.
static const HeadSeen *own_head(const Outline *outline)
{
	const HeadSeen *own = NULL;
	float most = -1e9f;
	for (uint32_t i = 0; i < outline->heads.count; i++) {
		const HeadSeen *const seen = &outline->heads.one[i];
		if (seen->missed || !outline->player[place_of(&seen->head)])
			continue;
		const float off = fabsf(seen->head.column - outline->head.column) + fabsf(seen->head.row - outline->head.row);
		const float worth = outline->sits ? -off : (float)seen->moves;
		if (worth > most) {
			most = worth;
			own = seen;
		}
	}
	return own;
}

// Whether a group has come to stand before the room and is neither the player's nor somebody else's who is known.
static bool stirs(const Group *group)
{
	return !group->theirs && !group->others && group->count >= STIRS_LEAST && group->area > STIRS_AREA && group->ahead * 2 > group->count;
}

// Whoever else sits there and moves isn't learnt as the room for as long again.
static void keep_others(Outline *outline)
{
	bool moves = false;
	for (uint32_t i = 0; i < outline->heads.count; i++) {
		const HeadSeen *const seen = &outline->heads.one[i];
		moves = moves || (heads_stirs(seen) && outline->other[place_of(&seen->head)]);
	}
	for (uint32_t place = 0; moves && place < OUTLINE_PLACES; place++) {
		if (outline->other[place])
			outline->stood[place] = 0;
	}
}

// Looks for the heads of people who sit there, as long as the player isn't somebody on their feet who can be seen to be.
static void look_for_heads(Outline *outline, const Group *groups, uint32_t count)
{
	Heads *const heads = &outline->heads;
	const bool shows = !outline->sits && !outline->legs_hidden && (outline->came || outline->on_feet);
	if (outline->turns || (outline->seen && outline->alive && shows)) {
		heads->count = 0;
		outline->sank = 0;
		return;
	}
	if (outline->pictures % LOOK_EVERY)
		return;
	heads_look(heads, outline->mm);
	keep_others(outline);
	const HeadSeen *const own = outline->seen ? own_head(outline) : NULL;
	if (own) {
		const bool arm = (!outline->alive || outline->still >= STIRS_SOON) && shows_arm(outline, &own->head);
		outline->alive = outline->alive || arm;
		if (arm || heads_stirs(own))
			outline->still = 0;
		if (outline->sits)
			watch_sitter(outline, &own->head);
		else
			tell_posture(outline, own);
	} else if (outline->top_cut) {
		// Whoever goes on beyond the upper edge has come up again from the squat in which their face was seen.
		outline->sank = 0;
	}
	if (outline->seen && (!own || outline->top_cut))
		tell_without_face(outline);
	// Nobody else is the player, or only something that never moved. Whoever was a moment ago may still be.
	const bool never = !outline->alive && !outline->came && outline->since >= SINCE_LEAST;
	const bool as_player = outline->seen ? never : outline->unseen >= UNSEEN_MOST;
	if (!as_player && !(outline->seen && outline->alive))
		return;
	bool any = false;
	for (uint32_t i = 1; i <= count; i++)
		any = any || stirs(&groups[i]);
	for (uint32_t i = 0; i < heads->count; i++) {
		const HeadSeen *const seen = &heads->one[i];
		const uint32_t place = place_of(&seen->head);
		const bool known = outline->player[place] || outline->other[place] || outline->group[place] == OUTLINE_SOMEBODY;
		// For somebody else beside the player, or instead of what is taken for them, a head that moves isn't enough.
		const bool moves = heads_stirs(seen) && !outline->seen;
		if (!seen->missed && seen->seen >= LOOKS_LEAST && !known && (moves || any) &&
			take_sitter(outline, &seen->head, as_player, moves, true))
			return;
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

// Holds sixteen places, of which the first and the last eight are so far off now, against what they have shown lately. One that says
// nothing says nothing against it; and one that shows something else for some pictures shows that from then on.
static inline void stay_on(Outline *outline, uint32_t place, Eight first, Eight last)
{
	const Eight none = eight_all(0);
	const Sixteen loses = sixteen_all(FURNITURE_LOSES);
	const Eight kept_first = eight_load(&outline->kept[place]);
	const Eight kept_last = eight_load(&outline->kept[place + 8]);
	const Sixteen stays = sixteen_load(&outline->stays[place]);
	const Sixteen says = sixteen_of(eight_more(first, none), eight_more(last, none));
	const Sixteen as_kept = sixteen_of(same(kept_first, first), same(kept_last, last));
	const Sixteen more = stays + (~sixteen_more(stays, sixteen_all(FURNITURE_MOST - 1)) & sixteen_all(1));
	const Sixteen less = sixteen_most(stays, loses) - loses;
	const Sixteen now = sixteen_pick(says, sixteen_pick(as_kept, more, less), stays);
	const Sixteen other = says & sixteen_same(now, sixteen_all(0));
	sixteen_store(now, &outline->stays[place]);
	eight_store(eight_pick(sixteen_first_which(other), first, kept_first), &outline->kept[place]);
	eight_store(eight_pick(sixteen_last_which(other), last, kept_last), &outline->kept[place + 8]);
}

bool outline_take(Outline *outline, const uint16_t mm[OUTLINE_PLACES], Vec up)
{
	Eight said = eight_all(0);
	for (uint32_t place = 0; place < OUTLINE_PLACES; place += 16) {
		const Eight first = eight_load_loose(&mm[place]);
		const Eight last = eight_load_loose(&mm[place + 8]);
		const Sixteen gone = sixteen_of(have_gone(eight_load(&outline->mm[place]), first, &said),
			have_gone(eight_load(&outline->mm[place + 8]), last, &said));
		sixteen_store(sixteen_load(&outline->player[place]) & ~gone, &outline->player[place]);
		stay_on(outline, place, first, last);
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
	if (outline->floor != FLOOR_SEEN && (outline->pictures < FLOOR_FIRST || outline->pictures % FLOOR_EVERY == 0) && find_floor(outline))
		place_all(outline);
	static Group groups[GROUPS_MAX];
	uint32_t count = find_groups(outline, groups);
	leave_seat(outline, groups, count);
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
		const bool sat = new && sits_there(&groups[player]);
		// Whoever was on their feet and is seen again hasn't sat down there: somebody has only passed before them, or nothing was seen.
		const Vec from = vec_sub(middle_of(&groups[player]), outline->middle);
		const bool gone = outline->unseen >= UNSEEN_MOST || outline->hidden_for > 0;
		const bool back = (outline->came || outline->on_feet) && gone && outline->unseen < BACK_MOST && fabsf(from.x) < SEAT_WIDE &&
			fabsf(from.z) < SEAT_WIDE;
		if (new && outline->sits && outline->alive && outline->unseen == 0) {
			// Whoever has sat there until now still does.
			memcpy(outline->other, outline->player, sizeof outline->other);
			outline->others = outline->count;
			outline->others_unseen = 0;
		}
		const float reached = outline->reached;
		const uint32_t over_for = outline->over_for;
		mark_player(outline, groups, count, player, new);
		if (new && back) {
			// They may have sat down meanwhile, but are as tall as they were.
			outline->reached = fmaxf(outline->reached, reached);
			outline->over_for = outline->over_for > over_for ? outline->over_for : over_for;
		}
		outline->usual = new ? outline->area : outline->usual + 0.1f * (outline->area - outline->usual);
		const Group whole = person_of(outline, groups, count, player);
		const bool person = like_a_person(outline, &whole);
		outline->came = new ? person && whole.ahead * 2 > whole.count : outline->came;
		outline->upright = (!new && outline->upright) || person;
		outline->rival = new ? 0 : outline->rival;
		outline->sits = !new && outline->sits;
		outline->on_feet = new ? back : outline->on_feet;
		outline->towers = new ? 0 : outline->towers;
		outline->by_head = !new && outline->by_head;
		watch_still(outline, new);
		watch_top(outline, new);
		// Whoever has sat there beside the last one is known to be no furniture.
		outline->alive = outline->alive || sat;
		outline->sat_there = new ? sat : outline->sat_there;
	} else {
		memset(outline->player, 0, sizeof outline->player);
		outline->count = 0;
	}
	mark_others(outline, groups, count);
	float behind = find_hidden(outline);
	if (!outline->sits && !outline->legs_hidden) {
		outline->hides = 1.0f;
	} else if (outline->limbs) {
		// Of whoever is behind a table some always is: only what is hidden beyond that counts.
		outline->hides = fminf(outline->hides + 0.01f, behind);
		behind = (behind - outline->hides) / (1.001f - outline->hides);
		outline->hidden = fminf(outline->hidden, behind);
	}
	outline->hidden_for = outline->hidden > HIDDEN_MUCH ? outline->hidden_for + 1 : 0;
	if (outline->hidden_for > HIDDEN_MOST)
		outline->hidden = 0.0f;
	outline->unseen = player ? 0 : outline->unseen + (outline->hidden <= HIDDEN_MUCH);
	const bool seat = outline->fell && outline->still >= SEAT_STILL && at_seat(outline, outline->middle);
	if (player && (seat || (!outline->alive && outline->since >= WAIT_NEARER) || (outline->sits && outline->still >= SITS_MOST)))
		give_back(outline);
	if (behind <= HIDDEN_SOME) {
		if (outline->seen)
			stand_on_floor(outline);
		learn_room(outline);
	}
	// The stool before their shins hides no more of them while they are down in a squat.
	outline->legs_hidden = outline->seen && outline->behind_for >= LEGS_HIDDEN_LEAST && outline->top > UP_LEAST &&
		outline->low > LEGS_SHARE * (outline->high + outline->reached);
	look_for_heads(outline, groups, count);
	if (outline->floor == FLOOR_SEEN && outline->stood_for >= STOOD_LEAST)
		outline->stood_at = outline->high;
	outline->stood_for += outline->stood_for < STOOD_LEAST;
	outline->pictures++;
	return outline->seen;
}

void outline_given(Outline *outline, const uint16_t mm[OUTLINE_PLACES], Vec up, float high, FloorKnown floor,
	const bool player[OUTLINE_PLACES])
{
	outline_start(outline);
	memcpy(outline->mm, mm, sizeof outline->mm);
	set_up(outline, up);
	outline->high = high;
	outline->floor = floor;
	place_all(outline);
	Group groups[2] = { { .count = 0 } };
	const float wide = place_width();
	for (uint32_t place = 0; place < OUTLINE_PLACES; place++) {
		const float across = wide * (float)mm[place];
		outline->group[place] = player[place] && mm[place];
		groups[1].area += outline->group[place] ? across * across : 0.0f;
	}
	mark_player(outline, groups, 1, 1, true);
	outline->usual = outline->area;
	outline->seen = outline->count > 0;
	outline->unseen = 0;
	outline->pictures = 1;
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
	return place_at(outline, (float)column, (float)row, mm);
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
