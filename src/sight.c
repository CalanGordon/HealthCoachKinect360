#include "sight.h"

#include <math.h>
#include <string.h>

#include "form.h"
#include "four.h"

_Static_assert((int)DRAW_SMALL_WIDTH == (int)DEPTH_COLUMNS && (int)DRAW_SMALL_HEIGHT == (int)DEPTH_ROWS, "a dot for each place");

enum {
	// A place that says nothing is what it was for so many pictures yet.
	QUIET_HELD = 2,
	// Limbs are named once the figure has fitted for so many pictures on end, and no longer once it hasn't for three; and what is told
	// of whoever is there changes once it has been otherwise for so many.
	FITTED_LEAST = 5,
	FITTED_MOST = 2 * FITTED_LEAST,
	UNFITTED = 2,
	TOLD_LEAST = 10,
	// In a room's first pictures it is still being learnt (src/outline.c).
	LEARNT_FROM = 45,
	// Fewer places than this are nobody.
	OTHERS_LEAST = 60,
	// A place's distance changes by less than this from one picture to the next if it still shows the same thing, millimetres.
	SAME_MOST = 150,
	// The box holds every row and column that has at least so many of the player's places.
	BOX_LEAST = 2,
	// The bar goes from the one to the other, millimetres.
	BAR_FROM = DEPTH_NEAREST,
	BAR_TO = 5500,
};

// The floor is what lies no more than this above it, and below it, metres.
static const float FLOOR_ABOVE = 0.06f;
static const float FLOOR_BELOW = 0.15f;
// A joint counts as seen from the one on, and no longer from the other down: where less than this holds it, the tracker draws it
// to where it supposes it (src/follow.c).
static const float SURE_FROM = 0.50f;
static const float SURE_TO = 0.45f;
static const float SURE_SHARE = 0.25f;
// And a limb only while so much of it shows, a quarter of an arm: m² on somebody of 1.75 m. One that is hidden the tracker supposes
// at the trunk's edge, and takes a few places of that for it.
static const float LIMB_LEAST = 0.015f;
static const float LIMB_TO = 0.70f;
static const float LIMB_MOST = 2.0f;
static const float LIMB_SHARE = 0.15f;
// How wide and how high a place of the picture is, metres, for every metre that it is off (src/depth.c).
static const float PLACE_WIDE = 0.00695f;
// The distance that is told changes once it is off by so much, metres.
static const float AWAY_HELD = 0.07f;
static const float BOX_SHARE = 0.4f;
// The distances' colours swell and fade by so much, once every so many millimetres, as the lines of a map do.
static const float RIPPLE = 0.07f;
static const float RIPPLE_MM = 500.0f;
// All that is farther has one colour, millimetres.
static const float FARTHEST = 6136.0f;

static const uint32_t SILENT = 0x00080C15;

// The room by how far off it is: the farther, the darker, so that whoever stands before it is brighter; even their legs, the darkest
// of them, are than what is more than 2.1 m off.
static const struct {
	float mm;
	uint32_t rgb;
} fars[] = { { 500.0f, 0x00B39A6C }, { 1500.0f, 0x0084796E }, { 2500.0f, 0x00586079 }, { 3500.0f, 0x003B4968 },
	{ 4500.0f, 0x0026334F }, { 6000.0f, 0x00172036 } };

// Left is warm and right is cold; arms are light and legs are dark. Whoever can't tell red from green still tells them apart.
static const struct {
	const char *name;
	uint32_t rgb;
} parts[PARTS] = {
	[PART_NONE] = { "Body", 0x00AEB7C8 },
	[PART_HEAD] = { "Head", 0x00FFF3A0 },
	[PART_TRUNK] = { "Body", 0x00C4CBD8 },
	[PART_ARM + LEFT] = { "Left arm", 0x00F59E1B },
	[PART_ARM + RIGHT] = { "Right arm", 0x0038B6F5 },
	[PART_LEG + LEFT] = { "Left leg", 0x00D24A25 },
	[PART_LEG + RIGHT] = { "Right leg", 0x003D74EA },
};

