#include "sight.h"

#include <math.h>
#include <string.h>

#include "form.h"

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
static const float SURE_TO = 0.35f;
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
		const uint32_t rgb = sight_far((float)(i * 16 + 8)) & 0x00FFFFFF;
		maker->far[SPOT_SILENT][i] = SILENT;
		maker->far[SPOT_ROOM][i] = rgb;
		maker->far[SPOT_FLOOR][i] = argb_mix(rgb, 0x002E6B55, 0.32f);
		maker->far[SPOT_OTHER][i] = argb_mix(rgb, 0x00C9A6FF, 0.60f);
	}
	for (uint32_t part = 0; part < PARTS; part++) {
		for (uint32_t i = 0; i < SIGHT_NEARS; i++)
			maker->near[part][i] = argb_light(parts[part].rgb, 0.62f + 0.50f * (float)i / (SIGHT_NEARS - 1));
	}
}

// What a place that says something shows, by this picture alone.
static uint32_t look_at(const Outline *outline, const Follower *follower, uint32_t place, bool named)
{
	if (outline->dark)
		return SPOT_ROOM;
	if (outline->seen && outline->player[place])
		return SPOT_PLAYER + (named ? follow_part(follower, place) : PART_NONE);
	if (outline->group[place] == OUTLINE_SOMEBODY)
		return SPOT_OTHER;
	const bool floor = outline->floor == FLOOR_SEEN && outline->y[place] < FLOOR_ABOVE && outline->y[place] > -FLOOR_BELOW;
	return floor ? SPOT_FLOOR : SPOT_ROOM;
}

// What it is taken for: at once where something else is there now, otherwise once it has seemed so twice on end, so that a limb's
// edge doesn't flicker. One that says nothing is held for a moment, as far off as it was: along edges they all do now and then.
static void settle_place(SightMaker *maker, uint32_t place, uint32_t now, uint32_t seems)
{
	const uint32_t spot = maker->spot[place];
	if (!now) {
		if (maker->quiet[place] < QUIET_HELD && spot != SPOT_SILENT) {
			maker->quiet[place]++;
			return;
		}
		maker->mm[place] = 0;
		maker->spot[place] = SPOT_SILENT;
		return;
	}
	const uint32_t before = maker->mm[place];
	const bool same = spot != SPOT_SILENT && now + SAME_MOST > before && now < before + SAME_MOST;
	const uint32_t settled = !same || seems == spot || seems == maker->seems[place] ? seems : spot;
	maker->seems[place] = (uint8_t)seems;
	maker->mm[place] = (uint16_t)now;
	maker->quiet[place] = 0;
	maker->spot[place] = (uint8_t)settled;
}

// The steps from a place to its neighbours; to itself where the picture ends.
typedef struct {
	int32_t left, right, above, below;
} Beside;