uint32_t sight_far(float mm)
{
	enum { FARS = sizeof fars / sizeof fars[0] };
	uint32_t at = 0;
	while (at + 2 < FARS && mm > fars[at + 1].mm)
		at++;
	const float share = (mm - fars[at].mm) / (fars[at + 1].mm - fars[at].mm);
	const float swell = 1.0f + RIPPLE * cosf(6.2831853f * mm / RIPPLE_MM);
	return 0xFF000000 | argb_light(argb_mix(fars[at].rgb, fars[at + 1].rgb, share), swell);
}

uint32_t sight_colour(uint32_t part)
{
	return 0xFF000000 | parts[part < PARTS ? part : PART_NONE].rgb;
}

const char *sight_part_name(uint32_t part)
{
	return parts[part < PARTS ? part : PART_NONE].name;
}

const char *sight_found_name(SightFound found)
{
	static const char *const names[SIGHT_FOUNDS] = { "off", "dark", "learning", "nobody", "hidden", "something", "somebody",
		"person" };
	return found < SIGHT_FOUNDS ? names[found] : "none";
}

void sight_start(SightMaker *maker)
{
	memset(maker, 0, sizeof *maker);
	for (uint32_t i = 0; i < SIGHT_FARS; i++) {
		// What is farther than all of them is as dark as the last.
		const uint32_t rgb = sight_far(fminf((float)(i * 16 + 8), FARTHEST)) & 0x00FFFFFF;
		maker->far[SPOT_SILENT][i] = SILENT;
		maker->far[SPOT_ROOM][i] = rgb;
		maker->far[SPOT_FLOOR][i] = argb_mix(rgb, 0x002E6B55, 0.32f);
		maker->far[SPOT_OTHER][i] = argb_mix(rgb, 0x00C9A6FF, 0.60f);
	}
	for (uint32_t part = 0; part < PARTS; part++) {
		for (uint32_t i = 0; i < SIGHT_NEARS; i++)
			maker->near[part][i] = argb_light(parts[part].rgb, 0.62f + 0.50f * (float)i / (SIGHT_NEARS - 1));
	}
	// Half as bright, and half of that again.
	for (uint32_t i = 0; i < SIGHT_COLOURS; i++)
		maker->colours[SIGHT_COLOURS + i] = (maker->colours[i] >> 2 & 0x003F3F3F) + (maker->colours[i] >> 3 & 0x001F1F1F);
}

// What a picture tells, all yes or all no: which places are the player's, which are somebody else's, and which are the floor.
typedef struct {
	Sixteen player, others, floor;
} Tells;

static inline FourBits on_floor(const Outline *outline, uint32_t place)
{
	const Four y = four_load(&outline->y[place]);
	return four_more(four_all(FLOOR_ABOVE), y) & four_more(y, four_all(-FLOOR_BELOW));
}

static inline Eight of_others(const Outline *outline, uint32_t place)
{
	return eight_same(eight_load(&outline->group[place]), eight_all(OUTLINE_SOMEBODY));
}

// What sixteen places show if they say something, by this picture alone; `part` is which part of the player each is, if it is one.
static inline Sixteen look_at(const Outline *outline, uint32_t place, Sixteen part, const Tells *tells)
{
	const Sixteen floor = sixteen_of(eight_of(on_floor(outline, place), on_floor(outline, place + 4)),
		eight_of(on_floor(outline, place + 8), on_floor(outline, place + 12))) & tells->floor;
	const Sixteen others = sixteen_of(of_others(outline, place), of_others(outline, place + 8)) & tells->others;
	const Sixteen theirs = sixteen_more(sixteen_load(&outline->player[place]), sixteen_all(0)) & tells->player;
	return sixteen_pick(theirs, part + sixteen_all(SPOT_PLAYER),
		sixteen_pick(others, sixteen_all(SPOT_OTHER), sixteen_pick(floor, sixteen_all(SPOT_FLOOR), sixteen_all(SPOT_ROOM))));
}

static inline Eight about_as_far(Eight now, Eight before)
{
	const Eight most = eight_all(SAME_MOST);
	return eight_more(now + most, before) & eight_more(before + most, now);
}

// What sixteen places are taken for, of which this picture says that the first and the last eight are so far off: at once where
// something else is there now, otherwise once it has seemed so twice on end, so that a limb's edge doesn't flicker. One that says
// nothing is held for a moment, as far off as it was: along edges they all do now and then.
static inline void settle_places(SightMaker *maker, uint32_t place, Eight first, Eight last, Sixteen looks)
{
	const Sixteen none = sixteen_all(0);
	const Sixteen spot = sixteen_load(&maker->spot[place]);
	const Sixteen seems = sixteen_load(&maker->seems[place]);
	const Sixteen quiet = sixteen_load(&maker->quiet[place]);
	const Eight first_before = eight_load(&maker->mm[place]);
	const Eight last_before = eight_load(&maker->mm[place + 8]);
	const Sixteen says = sixteen_of(eight_more(first, eight_all(0)), eight_more(last, eight_all(0)));
	const Sixteen was = ~sixteen_same(spot, sixteen_all(SPOT_SILENT));
	const Sixteen held = ~says & was & sixteen_more(sixteen_all(QUIET_HELD), quiet);
	const Sixteen same = was & sixteen_of(about_as_far(first, first_before), about_as_far(last, last_before));
	const Sixteen stays = same & ~sixteen_same(looks, spot) & ~sixteen_same(looks, seems);
	const Sixteen quiet_for = sixteen_pick(held, quiet + sixteen_all(1), quiet);
	sixteen_store(sixteen_pick(says, sixteen_pick(stays, spot, looks), sixteen_pick(held, spot, sixteen_all(SPOT_SILENT))),
		&maker->spot[place]);
	sixteen_store(sixteen_pick(says, looks, seems), &maker->seems[place]);
	sixteen_store(sixteen_pick(says, none, quiet_for), &maker->quiet[place]);
	eight_store(first | (first_before & sixteen_first_which(held)), &maker->mm[place]);
	eight_store(last | (last_before & sixteen_last_which(held)), &maker->mm[place + 8]);
}

// Of whoever sits the legs aren't told: a table hides them, or they lie before the trunk.
static void drop_legs(uint8_t part[DEPTH_COLUMNS])
{
	for (uint32_t column = 0; column < DEPTH_COLUMNS; column += 16) {
		const Sixteen its = sixteen_load(&part[column]);
		sixteen_store(sixteen_pick(sixteen_more(sixteen_all(PART_LEG), its), its, sixteen_all(PART_NONE)), &part[column]);
	}
}

// Goes through the whole picture so; `named` if the player's parts are told apart.
static void settle_all(SightMaker *maker, const uint16_t mm[OUTLINE_PLACES], const Outline *outline, const Follower *follower,
	bool named)
{
	const bool told = !outline->dark;
	const Tells tells = { sixteen_all(told && outline->seen ? 255 : 0), sixteen_all(told ? 255 : 0),
		sixteen_all(told && outline->floor == FLOOR_SEEN ? 255 : 0) };
	_Alignas(16) uint8_t part[DEPTH_COLUMNS];
	memset(part, PART_NONE, sizeof part);
	for (uint32_t row = 0; row < DEPTH_ROWS; row++) {
		if (named)
			follow_parts(follower, row, part);
		if (named && outline->sits)
			drop_legs(part);
		for (uint32_t column = 0; column < DEPTH_COLUMNS; column += 16) {
			const uint32_t place = row * DEPTH_COLUMNS + column;
			settle_places(maker, place, eight_load_loose(&mm[place]), eight_load_loose(&mm[place + 8]),
				look_at(outline, place, sixteen_load(&part[column]), &tells));
		}
	}
}

// Which of eight places have something much nearer beside them, by their neighbours on each side. Dark lines there tell what stands
// before what.
static inline Eight much_nearer(Eight here, Eight left, Eight right, Eight above, Eight below)
{
	// One that says nothing is 0, which wraps round to the farthest of all.
	const Eight one = eight_all(1);
	const Eight nearest = eight_least(eight_least(left - one, right - one), eight_least(above - one, below - one));
	return eight_more(here - (here >> 4) - eight_all(40), nearest);
}

// The first and the last that has enough of the player's places; false if none has.
static bool ends_of(const uint32_t *has, uint32_t count, float *first, float *last)
{
	uint32_t low = 0;
	uint32_t high = count;
	while (low < count && has[low] < BOX_LEAST)
		low++;
	while (high > low && has[high - 1] < BOX_LEAST)
		high--;
	*first = (float)low;
	*last = (float)high;
	return high > low;
}