// Whether something much nearer begins beside a place, or the player does. Dark lines there tell what stands before what. Seen from
// low down the floor itself comes nearer by as much from one row to the next.
static bool at_edge(const uint16_t *mm, const uint8_t *spot, Beside beside)
{
	const uint32_t here = *mm;
	if (here <= DEPTH_NEAREST)
		return false;
	// One that says nothing is 0, which wraps round to the farthest of all.
	const uint32_t much = here - (here >> 4) - 40;
	const bool floor = *spot == SPOT_FLOOR && spot[beside.below] == SPOT_FLOOR;
	return mm[beside.left] - 1u < much || mm[beside.right] - 1u < much || mm[beside.above] - 1u < much ||
		(!floor && mm[beside.below] - 1u < much) ||
		(*spot < SPOT_PLAYER && (spot[beside.left] >= SPOT_PLAYER || spot[beside.right] >= SPOT_PLAYER ||
			spot[beside.above] >= SPOT_PLAYER || spot[beside.below] >= SPOT_PLAYER));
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

// The colour of every place, once all have settled, and how many there are of each part; returns how many are somebody else's.
static uint32_t paint(SightMaker *maker, const Outline *outline, uint32_t of[PARTS], Sight *sight)
{
	uint32_t across[DEPTH_COLUMNS] = { 0 };
	uint32_t down[DEPTH_ROWS] = { 0 };
	uint32_t others = 0;
	// Whoever isn't in this one picture, but still held through it, is where they last were.
	const int32_t middle = (int32_t)(outline_to_lens(outline, outline->middle).z * 1000.0f);
	const bool edges = !outline->dark;
	for (uint32_t row = 0; row < DEPTH_ROWS; row++) {
		uint32_t *const dots = &sight->dots[row * DRAW_SMALL_PITCH];
		Beside beside = { .above = row > 0 ? -DEPTH_COLUMNS : 0, .below = row + 1 < DEPTH_ROWS ? DEPTH_COLUMNS : 0 };
		uint32_t theirs = 0;
		for (uint32_t column = 0; column < DEPTH_COLUMNS; column++) {
			const uint32_t place = row * DEPTH_COLUMNS + column;
			const uint32_t spot = maker->spot[place];
			const uint32_t far = maker->mm[place];
			uint32_t rgb;
			if (spot < SPOT_PLAYER) {
				rgb = maker->far[spot][far >> 4 < SIGHT_FARS ? far >> 4 : SIGHT_FARS - 1];
				others += spot == SPOT_OTHER;
			} else {
				const int32_t nearer = SIGHT_NEARS / 2 + (middle - (int32_t)far) / 16;
				rgb = maker->near[spot - SPOT_PLAYER][nearer < 0 ? 0 : nearer >= SIGHT_NEARS ? SIGHT_NEARS - 1 : nearer];
				across[DEPTH_COLUMNS - 1 - column]++;
				theirs++;
				of[spot - SPOT_PLAYER]++;
			}
			beside.left = column > 0 ? -1 : 0;
			beside.right = column + 1 < DEPTH_COLUMNS ? 1 : 0;
			// Half as bright, and half of that again.
			if (edges && at_edge(&maker->mm[place], &maker->spot[place], beside))
				rgb = (rgb >> 2 & 0x003F3F3F) + (rgb >> 3 & 0x001F1F1F);
			dots[DEPTH_COLUMNS - 1 - column] = rgb;
		}
		down[row] = theirs;
	}
	settle_box(maker, across, down, sight);
	return others;
}

static void settle_limbs(SightMaker *maker, const uint32_t of[PARTS], const Outline *outline, float size)
{
	const float wide = PLACE_WIDE * fmaxf(-outline->middle.z, 0.5f);
	const float least = LIMB_LEAST * size * size / (wide * wide);
	for (uint32_t part = PART_ARM; part < PARTS; part++) {
		maker->shows[part] += LIMB_SHARE * (fminf((float)of[part] / least, LIMB_MOST) - maker->shows[part]);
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
		const float seen = body->seen[i == JOINT_HIPS || i == JOINT_WAIST ? JOINT_CHEST : i];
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
		sight->joint[i] = !named || far < 0.05f ? SURE_NOT : seen_well ? SURE_SEEN : SURE_GUESSED;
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

	for (uint32_t place = 0; place < OUTLINE_PLACES; place++)
		settle_place(maker, place, mm[place], mm[place] ? look_at(outline, follower, place, named) : SPOT_SILENT);
	uint32_t of[PARTS] = { 0 };
	const uint32_t others = paint(maker, outline, of, sight);
	settle_limbs(maker, of, outline, follower->body.size);
	place_joints(maker, outline, follower, named, followed, sight);

	const SightFound seems = find(maker, outline, follower, named);
	maker->otherwise = seems == maker->found ? 0 : maker->otherwise + 1;
	// The first picture says something at once.
	if (maker->otherwise >= TOLD_LEAST || maker->found == SIGHT_OFF) {
		maker->found = seems;
		maker->otherwise = 0;
	}
	maker->other_for = (others >= OTHERS_LEAST && !outline->turns) == maker->other ? 0 : maker->other_for + 1;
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
	enum { DOTS = 5 };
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
	for (uint32_t i = 0; i < MIRROR_BONES; i++) {
		if (sure[i] == SURE_SEEN)
			draw_bar(list, lines[i], thick, ink);
		for (uint32_t k = 0; k < DOTS && sure[i] == SURE_GUESSED; k++) {
			const float share = ((float)k + 0.5f) / DOTS;
			draw_rect(list, roundf(lines[i][0] + (lines[i][2] - lines[i][0]) * share - thick * 0.5f),
				roundf(lines[i][1] + (lines[i][3] - lines[i][1]) * share - thick * 0.5f), roundf(thick), roundf(thick),
				argb_fade(ink, 0.60f), argb_fade(ink, 0.60f));
		}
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