static void settle_box(SightMaker *maker, const uint32_t across[DEPTH_COLUMNS], const uint32_t down[DEPTH_ROWS], Sight *sight)
{
	float now[4];
	const bool any = ends_of(across, DEPTH_COLUMNS, &now[0], &now[2]) && ends_of(down, DEPTH_ROWS, &now[1], &now[3]);
	const bool before = maker->box[2] > maker->box[0];
	for (uint32_t i = 0; i < 4; i++) {
		maker->box[i] = !any ? 0.0f : before ? maker->box[i] + BOX_SHARE * (now[i] - maker->box[i]) : now[i];
		sight->box[i] = maker->box[i];
	}
}

// Which of the colours eight places have, spots of `spot` so far off: the player's by how much nearer than their middle they are,
// and all others by how far off. Those at an edge have the one that is `darker` further on. The tables' rows are as long as a shift
// tells: for any other length the compiler would multiply, by an instruction that the console's processor lacks.
static inline Eight colours_of(Eight spot, Eight mm, Eight middle, Eight edge, Eight darker)
{
	_Static_assert(SIGHT_FARS == 1 << 9 && SIGHT_NEARS == 1 << 6, "the shifts below");
	const Eight half = eight_all(SIGHT_NEARS / 2);
	const Eight farthest = eight_most(mm, middle);
	const Eight before = eight_least((farthest - mm) >> 4, half - eight_all(1));
	const Eight behind = eight_least((farthest - middle) >> 4, half);
	const Eight theirs = eight_all(SPOT_PLAYER * (SIGHT_FARS - SIGHT_NEARS)) + (spot << 6) + half + before - behind;
	const Eight other = (spot << 9) + eight_least(mm >> 4, eight_all(SIGHT_FARS - 1));
	const Eight colour = eight_pick(eight_more(spot, eight_all(SPOT_PLAYER - 1)), theirs, other);
	return colour + (edge & eight_more(mm, eight_all(DEPTH_NEAREST)) & darker);
}

// Finds out which of the colours each place of a row has.
static void colour_row(const SightMaker *maker, uint32_t row, Eight middle, Eight darker, uint16_t colours[DEPTH_COLUMNS])
{
	const Sixteen others = sixteen_all(SPOT_PLAYER - 1);
	const Sixteen floor = sixteen_all(SPOT_FLOOR);
	const uint8_t *const spots = &maker->spot[row * DEPTH_COLUMNS];
	const uint16_t *const mm = &maker->mm[row * DEPTH_COLUMNS];
	// Above the first row and below the last is the row itself, of which no place is nearer than it is.
	const int32_t above = row > 0 ? -DEPTH_COLUMNS : 0;
	const int32_t below = row + 1 < DEPTH_ROWS ? DEPTH_COLUMNS : 0;
	Sixteen spot_before = sixteen_all(SPOT_SILENT);
	Sixteen spot = sixteen_load(spots);
	Eight before = eight_all(0);
	Eight first = eight_load(mm);
	for (int32_t column = 0; column < DEPTH_COLUMNS; column += 16) {
		const bool ends = column + 16 == DEPTH_COLUMNS;
		const Sixteen spot_after = ends ? sixteen_all(SPOT_SILENT) : sixteen_load(&spots[column + 16]);
		const Sixteen spot_below = sixteen_load(&spots[column + below]);
		const Eight last = eight_load(&mm[column + 8]);
		const Eight after = ends ? eight_all(0) : eight_load(&mm[column + 16]);
		// Where the player begins beside something else, there is an edge as well.
		const Sixteen beside = sixteen_most(sixteen_most(sixteen_slid(spot_before, spot, 15), sixteen_slid(spot, spot_after, 1)),
			sixteen_most(sixteen_load(&spots[column + above]), spot_below));
		const Sixteen brink = sixteen_more(beside, others) & ~sixteen_more(spot, others);
		// Seen from low down the floor itself comes nearer by as much from one row to the next. There the row below has no say.
		const Sixteen has_say = ~(sixteen_same(spot, floor) & sixteen_same(spot_below, floor));
		Eight edge = much_nearer(first, eight_slid(before, first, 7), eight_slid(first, last, 1), eight_load(&mm[column + above]),
			eight_load(&mm[column + below]) & sixteen_first_which(has_say)) | sixteen_first_which(brink);
		eight_store(colours_of(sixteen_first(spot), first, middle, edge, darker), &colours[column]);
		edge = much_nearer(last, eight_slid(first, last, 7), eight_slid(last, after, 1), eight_load(&mm[column + 8 + above]),
			eight_load(&mm[column + 8 + below]) & sixteen_last_which(has_say)) | sixteen_last_which(brink);
		eight_store(colours_of(sixteen_last(spot), last, middle, edge, darker), &colours[column + 8]);
		spot_before = spot;
		spot = spot_after;
		before = last;
		first = after;
	}
}

// Counts the player's places in a row, and adds them to those of each column.
static uint32_t count_theirs(const uint8_t spots[DEPTH_COLUMNS], uint8_t across[DEPTH_COLUMNS])
{
	Sixteen all = sixteen_all(0);
	for (uint32_t column = 0; column < DEPTH_COLUMNS; column += 16) {
		const Sixteen theirs = sixteen_more(sixteen_load(&spots[column]), sixteen_all(SPOT_PLAYER - 1)) & sixteen_all(1);
		sixteen_store(sixteen_load(&across[column]) + theirs, &across[column]);
		all += theirs;
	}
	return eight_total(sixteen_first(all) + sixteen_last(all));
}

// The colour of every place, once all have settled, and the box around the player's.
static void paint(SightMaker *maker, const Outline *outline, Sight *sight)
{
	// Whoever isn't in this one picture, but still held through it, is where they last were.
	const float middle = outline_to_lens(outline, outline->middle).z * 1000.0f;
	const Eight middles = eight_all((uint16_t)fminf(fmaxf(middle, 0.0f), UINT16_MAX));
	const Eight darker = eight_all(outline->dark ? 0 : SIGHT_COLOURS);
	_Alignas(16) uint8_t many[DEPTH_COLUMNS] = { 0 };
	uint32_t down[DEPTH_ROWS];
	for (uint32_t row = 0; row < DEPTH_ROWS; row++) {
		_Alignas(16) uint16_t colours[DEPTH_COLUMNS];
		colour_row(maker, row, middles, darker, colours);
		uint32_t *const dots = &sight->dots[row * DRAW_SMALL_PITCH];
		// Four are fetched together, as each takes a while to come.
		for (uint32_t column = 0; column < DEPTH_COLUMNS; column += 4) {
			const uint32_t first = maker->colours[colours[column]];
			const uint32_t second = maker->colours[colours[column + 1]];
			const uint32_t third = maker->colours[colours[column + 2]];
			const uint32_t fourth = maker->colours[colours[column + 3]];
			dots[DEPTH_COLUMNS - 1 - column] = first;
			dots[DEPTH_COLUMNS - 2 - column] = second;
			dots[DEPTH_COLUMNS - 3 - column] = third;
			dots[DEPTH_COLUMNS - 4 - column] = fourth;
		}
		down[row] = count_theirs(&maker->spot[row * DEPTH_COLUMNS], many);
	}
	uint32_t across[DEPTH_COLUMNS];
	for (uint32_t column = 0; column < DEPTH_COLUMNS; column++)
		across[DEPTH_COLUMNS - 1 - column] = many[column];
	settle_box(maker, across, down, sight);
}

// How many places are taken for one thing.
static uint32_t count_of(const SightMaker *maker, uint32_t spot)
{
	const Sixteen its = sixteen_all((uint8_t)spot);
	Eight all = eight_all(0);
	for (uint32_t row = 0; row < DEPTH_ROWS; row++) {
		Sixteen in_row = sixteen_all(0);
		for (uint32_t column = 0; column < DEPTH_COLUMNS; column += 16)
			in_row += sixteen_same(sixteen_load(&maker->spot[row * DEPTH_COLUMNS + column]), its) & sixteen_all(1);
		all += sixteen_first(in_row) + sixteen_last(in_row);
	}
	return eight_total(all);
}

static void settle_limbs(SightMaker *maker, const Outline *outline, float size)
{
	const float wide = PLACE_WIDE * fmaxf(-outline->middle.z, 0.5f);
	const float least = LIMB_LEAST * size * size / (wide * wide);
	for (uint32_t part = PART_ARM; part < PARTS; part++) {
		const float many = (float)count_of(maker, SPOT_PLAYER + part);
		maker->shows[part] += LIMB_SHARE * (fminf(many / least, LIMB_MOST) - maker->shows[part]);
		maker->enough[part] = maker->shows[part] > (maker->enough[part] ? LIMB_TO : 1.0f);
	}
}

// The limb that a joint is of, PART_NONE for those of the trunk and the head.
static uint32_t limb_of(uint32_t joint)
{
	if (joint >= JOINT_KNEE)
		return PART_LEG + (joint - JOINT_KNEE) % 2;
	return joint >= JOINT_ELBOW && joint < JOINT_HIP ? PART_ARM + (joint - JOINT_ELBOW) % 2 : PART_NONE;
}

static SightSure better(SightSure one, SightSure other)
{
	return one > other ? one : other;
}

static void place_joints(SightMaker *maker, const Outline *outline, const Follower *follower, bool named, bool followed, Sight *sight)
{
	const Body *const body = &follower->body;
	for (uint32_t i = 0; i < JOINTS; i++) {
		const uint32_t limb = limb_of(i);
		// The spine's own hold no points themselves.
		const float seen = body->sure[i == JOINT_HIPS || i == JOINT_WAIST ? JOINT_CHEST : i];
		// Where the figure was only just begun nobody has measured yet how well it is held.
		const float target = !followed ? 0.0f : follower->settled == 0 ? maker->sure[i] : seen;
		maker->sure[i] += SURE_SHARE * (target - maker->sure[i]);
		maker->shown[i] = maker->sure[i] > (maker->shown[i] ? SURE_TO : SURE_FROM);
		float column = 0.0f;
		float row = 0.0f;
		float far = 0.0f;
		const bool within = outline_seen_at(outline, body->joint[i], &column, &row, &far);
		// A place's middle is that of its dot.
		sight->x[i] = (float)DEPTH_COLUMNS - 0.5f - column;
		sight->y[i] = row + 0.5f;
		const bool seen_well = within && maker->shown[i] && (limb == PART_NONE || maker->enough[limb]);
		const bool told = named && far >= 0.05f && !(outline->sits && limb >= PART_LEG);
		sight->joint[i] = !told ? SURE_NOT : seen_well ? SURE_SEEN : SURE_GUESSED;
	}
	sight->part[PART_NONE] = SURE_NOT;
	sight->part[PART_HEAD] = sight->joint[JOINT_HEAD];
	sight->part[PART_TRUNK] = sight->joint[JOINT_CHEST];
	for (uint32_t side = LEFT; side <= RIGHT; side++) {
		sight->part[PART_ARM + side] = better(sight->joint[JOINT_ELBOW + side], sight->joint[JOINT_HAND + side]);
		sight->part[PART_LEG + side] = better(sight->joint[JOINT_KNEE + side], sight->joint[JOINT_ANKLE + side]);
	}
}

static SightFound find(const SightMaker *maker, const Outline *outline, const Follower *follower, bool named)
{
	if (outline->dark)
		return SIGHT_DARK;
	if (follow_hidden(follower, outline))
		return SIGHT_HIDDEN;
	if (!outline->seen)
		return outline->pictures < LEARNT_FROM ? SIGHT_LEARNING : SIGHT_NOBODY;
	return !maker->person ? SIGHT_SOMETHING : named ? SIGHT_PERSON : SIGHT_SOMEBODY;
}

void sight_make(SightMaker *maker, const uint16_t mm[OUTLINE_PLACES], const Outline *outline, const Follower *follower, Sight *sight)
{
	const bool followed = follower->pictures != maker->followed;
	maker->followed = follower->pictures;
	// Whoever has only now become the player has yet to show that they aren't furniture, unless the follower goes on with them as
	// somebody it has only lost sight of for a moment. After the room was forgotten they are who they were, too.
	if (outline->seen && outline->since == 0 && outline->pictures > 0 && follower->settled == 0) {
		maker->person = false;
		maker->fitted = 0;
	}
	// While the sensor is turned the room's own furniture seems to have come into it.
	maker->person = maker->person || (outline->seen && !outline->dark && !outline->turns && (outline->alive || outline->came));
	// Somebody whom it has followed since before anybody looked has fitted all the while.
	if (maker->found == SIGHT_OFF)
		maker->fitted = follower->settled < FITTED_LEAST ? follower->settled : FITTED_LEAST;
	const bool broken = form_broken(follower->body.joint);
	if (follow_fits(follower) && !broken)
		maker->fitted += maker->fitted < FITTED_MOST;
	else
		maker->fitted -= maker->fitted < UNFITTED ? maker->fitted : UNFITTED;
	// The figure fits a coat on its stand, too, but that has no arms. And one that has folded up isn't shown for a moment.
	const bool named = maker->person && maker->fitted >= FITTED_LEAST && !broken;

	settle_all(maker, mm, outline, follower, named);
	paint(maker, outline, sight);
	settle_limbs(maker, outline, follower->body.size);
	place_joints(maker, outline, follower, named, followed, sight);

	const SightFound seems = find(maker, outline, follower, named);
	maker->otherwise = seems == maker->found ? 0 : maker->otherwise + 1;
	// The first picture says something at once.
	if (maker->otherwise >= TOLD_LEAST || maker->found == SIGHT_OFF) {
		maker->found = seems;
		maker->otherwise = 0;
	}
	maker->other_for = (count_of(maker, SPOT_OTHER) >= OTHERS_LEAST && !outline->turns) == maker->other ? 0 : maker->other_for + 1;
	if (maker->other_for >= TOLD_LEAST) {
		maker->other = !maker->other;
		maker->other_for = 0;
	}
	// Whoever isn't in this one picture is where they last were.
	if (outline->seen && fabsf(-outline->middle.z - maker->away) > AWAY_HELD)
		maker->away = roundf(-outline->middle.z * 10.0f) / 10.0f;
	sight->found = maker->found;
	sight->other = maker->other;
	sight->away = maker->found >= SIGHT_HIDDEN ? maker->away : 0.0f;
}

// Drawing it ----------------------------------------------------------------------------------------------------------

// Cuts a line off where `from + share * way` leaves what goes from 0 to `most`: Liang and Barsky's way. False if none is left.
static bool cut(float from, float way, float most, float *first, float *last)
{
	if (fabsf(way) < 1e-6f)
		return from >= 0.0f && from <= most;
	const float one = -from / way;
	const float other = (most - from) / way;
	*first = fmaxf(*first, fminf(one, other));
	*last = fminf(*last, fmaxf(one, other));
	return *first < *last;
}

bool sight_bone(const Sight *sight, uint32_t bone, float line[4], SightSure *sure)
{
	const uint32_t from = mirror_bones[bone][0];
	const uint32_t to = mirror_bones[bone][1];
	*sure = sight->joint[from] < sight->joint[to] ? sight->joint[from] : sight->joint[to];
	if (*sure == SURE_NOT)
		return false;
	const float x = sight->x[from];
	const float y = sight->y[from];
	const float x_way = sight->x[to] - x;
	const float y_way = sight->y[to] - y;
	float first = 0.0f;
	float last = 1.0f;
	if (!cut(x, x_way, DRAW_SMALL_WIDTH, &first, &last) || !cut(y, y_way, DRAW_SMALL_HEIGHT, &first, &last))
		return false;
	line[0] = x + first * x_way;
	line[1] = y + first * y_way;
	line[2] = x + last * x_way;
	line[3] = y + last * y_way;
	return true;
}

// A straight bar, for a sixth of what draw_line takes.
static void draw_bar(DrawList *list, const float line[4], float width, uint32_t argb)
{
	const float x_way = line[2] - line[0];
	const float y_way = line[3] - line[1];
	const float length = sqrtf(x_way * x_way + y_way * y_way);
	if (length < 0.5f)
		return;
	const float x = -y_way / length * width / 2.0f;
	const float y = x_way / length * width / 2.0f;
	const float points[4][2] = { { line[0] + x, line[1] + y }, { line[2] + x, line[3] + y }, { line[2] - x, line[3] - y },
		{ line[0] - x, line[1] - y } };
	draw_shape(list, points, 4, argb);
}

static void draw_bones(DrawList *list, const Sight *sight, float left, float top, float scale, float thick)
{
	static const uint32_t ink = 0xFFFFFFFF;
	static const uint32_t rim = 0xFF0D1320;
	float lines[MIRROR_BONES][4];
	SightSure sure[MIRROR_BONES];
	for (uint32_t i = 0; i < MIRROR_BONES; i++) {
		if (!sight_bone(sight, i, lines[i], &sure[i])) {
			sure[i] = SURE_NOT;
			continue;
		}
		for (uint32_t k = 0; k < 4; k++)
			lines[i][k] = (k % 2 ? top : left) + lines[i][k] * scale;
		if (sure[i] == SURE_SEEN)
			draw_bar(list, lines[i], thick + 2.0f, rim);
	}
	// What is only supposed is thin and faint, and without joints: a row of dots would look like more joints than anybody has.
	for (uint32_t i = 0; i < MIRROR_BONES; i++) {
		if (sure[i] == SURE_GUESSED)
			draw_bar(list, lines[i], fmaxf(thick * 0.6f, 1.0f), argb_fade(ink, 0.45f));
	}
	for (uint32_t i = 0; i < MIRROR_BONES; i++) {
		if (sure[i] == SURE_SEEN)
			draw_bar(list, lines[i], thick, ink);
	}
	// The spine's own joints and the toes would only crowd the picture.
	for (uint32_t i = JOINT_HEAD; i < JOINT_TOE; i++) {
		if (sight->joint[i] != SURE_SEEN)
			continue;
		const float r = fminf(thick * 1.4f, fminf(fminf(sight->x[i], DRAW_SMALL_WIDTH - sight->x[i]),
			fminf(sight->y[i], DRAW_SMALL_HEIGHT - sight->y[i])) * scale);
		if (r > 0.5f)
			draw_disc(list, left + sight->x[i] * scale, top + sight->y[i] * scale, r, ink);
	}
}

// Four corners about the player.
static void draw_box(DrawList *list, const Sight *sight, float left, float top, float scale, float thick, uint32_t argb)
{
	const float *const box = sight->box;
	if (box[2] <= box[0] || box[3] <= box[1])
		return;
	// A little beyond them, but not beyond the picture.
	const float x0 = roundf(left + fmaxf(box[0] - 2.0f, 0.0f) * scale);
	const float y0 = roundf(top + fmaxf(box[1] - 2.0f, 0.0f) * scale);
	const float x1 = roundf(left + fminf(box[2] + 2.0f, DRAW_SMALL_WIDTH) * scale);
	const float y1 = roundf(top + fminf(box[3] + 2.0f, DRAW_SMALL_HEIGHT) * scale);
	const float arm = fminf(8.0f * scale, fminf(x1 - x0, y1 - y0) / 2.0f);
	const float width = roundf(thick);
	for (uint32_t i = 0; i < 4; i++) {
		const bool right = i % 2 != 0;
		const bool low = i / 2 != 0;
		draw_rect(list, right ? x1 - arm : x0, low ? y1 - width : y0, arm, width, argb, argb);
		// The upright one leaves the corner to the other, as neither may be all there.
		draw_rect(list, right ? x1 - width : x0, low ? y1 - arm : y0 + width, width, arm - width, argb, argb);
	}
}

void sight_draw(DrawList *list, const Sight *sight, float x, float y, float width, float thick, uint32_t box_argb)
{
	const float scale = width / DRAW_SMALL_WIDTH;
	draw_small(list, sight->dots, x, y, width, DRAW_SMALL_HEIGHT * scale, 1.0f);
	draw_box(list, sight, x, y, scale, thick, box_argb);
	draw_bones(list, sight, x, y, scale, thick);
}

float sight_along(float metres)
{
	return fminf(fmaxf((metres * 1000.0f - BAR_FROM) / (float)(BAR_TO - BAR_FROM), 0.0f), 1.0f);
}

void sight_draw_bar(DrawList *list, float x, float y, float width, float height, float away)
{
	// Eight pieces for every swell of the colours, so that they show.
	enum { PIECES = 80 };
	DrawCorner lines[2][PIECES + 1];
	for (uint32_t i = 0; i <= PIECES; i++) {
		const float share = (float)i / PIECES;
		const uint32_t argb = sight_far(BAR_FROM + share * (BAR_TO - BAR_FROM));
		lines[0][i] = (DrawCorner){ x + share * width, y, argb };
		lines[1][i] = (DrawCorner){ x + share * width, y + height, argb };
	}
	draw_strip(list, lines[0], lines[1], PIECES + 1);
	if (away > 0.0f) {
		const float at = roundf(x + sight_along(away) * width);
		draw_rect(list, at - 2.0f, y - 3.0f, 4.0f, height + 6.0f, 0xFFFFFFFF, 0xFFFFFFFF);
	}
}
