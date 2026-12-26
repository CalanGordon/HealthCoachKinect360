// Tests the small picture of what the Kinect sees and of what the coach makes of it, src/sight.c, on GitHub's machine. Somebody
// drawn stands before the sensor (src/film.h), and the scene they are drawn in (src/scene.h) knows which places of the picture
// are theirs and where their bones really are. What was measured is printed, so that the limits can be set by it.

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../src/depth.h"
#include "../src/draw.h"
#include "../src/figure.h"
#include "../src/film.h"
#include "../src/follow.h"
#include "../src/mirror.h"
#include "../src/moves.h"
#include "../src/outline.h"
#include "../src/player.h"
#include "../src/put.h"
#include "../src/scene.h"
#include "../src/sight.h"
#include "../src/vec.h"
#include "sitters.h"

enum {
	TEXT = 600,
	// No story here has more things told one after another.
	RUNS_MOST = 24,
	// After so many pictures whoever was there from the first has swayed enough to be taken for a person.
	KNOWN = 50,
	// With so many of their places in the picture they are well in it.
	WELL_IN = 150,
	NEVER = 9999,
};

static const double PICTURE_SECONDS = 1.0 / 30.0;
// Where src/screens.c has it during a workout, pixels, and how thick its bones are.
static const float LEFT_AT = 926.0f;
static const float TOP_AT = 50.0f;
static const float ACROSS = 280.0f;
static const float DOWN = 210.0f;
static const float THICK = 2.5f;

static unsigned passed;
static unsigned failed;
static Film film;
static Player player;
static PlayerView view;
static DrawList list;
static uint16_t mm[OUTLINE_PLACES];
// Which places of the last picture are the player's, and how many; and how they really stand in the room.
static bool theirs[OUTLINE_PLACES];
static uint32_t shown;
static Skeleton placed;
static Vec truth[JOINTS];
static uint32_t turns;
static uint32_t seed = 1;

typedef struct {
	SightFound found;
	uint32_t pictures;
} Run;

// What was told since `forget`, one thing after another; and which pictures, from 1, were the first and the last to have the
// player in them, and to have somebody else told of, 0 for none.
static struct {
	Run run[RUNS_MOST];
	uint32_t runs, pictures;
	uint32_t shown_first, shown_last;
	uint32_t other_first, other_last;
} told;

static void check(bool good, const char *what)
{
	passed += good;
	failed += !good;
	if (!good)
		printf("FAIL: %s\n", what);
}

// The same, and says what was measured if it is good, too.
static void tell(bool good, const char *what)
{
	check(good, what);
	if (good)
		printf("%s\n", what);
}

// 0 to 1, the same ones in every run.
static float roll(void)
{
	seed = seed * 1664525u + 1013904223u;
	return (float)(seed >> 8) / 16777216.0f;
}

static float rolled(float least, float most)
{
	return least + (most - least) * roll();
}

static float ease(float t)
{
	return t <= 0.0f ? 0.0f : t >= 1.0f ? 1.0f : t * t * (3.0f - 2.0f * t);
}

static float percent(uint32_t some, uint32_t all)
{
	return all ? 100.0f * (float)some / (float)all : 0.0f;
}

// What is told ------------------------------------------------------------------------------------------------------------

static void forget(void)
{
	memset(&told, 0, sizeof told);
}

static void note(void)
{
	told.pictures++;
	if ((told.runs == 0 || told.run[told.runs - 1].found != view.sight.found) && told.runs < RUNS_MOST)
		told.run[told.runs++] = (Run){ view.sight.found, 0 };
	told.run[told.runs - 1].pictures++;
	if (shown >= WELL_IN && told.shown_first == 0)
		told.shown_first = told.pictures;
	if (shown > 0)
		told.shown_last = told.pictures;
	if (view.sight.other && told.other_first == 0)
		told.other_first = told.pictures;
	if (view.sight.other)
		told.other_last = told.pictures;
}

// The first picture in which something was told, and in how many it was.
static uint32_t first_told(SightFound found)
{
	uint32_t before = 0;
	for (uint32_t i = 0; i < told.runs; i++) {
		if (told.run[i].found == found)
			return before + 1;
		before += told.run[i].pictures;
	}
	return NEVER;
}

static uint32_t times_told(SightFound found)
{
	uint32_t times = 0;
	for (uint32_t i = 0; i < told.runs; i++)
		times += told.run[i].found == found ? told.run[i].pictures : 0;
	return times;
}

// "nobody 12, person 40"
static const char *what_was_told(void)
{
	static char text[TEXT];
	size_t used = 0;
	text[0] = 0;
	for (uint32_t i = 0; i < told.runs; i++) {
		used = put_more(text, sizeof text, used, "%s%s %u", i > 0 ? ", " : "", sight_found_name(told.run[i].found),
			(unsigned)told.run[i].pictures);
	}
	return text;
}

// Whether nothing is told of a player: no part and no joint of theirs, no distance and no box.
static bool says_nothing(void)
{
	bool nothing = view.sight.away == 0.0f;
	for (uint32_t i = 0; i < 4; i++)
		nothing = nothing && view.sight.box[i] == 0.0f;
	for (uint32_t i = 0; i < PARTS; i++)
		nothing = nothing && view.sight.part[i] == SURE_NOT;
	for (uint32_t i = 0; i < JOINTS; i++)
		nothing = nothing && view.sight.joint[i] == SURE_NOT;
	return nothing;
}

// How many places are taken for one of the things from the first to the last (src/sight.h).
static uint32_t count_spots(uint32_t first, uint32_t last)
{
	uint32_t count = 0;
	for (uint32_t i = 0; i < OUTLINE_PLACES; i++)
		count += player.sight.spot[i] >= first && player.sight.spot[i] <= last;
	return count;
}

// Who is there ------------------------------------------------------------------------------------------------------------

static void ask(MoveId move)
{
	player_set(&player, &(PlayerTask){ .move = move, .side = LEFT, .turn = ++turns, .counting = move != MOVE_NONE,
		.sight = true });
}

static void start(void)
{
	film_start(&film);
	player_start(&player);
	memset(&view, 0, sizeof view);
	turns = 0;
	ask(MOVE_NONE);
	forget();
}

// The next picture of whoever is there, and what is true of it.
static void see(void)
{
	film.scene.seed = ++film.pictures;
	scene_see(&film.scene, &placed, mm, theirs);
	follow_joints(&placed, truth);
	shown = 0;
	for (uint32_t i = 0; i < OUTLINE_PLACES; i++)
		shown += theirs[i];
}

static void hand_over(void)
{
	player_take(&player, mm, scene_up(&film.scene), (float)PICTURE_SECONDS, &view);
	note();
}

static void run(uint32_t pictures)
{
	for (uint32_t i = 0; i < pictures; i++) {
		film_step(&film, PICTURE_SECONDS, &placed);
		see();
		hand_over();
	}
}

// Somebody in a pose of the test's own, who sways as src/film.c has everybody do, or stands like a post.
static void stand_there(const Skeleton *figure, bool sways)
{
	Scene there = film.scene;
	film.there += PICTURE_SECONDS;
	if (sways) {
		there.away += 0.012f * sinf(1.1f * (float)film.there);
		there.aside += 0.008f * sinf(0.7f * (float)film.there);
	}
	scene_place(&there, figure, &placed);
	see();
}

static void hold(const Skeleton *figure, bool sways)
{
	stand_there(figure, sways);
	hand_over();
}

// To another place of the room within so many pictures, doing what the film has them do.
static void go_to(float aside, float away, uint32_t pictures)
{
	const float aside_from = film.scene.aside;
	const float away_from = film.scene.away;
	for (uint32_t i = 1; i <= pictures; i++) {
		const float share = ease((float)i / (float)pictures);
		film.scene.aside = aside_from + (aside - aside_from) * share;
		film.scene.away = away_from + (away - away_from) * share;
		run(1);
	}
}

// Somebody else in a pose of a move's, so tall, so far off, so far to the player's right and so far turned.
static void put_other(MoveId move, float at, float tall, float away, float aside, float turned)
{
	static Skeleton other;
	Pose pose;
	Skeleton figure;
	Scene there = film.scene;
	move_pose(move, at, LEFT, &pose);
	figure_solve(&pose, &figure);
	there.tall = tall;
	there.away = away;
	there.aside = aside;
	there.turned = turned;
	scene_place(&there, &figure, &other);
	film.scene.other = &other;
	film.scene.other_tall = tall;
}

// What is true ------------------------------------------------------------------------------------------------------------

// Where a place of the picture is in the room, by where the lens really is and not by what the tracker makes of it.
static Vec in_room(uint32_t place)
{
	const Vec up = scene_up(&film.scene);
	Vec lens;
	depth_place((float)(place % DEPTH_COLUMNS), (float)(place / DEPTH_COLUMNS), (float)mm[place], &lens.x, &lens.y, &lens.z);
	return vec(lens.x, film.scene.high + vec_dot(lens, up), -vec_dot(lens, vec(0.0f, -up.z, up.y)));
}

// And where the small picture shows a place of the room, in dots from its upper left corner; false if it is behind the lens.
static bool on_picture(Vec at, float *x, float *y)
{
	const Vec up = scene_up(&film.scene);
	const Vec above = vec_scale(up, at.y - film.scene.high);
	const Vec lens = vec_along(vec(at.x, above.y, above.z), vec(0.0f, -up.z, up.y), -at.z);
	float column = 0.0f;
	float row = 0.0f;
	if (!depth_seen(lens.x, lens.y, lens.z, &column, &row))
		return false;
	*x = DEPTH_COLUMNS - 0.5f - column;
	*y = row + 0.5f;
	return true;
}

// How far a place is from the line between two others.
static float off_line(Vec at, Vec from, Vec to)
{
	const Vec along = vec_sub(to, from);
	const Vec out = vec_sub(at, from);
	const float share = vec_dot(out, along) / (vec_dot(along, along) + 1e-6f);
	return vec_length(vec_along(out, along, -fminf(fmaxf(share, 0.0f), 1.0f)));
}

// The bones of each part, and how far the skin is from them about half way along, metres on somebody of 1.75 m (src/scene.c). Of
// those that come in pairs this is the left one's.
static const struct {
	uint8_t part, from, to;
	float thick;
} bones[] = {
	{ PART_HEAD, JOINT_HEAD, JOINT_HEAD, 0.095f },
	{ PART_TRUNK, JOINT_HIPS, JOINT_CHEST, 0.110f },
	{ PART_TRUNK, JOINT_CHEST, JOINT_SHOULDER, 0.075f },
	{ PART_TRUNK, JOINT_HIPS, JOINT_HIP, 0.090f },
	{ PART_ARM, JOINT_SHOULDER, JOINT_ELBOW, 0.050f },
	{ PART_ARM, JOINT_ELBOW, JOINT_HAND, 0.035f },
	{ PART_LEG, JOINT_HIP, JOINT_KNEE, 0.070f },
	{ PART_LEG, JOINT_KNEE, JOINT_ANKLE, 0.045f },
	{ PART_LEG, JOINT_ANKLE, JOINT_TOE, 0.035f },
};

// Which part a place of the player's plainly shows, as its skin is there and no other part's bones are near. PART_NONE where that
// can't be said, as about a shoulder.
static uint32_t true_part(Vec at)
{
	static const float SKIN_MOST = 0.05f;
	static const float OTHERS_LEAST = 0.12f;
	const float size = film.scene.tall * film.scene.stout;
	float bone[PARTS];
	float skin[PARTS];
	for (uint32_t part = 0; part < PARTS; part++) {
		bone[part] = 1e9f;
		skin[part] = 1e9f;
	}
	for (uint32_t i = 0; i < sizeof bones / sizeof bones[0]; i++) {
		const uint32_t sides = bones[i].to >= JOINT_SHOULDER ? 2 : 1;
		for (uint32_t side = 0; side < sides; side++) {
			const uint32_t part = bones[i].part + (bones[i].part >= PART_ARM ? side : 0);
			const uint32_t from = bones[i].from + (bones[i].from >= JOINT_SHOULDER ? side : 0);
			const float off = off_line(at, truth[from], truth[bones[i].to + side]);
			bone[part] = fminf(bone[part], off);
			skin[part] = fminf(skin[part], off - bones[i].thick * size);
		}
	}
	uint32_t best = PART_HEAD;
	for (uint32_t part = PART_TRUNK; part < PARTS; part++)
		best = skin[part] < skin[best] ? part : best;
	bool plain = skin[best] < SKIN_MOST;
	for (uint32_t part = PART_HEAD; part < PARTS; part++)
		plain = plain && (part == best || bone[part] > OTHERS_LEAST);
	return plain ? best : PART_NONE;
}

// What the places of each part were taken for, over some pictures: how many there were, and how many were taken for that part;
// for the player's, but for no part of theirs; for another part; and not for the player's at all. Of the limbs' places, how many
// were taken for a limb of the other side, and how many for one of the other kind, an arm for a leg or a leg for an arm; and how
// many for either in the worst picture, of 100.
typedef struct {
	uint32_t places[PARTS], right[PARTS];
	uint32_t none, wrong, lost;
	uint32_t side, kind;
	float worst;
} Marks;

// Of the first so many parts only.
static void add_marks(Marks *marks, uint32_t parts)
{
	uint32_t limbs = 0;
	uint32_t mixed = 0;
	for (uint32_t place = 0; place < OUTLINE_PLACES; place++) {
		const uint32_t part = theirs[place] ? true_part(in_room(place)) : PART_NONE;
		if (part == PART_NONE || part >= parts)
			continue;
		const uint32_t spot = player.sight.spot[place];
		const uint32_t as = spot >= SPOT_PLAYER ? spot - SPOT_PLAYER : PARTS;
		marks->places[part]++;
		marks->right[part] += as == part;
		marks->none += as == PART_NONE;
		marks->lost += as == PARTS;
		marks->wrong += as != part && as != PART_NONE && as != PARTS;
		if (part < PART_ARM)
			continue;
		limbs++;
		if (as == part || as < PART_ARM || as == PARTS)
			continue;
		// Of a limb's number the lowest bit is its side, and the next one its kind.
		const uint32_t unlike = (as - PART_ARM) ^ (part - PART_ARM);
		marks->side += unlike & 1;
		marks->kind += unlike >> 1;
		mixed++;
	}
	marks->worst = fmaxf(marks->worst, percent(mixed, limbs));
}

// A line of the table, held to so many right at least, and so many limbs mixed up at most, of 100.
static void report(const char *name, const Marks *marks, float right_least, float mixed_most)
{
	static bool begun;
	char what[TEXT];
	uint32_t all = 0;
	uint32_t right = 0;
	uint32_t limbs = 0;
	for (uint32_t part = PART_HEAD; part < PARTS; part++) {
		all += marks->places[part];
		right += marks->right[part];
		limbs += part >= PART_ARM ? marks->places[part] : 0;
	}
	if (!begun) {
		printf("%-16s%8s%7s%7s%7s%7s |%7s%7s%7s |%6s%6s%6s%6s%6s%6s\n", "Of 100 places", "of", "right", "none", "wrong", "lost",
			"side", "kind", "worst", "head", "body", "l arm", "r arm", "l leg", "r leg");
	}
	begun = true;
	printf("%-16s%8u%7.1f%7.1f%7.1f%7.1f |%7.2f%7.2f%7.2f |", name, (unsigned)all, (double)percent(right, all),
		(double)percent(marks->none, all), (double)percent(marks->wrong, all), (double)percent(marks->lost, all),
		(double)percent(marks->side, limbs), (double)percent(marks->kind, limbs), (double)marks->worst);
	for (uint32_t part = PART_HEAD; part < PARTS; part++)
		printf("%6.0f", (double)percent(marks->right[part], marks->places[part]));
	printf("\n");
	(void)put(what, sizeof what, "%s: %.1f of 100 places are taken for the part they show, of %u, %u of them the limbs'", name,
		(double)percent(right, all), (unsigned)all, (unsigned)limbs);
	check(limbs > 500 && percent(right, all) >= right_least, what);
	(void)put(what, sizeof what, "%s: of 100 places of the limbs %.2f are taken for one of the other side, %.2f for one of the "
		"other kind", name, (double)percent(marks->side, limbs), (double)percent(marks->kind, limbs));
	check(percent(marks->side, limbs) <= mixed_most && percent(marks->kind, limbs) <= mixed_most, what);
}

// Colours -----------------------------------------------------------------------------------------------------------------

// Red, green and blue, 0 to 255 each.
static Vec rgb_of(uint32_t argb)
{
	return vec((float)(argb >> 16 & 0xFF), (float)(argb >> 8 & 0xFF), (float)(argb & 0xFF));
}

static float bright(uint32_t argb)
{
	return vec_dot(rgb_of(argb), vec(0.299f, 0.587f, 0.114f));
}

static uint32_t dot_of(uint32_t place)
{
	return view.sight.dots[place / DEPTH_COLUMNS * DRAW_SMALL_PITCH + (DEPTH_COLUMNS - 1 - place % DEPTH_COLUMNS)];
}

// Which limb's colour a dot has, however bright or dark it is; PART_NONE if it is none's. The cosine of the angle between a
// limb's colour and its shades is 0.9991 at least, and between it and all else in the picture 0.9944 at most.
static uint32_t limb_of(uint32_t rgb)
{
	const Vec nothing = vec(0.0f, 0.0f, 0.0f);
	const Vec way = vec_unit(rgb_of(rgb), nothing);
	for (uint32_t part = PART_ARM; part < PARTS; part++) {
		if (vec_dot(way, vec_unit(rgb_of(sight_colour(part)), nothing)) > 0.997f)
			return part;
	}
	return PART_NONE;
}

static void test_colours(void)
{
	// The legs' colours are the darkest: they are brighter than what is behind the player, who stands 1.6 m off at least, but not
	// than what stands before them.
	enum { EACH = 10, SAMPLES = (DEPTH_FARTHEST - DEPTH_NEAREST) / EACH + 1, SWELL = 500 / EACH, FAR = 1500, LEGS_FAR = 2150 };
	char what[TEXT];
	float room[SAMPLES];
	for (uint32_t i = 0; i < SAMPLES; i++)
		room[i] = bright(sight_far((float)(DEPTH_NEAREST + i * EACH)));
	// The colours swell once every 500 mm, so nothing of that is left in a mean over as much. From one mean to the next the first
	// of its places goes, and another one comes.
	float falls_least = 1e9f;
	uint32_t at = 0;
	for (uint32_t i = 0; i + SWELL < SAMPLES; i++) {
		const float falls = (room[i] - room[i + SWELL]) / SWELL;
		at = falls < falls_least ? i : at;
		falls_least = fminf(falls_least, falls);
	}
	(void)put(what, sizeof what, "the room is %.0f bright at 500 mm, %.0f at 1500 and %.0f at 6000; its mean over 500 mm falls "
		"by %.3f at least from one 10 mm to the next, at %u mm", (double)room[0], (double)room[(FAR - DEPTH_NEAREST) / EACH],
		(double)room[SAMPLES - 1], (double)falls_least, (unsigned)(DEPTH_NEAREST + at * EACH));
	tell(falls_least > 0.0f, what);

	char all[TEXT];
	size_t used = put(all, sizeof all, "brighter than the room from so many mm on:");
	uint32_t from[PARTS] = { 0 };
	for (uint32_t part = PART_HEAD; part < PARTS; part++) {
		for (uint32_t i = 0; i < SAMPLES; i++)
			from[part] = room[i] >= bright(sight_colour(part)) ? i + 1 : from[part];
		from[part] = DEPTH_NEAREST + from[part] * EACH;
		used = put_more(all, sizeof all, used, "%s %s %u", part > PART_HEAD ? "," : "", sight_part_name(part),
			(unsigned)from[part]);
	}
	printf("%s\n", all);
	for (uint32_t part = PART_HEAD; part < PARTS; part++) {
		const uint32_t most = part >= PART_LEG ? LEGS_FAR : FAR;
		(void)put(what, sizeof what, "%s, %.0f bright, is brighter than the room from %u mm on, not from %u",
			sight_part_name(part), (double)bright(sight_colour(part)), (unsigned)from[part], (unsigned)most);
		check(from[part] <= most, what);
	}

	float least = 1e9f;
	uint32_t pair[2] = { PART_NONE, PART_NONE };
	for (uint32_t i = PART_HEAD; i < PARTS; i++) {
		for (uint32_t k = i + 1; k < PARTS; k++) {
			const float apart = vec_length(vec_sub(rgb_of(sight_colour(i)), rgb_of(sight_colour(k))));
			if (apart < least) {
				least = apart;
				pair[0] = i;
				pair[1] = k;
			}
		}
	}
	(void)put(what, sizeof what, "the two parts most alike in colour are %.0f apart: %s and %s", (double)least,
		sight_part_name(pair[0]), sight_part_name(pair[1]));
	tell(least >= 60.0f, what);
	check(strcmp(sight_part_name(PART_ARM + LEFT), "Left arm") == 0 &&
		strcmp(sight_part_name(PART_LEG + RIGHT), "Right leg") == 0, "the limbs are called by their own side's name");

	bool on = sight_along(0.0f) == 0.0f && sight_along(0.5f) == 0.0f && sight_along(5.5f) == 1.0f && sight_along(9.0f) == 1.0f;
	for (uint32_t i = 5; i < 55; i++)
		on = on && sight_along((float)(i + 1) / 10.0f) > sight_along((float)i / 10.0f);
	check(on, "the bar goes from 0 at 0.5 m to 1 at 5.5 m, and only on");
}

// Drawing -----------------------------------------------------------------------------------------------------------------

// One of src/mirror.h's bones laid from one place of the picture to another, x and y of each, and what of it is to be drawn.
static bool lay(const float at[4], SightSure from, SightSure to, float line[4], SightSure *sure)
{
	enum { BONE = 4 };
	static Sight made;
	const uint32_t one = mirror_bones[BONE][0];
	const uint32_t other = mirror_bones[BONE][1];
	memset(&made, 0, sizeof made);
	made.joint[one] = from;
	made.x[one] = at[0];
	made.y[one] = at[1];
	made.joint[other] = to;
	made.x[other] = at[2];
	made.y[other] = at[3];
	return sight_bone(&made, BONE, line, sure);
}

static void test_bones(void)
{
	static const struct {
		const char *what;
		float at[4];
		bool drawn;
		float line[4];
	} cases[] = {
		{ "within the picture", { 10.0f, 10.0f, 20.0f, 30.0f }, true, { 10.0f, 10.0f, 20.0f, 30.0f } },
		{ "from far to the left", { -5000.0f, 60.0f, 80.0f, 60.0f }, true, { 0.0f, 60.0f, 80.0f, 60.0f } },
		{ "to far below", { 80.0f, 60.0f, 80.0f, 9000.0f }, true, { 80.0f, 60.0f, 80.0f, 120.0f } },
		{ "from side to side", { -100.0f, 30.0f, 260.0f, 90.0f }, true, { 0.0f, 46.6667f, 160.0f, 73.3333f } },
		{ "from corner to corner", { 240.0f, 180.0f, -80.0f, -60.0f }, true, { 160.0f, 120.0f, 0.0f, 0.0f } },
		{ "of no length", { 80.0f, 60.0f, 80.0f, 60.0f }, true, { 80.0f, 60.0f, 80.0f, 60.0f } },
		{ "of no length, beside the picture", { -3.0f, 60.0f, -3.0f, 60.0f }, false, { 0.0f } },
		{ "beside the picture", { -50.0f, 20.0f, -10.0f, 100.0f }, false, { 0.0f } },
		{ "above the picture", { 20.0f, -50.0f, 140.0f, -1.0f }, false, { 0.0f } },
		{ "past a corner of the picture", { -40.0f, 10.0f, 30.0f, -40.0f }, false, { 0.0f } },
	};
	char what[TEXT];
	for (uint32_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
		float line[4] = { 0.0f };
		SightSure sure = SURE_NOT;
		const bool drawn = lay(cases[i].at, SURE_SEEN, SURE_SEEN, line, &sure);
		bool good = drawn == cases[i].drawn;
		for (uint32_t k = 0; k < 4 && drawn; k++)
			good = good && fabsf(line[k] - cases[i].line[k]) < 0.01f;
		(void)put(what, sizeof what, "a bone %s is %s: %.2f, %.2f to %.2f, %.2f", cases[i].what, drawn ? "drawn" : "left out",
			(double)line[0], (double)line[1], (double)line[2], (double)line[3]);
		check(good, what);
	}
	float line[4] = { 0.0f };
	SightSure sure = SURE_NOT;
	const bool guessed = lay(cases[0].at, SURE_GUESSED, SURE_SEEN, line, &sure) && sure == SURE_GUESSED;
	check(guessed && !lay(cases[0].at, SURE_SEEN, SURE_NOT, line, &sure),
		"a bone is known as well as the lesser known of its joints");

	// Laid anywhere, against a thousand steps along each.
	uint32_t drawn_of = 0;
	uint32_t wrong = 0;
	for (uint32_t n = 0; n < 500; n++) {
		float at[4] = { 0.0f };
		for (uint32_t k = 0; k < 4; k++)
			at[k] = rolled(-300.0f, k % 2 ? 420.0f : 460.0f);
		const bool drawn = lay(at, SURE_SEEN, SURE_SEEN, line, &sure);
		const float step = hypotf(at[2] - at[0], at[3] - at[1]) / 1000.0f + 0.01f;
		// The first step and the last that are in the picture.
		float ends[4] = { 0.0f };
		uint32_t within = 0;
		for (uint32_t k = 0; k <= 1000; k++) {
			const float x = at[0] + (at[2] - at[0]) * (float)k / 1000.0f;
			const float y = at[1] + (at[3] - at[1]) * (float)k / 1000.0f;
			if (x < 0.0f || x > DRAW_SMALL_WIDTH || y < 0.0f || y > DRAW_SMALL_HEIGHT)
				continue;
			if (within == 0) {
				ends[0] = x;
				ends[1] = y;
			}
			ends[2] = x;
			ends[3] = y;
			within++;
		}
		bool good = drawn || within < 2;
		for (uint32_t k = 0; k < 4 && drawn; k++) {
			good = good && line[k] > -0.01f && line[k] < (k % 2 ? 120.01f : 160.01f);
			good = good && (within == 0 || fabsf(line[k] - ends[k]) < step);
		}
		if (drawn && within == 0)
			good = good && hypotf(line[2] - line[0], line[3] - line[1]) < step;
		drawn_of += drawn;
		wrong += !good;
	}
	(void)put(what, sizeof what, "of 500 bones laid anywhere %u are drawn, and %u are cut off elsewhere than at the picture's "
		"edges", (unsigned)drawn_of, (unsigned)wrong);
	tell(wrong == 0 && drawn_of > 100 && drawn_of < 450, what);
}

// How far beyond the picture's edges anything in the list reaches, pixels.
static float beyond(void)
{
	float most = 0.0f;
	for (uint32_t i = 0; i < list.corner_count + list.letter_count; i++) {
		const bool corner = i < list.corner_count;
		const float x = corner ? list.corners[i].x : list.letters[i - list.corner_count].x;
		const float y = corner ? list.corners[i].y : list.letters[i - list.corner_count].y;
		const float out = fmaxf(fmaxf(LEFT_AT - x, x - LEFT_AT - ACROSS), fmaxf(TOP_AT - y, y - TOP_AT - DOWN));
		most = isfinite(x) && isfinite(y) ? fmaxf(most, out) : 1e9f;
	}
	return most;
}

// Whether the small picture is in the list, and once: its two triangles in red, in green and in blue.
static bool has_picture(const Sight *sight)
{
	uint32_t draws = 0;
	uint32_t kinds = 0;
	bool good = list.small == sight->dots && list.letter_count == 6;
	for (uint32_t i = 0; i < list.command_count; i++) {
		const DrawCommand *const command = &list.commands[i];
		if (command->kind < DRAW_SMALL_RED)
			continue;
		draws++;
		kinds |= 1u << (command->kind - DRAW_SMALL_RED);
		good = good && command->first == 0 && command->count == 6;
	}
	return good && draws == 3 && kinds == 7;
}

static void draw(const Sight *sight)
{
	draw_start(&list);
	sight_draw(&list, sight, LEFT_AT, TOP_AT, ACROSS, THICK, 0xFF4FD8A0);
}

// With joints anywhere, and a box of any size. Where a bone runs along the picture's edge, half of its dark rim lies beyond,
// which is 2.5 px at most, and the pixel over which that fades out.
static void test_drawn_anywhere(void)
{
	static Sight made;
	char what[TEXT];
	float most = 0.0f;
	uint32_t bad = 0;
	uint32_t corners = 0;
	for (uint32_t n = 0; n < 1000; n++) {
		for (uint32_t i = 0; i < JOINTS; i++) {
			made.x[i] = rolled(-60.0f, 220.0f);
			made.y[i] = rolled(-60.0f, 180.0f);
			// One beyond the picture is never seen.
			const bool within = made.x[i] > 0.0f && made.x[i] < 160.0f && made.y[i] > 0.0f && made.y[i] < 120.0f;
			const float known = roll();
			made.joint[i] = known < 0.1f ? SURE_NOT : within && known < 0.7f ? SURE_SEEN : SURE_GUESSED;
		}
		for (uint32_t k = 0; k < 4; k++)
			made.box[k] = rolled(0.0f, k % 2 ? 120.0f : 160.0f);
		draw(&made);
		most = fmaxf(most, beyond());
		bad += list.dropped > 0 || !has_picture(&made);
		corners = list.corner_count > corners ? list.corner_count : corners;
	}
	(void)put(what, sizeof what, "bones and boxes laid anywhere are drawn up to %.2f px beyond the picture, in %u corners at "
		"most; %u lists of 1000 lack something", (double)most, (unsigned)corners, (unsigned)bad);
	tell(most <= 3.1f && bad == 0 && corners > 0, what);
}

// So near that their head and their feet are out of the picture, and half out of it at its left or its right edge. No more may be
// drawn beyond it than above.
static void test_half_out(void)
{
	enum { PICTURES = 35 };
	char what[TEXT];
	for (uint32_t side = LEFT; side <= RIGHT; side++) {
		start();
		film.scene.aside = 0.0f;
		film.scene.away = 2.2f;
		run(10);
		float most = 0.0f;
		uint32_t bad = 0;
		uint32_t with_bones = 0;
		for (uint32_t i = 1; i <= PICTURES; i++) {
			const float share = ease((float)i / 25.0f);
			film.scene.aside = (side == LEFT ? -0.62f : 0.62f) * share;
			film.scene.away = 2.2f - 0.95f * share;
			run(1);
			draw(&view.sight);
			most = fmaxf(most, beyond());
			bad += list.dropped > 0 || !has_picture(&view.sight);
			uint32_t drawn = 0;
			for (uint32_t bone = 0; bone < MIRROR_BONES; bone++) {
				float line[4];
				SightSure sure;
				drawn += sight_bone(&view.sight, bone, line, &sure);
			}
			with_bones += drawn >= 3;
		}
		float chest = 0.0f;
		float head = 0.0f;
		float foot = 0.0f;
		float unused = 0.0f;
		(void)on_picture(truth[JOINT_CHEST], &chest, &unused);
		(void)on_picture(truth[JOINT_HEAD], &unused, &head);
		(void)on_picture(truth[JOINT_ANKLE + side], &unused, &foot);
		(void)put(what, sizeof what, "half out at the %s, their chest at %.0f across, head at %.0f and foot at %.0f down: drawn "
			"up to %.2f px beyond the picture; %u lists of %u lack something, %u have three bones or more",
			side == LEFT ? "left" : "right", (double)chest, (double)head, (double)foot, (double)most, (unsigned)bad,
			(unsigned)PICTURES, (unsigned)with_bones);
		tell(most <= 3.1f && bad == 0, what);
		check(head < 0.0f && foot > 120.0f && (side == LEFT ? chest < 20.0f : chest > 140.0f) &&
			with_bones * 2 >= PICTURES, what);
	}
}

// Somebody who is seen well -----------------------------------------------------------------------------------------------

// Whoever stands still is told of in the same way for as long as they stand there, though the sensor's noise nibbles at them.
static void test_standing(void)
{
	enum { PICTURES = 300, MARKED = 5 };
	static uint8_t before[OUTLINE_PLACES];
	static Sight last;
	char what[TEXT];
	start();
	run(KNOWN);
	(void)put(what, sizeof what, "somebody who stands there: %s; %.1f m away", what_was_told(), (double)view.sight.away);
	tell(view.sight.found == SIGHT_PERSON && fabsf(view.sight.away - film.scene.away) < 0.15f, what);

	Marks marks = { .worst = 0.0f };
	float renamed = 0.0f;
	float came = 0.0f;
	float box = 0.0f;
	uint32_t found = 0;
	uint32_t other = 0;
	uint32_t away = 0;
	uint32_t parts = 0;
	uint32_t whole = 0;
	uint32_t joint[JOINTS] = { 0 };
	for (uint32_t n = 0; n < PICTURES; n++) {
		memcpy(before, player.sight.spot, sizeof before);
		last = view.sight;
		run(1);
		uint32_t own = 0;
		uint32_t named = 0;
		uint32_t moved = 0;
		for (uint32_t i = 0; i < OUTLINE_PLACES; i++) {
			const bool was = before[i] >= SPOT_PLAYER;
			const bool now = player.sight.spot[i] >= SPOT_PLAYER;
			own += now;
			named += was && now && before[i] != player.sight.spot[i];
			moved += was != now;
		}
		renamed += percent(named, own) / PICTURES;
		came += percent(moved, own) / PICTURES;
		found += view.sight.found != last.found;
		other += view.sight.other != last.other;
		away += view.sight.away != last.away;
		uint32_t seen = 0;
		for (uint32_t i = PART_HEAD; i < PARTS; i++) {
			parts += view.sight.part[i] != last.part[i];
			seen += view.sight.part[i] == SURE_SEEN;
		}
		whole += seen == PARTS - PART_HEAD;
		for (uint32_t i = 0; i < JOINTS; i++)
			joint[i] += view.sight.joint[i] != last.joint[i];
		for (uint32_t i = 0; i < 4; i++)
			box += fabsf(view.sight.box[i] - last.box[i]) / (4.0f * PICTURES);
		if (n % MARKED == 0)
			add_marks(&marks, PARTS);
	}
	uint32_t joints = 0;
	uint32_t most = 0;
	for (uint32_t i = 0; i < JOINTS; i++) {
		joints += joint[i];
		most = joint[i] > joint[most] ? i : most;
	}
	(void)put(what, sizeof what, "from picture to picture of 100 of their places %.2f change their part, and %.1f are theirs "
		"only in one of the two; a side of the box moves by %.2f dots", (double)renamed, (double)came, (double)box);
	tell(renamed <= 3.0f && came <= 10.0f && box <= 0.3f, what);
	(void)put(what, sizeof what, "changes within ten seconds: %u of what is found, %u of somebody else, %u of the distance, %u "
		"of how sure a part is, %u of how sure a joint is, %u of them the %s's", (unsigned)found, (unsigned)other, (unsigned)away,
		(unsigned)parts, (unsigned)joints, (unsigned)joint[most], follow_joint_name(most));
	tell(found == 0 && other == 0 && away <= 1 && parts <= 1 && joints <= 6, what);
	(void)put(what, sizeof what, "all six parts of somebody who stands there are seen in %u pictures of %u", (unsigned)whole,
		(unsigned)PICTURES);
	tell(whole * 100 >= PICTURES * 99, what);

	report("Standing", &marks, 85.0f, 1.0f);
	(void)put(what, sizeof what, "in the worst picture of somebody who stands there %.2f of 100 places of the limbs are taken "
		"for another limb", (double)marks.worst);
	check(marks.worst <= 1.0f, what);
	for (uint32_t part = PART_HEAD; part < PARTS; part++) {
		(void)put(what, sizeof what, "%s has enough places to go by: %u", sight_part_name(part), (unsigned)marks.places[part]);
		check(marks.places[part] >= PICTURES, what);
	}
}

static void test_exercises(void)
{
	// How many pictures it takes them to be in it, and how many are looked at; and what those are held to, of 100 places.
	static const struct {
		MoveId move;
		uint32_t over, pictures;
		float right, mixed;
	} tried[] = {
		{ MOVE_SQUAT, 39, 100, 85.0f, 2.0f },
		{ MOVE_JACKS, 39, 60, 85.0f, 2.0f },
		{ MOVE_LUNGE, 39, 100, 85.0f, 2.0f },
		{ MOVE_MARCH, 39, 60, 85.0f, 2.0f },
		{ MOVE_SIDE_PLANK, 81, 30, 85.0f, 2.0f },
	};
	char what[TEXT];
	for (uint32_t i = 0; i < sizeof tried / sizeof tried[0]; i++) {
		Marks marks = { .worst = 0.0f };
		start();
		// No limb is named before they have shown that they are alive.
		run(KNOWN);
		ask(tried[i].move);
		film_show(&film, tried[i].move, LEFT);
		run(tried[i].over);
		forget();
		uint32_t whole = 0;
		for (uint32_t n = 0; n < tried[i].pictures; n++) {
			run(1);
			uint32_t seen = 0;
			for (uint32_t part = PART_HEAD; part < PARTS; part++)
				seen += view.sight.part[part] == SURE_SEEN;
			whole += seen == PARTS - PART_HEAD;
			if (n % 2 == 0)
				add_marks(&marks, PARTS);
		}
		const char *const name = move_get(tried[i].move)->name;
		report(name, &marks, tried[i].right, tried[i].mixed);
		(void)put(what, sizeof what, "%s: %s; all six parts are seen in %u pictures of %u", name, what_was_told(),
			(unsigned)whole, (unsigned)tried[i].pictures);
		check(times_told(SIGHT_PERSON) == tried[i].pictures && whole * 100 >= tried[i].pictures * 95, what);
	}
}

// With their left hand held out to the side, that is on the picture's left, as in a mirror; and the colours, the joints and the
// box are of the same picture.
static void test_mirror(void)
{
	char what[TEXT];
	Pose pose;
	Skeleton figure;
	start();
	film.scene.aside = 0.0f;
	pose_stand(&pose);
	pose.arm[LEFT] = (Limb){ .a = vec(-1.0f, 0.0f, 0.0f), .b = vec(-1.0f, 0.0f, 0.0f) };
	figure_solve(&pose, &figure);
	for (uint32_t i = 0; i < 40; i++)
		hold(&figure, true);

	const float hand_x = view.sight.x[JOINT_HAND + LEFT];
	const float hand_y = view.sight.y[JOINT_HAND + LEFT];
	uint32_t arm[2][2] = { { 0 } };
	uint32_t strange = 0;
	float near = 1e9f;
	uint32_t across[DRAW_SMALL_WIDTH] = { 0 };
	uint32_t down[DRAW_SMALL_HEIGHT] = { 0 };
	for (uint32_t place = 0; place < OUTLINE_PLACES; place++) {
		const uint32_t x = DEPTH_COLUMNS - 1 - place % DEPTH_COLUMNS;
		const uint32_t y = place / DEPTH_COLUMNS;
		const uint32_t limb = limb_of(dot_of(place));
		const uint32_t spot = player.sight.spot[place];
		strange += limb != (spot >= SPOT_PLAYER + PART_ARM ? spot - SPOT_PLAYER : PART_NONE);
		if (limb == PART_ARM + LEFT || limb == PART_ARM + RIGHT)
			arm[limb - PART_ARM][x >= DRAW_SMALL_WIDTH / 2]++;
		if (limb == PART_ARM + LEFT)
			near = fminf(near, hypotf((float)x + 0.5f - hand_x, (float)y + 0.5f - hand_y));
		if (spot >= SPOT_PLAYER) {
			across[x]++;
			down[y]++;
		}
	}
	(void)put(what, sizeof what, "the left arm, held out, has %u dots in the picture's left half and %u in its right one, the "
		"right arm %u and %u; %u dots have the colour of another limb than their place", (unsigned)arm[LEFT][0],
		(unsigned)arm[LEFT][1], (unsigned)arm[RIGHT][0], (unsigned)arm[RIGHT][1], (unsigned)strange);
	tell(arm[LEFT][0] > 80 && arm[LEFT][1] * 50 <= arm[LEFT][0] && arm[RIGHT][1] > 40 &&
		arm[RIGHT][0] * 50 <= arm[RIGHT][1] && strange == 0, what);

	float x = 0.0f;
	float y = 0.0f;
	(void)on_picture(truth[JOINT_HAND + LEFT], &x, &y);
	const float off = hypotf(hand_x - x, hand_y - y);
	(void)put(what, sizeof what, "the hand held out is at %.1f, %.1f, %.1f dots from where it really is and %.1f from the arm's "
		"colour", (double)hand_x, (double)hand_y, (double)off, (double)near);
	tell(view.sight.joint[JOINT_HAND + LEFT] == SURE_SEEN && hand_x < 60.0f && off < 4.0f && near < 3.0f, what);

	uint32_t seen = 0;
	uint32_t worst = 0;
	float sum = 0.0f;
	float most = 0.0f;
	for (uint32_t i = 0; i < JOINTS; i++) {
		if (view.sight.joint[i] != SURE_SEEN || !on_picture(truth[i], &x, &y))
			continue;
		const float stray = hypotf(view.sight.x[i] - x, view.sight.y[i] - y);
		seen++;
		sum += stray;
		worst = stray > most ? i : worst;
		most = fmaxf(most, stray);
	}
	(void)put(what, sizeof what, "%u joints are seen, %.1f dots from where they really are, the %s %.1f", (unsigned)seen,
		(double)(sum / (float)(seen ? seen : 1)), follow_joint_name(worst), (double)most);
	tell(seen >= 12 && sum < 2.5f * (float)seen && most < 6.0f, what);

	// The first and the last column, and row, with at least two dots of theirs.
	float ends[4] = { DRAW_SMALL_WIDTH, DRAW_SMALL_HEIGHT, 0.0f, 0.0f };
	for (uint32_t i = 0; i < DRAW_SMALL_WIDTH; i++) {
		if (across[i] >= 2) {
			ends[0] = fminf(ends[0], (float)i);
			ends[2] = (float)(i + 1);
		}
	}
	for (uint32_t i = 0; i < DRAW_SMALL_HEIGHT; i++) {
		if (down[i] >= 2) {
			ends[1] = fminf(ends[1], (float)i);
			ends[3] = (float)(i + 1);
		}
	}
	const float *const box = view.sight.box;
	bool good = box[0] <= hand_x && box[1] <= hand_y && box[2] >= hand_x && box[3] >= hand_y;
	for (uint32_t i = 0; i < 4; i++)
		good = good && fabsf(box[i] - ends[i]) <= 3.0f;
	(void)put(what, sizeof what, "the box goes from %.1f, %.1f to %.1f, %.1f, their dots from %.0f, %.0f to %.0f, %.0f",
		(double)box[0], (double)box[1], (double)box[2], (double)box[3], (double)ends[0], (double)ends[1], (double)ends[2],
		(double)ends[3]);
	tell(good, what);
}

// Stories -----------------------------------------------------------------------------------------------------------------

static void test_comes_and_goes(void)
{
	char what[TEXT];
	start();
	film.scene.nobody = true;
	uint32_t marked = 0;
	uint32_t claims = 0;
	for (uint32_t i = 0; i < 60; i++) {
		run(1);
		marked += count_spots(SPOT_OTHER, SPOTS - 1);
		claims += !says_nothing();
	}
	const uint32_t on_floor = count_spots(SPOT_FLOOR, SPOT_FLOOR);
	(void)put(what, sizeof what, "an empty room: %s; %u places taken for somebody's, %u pictures that say something of a player; "
		"%u places of floor", what_was_told(), (unsigned)marked, (unsigned)claims, (unsigned)on_floor);
	tell(told.runs == 2 && told.run[0].found == SIGHT_LEARNING && told.run[1].found == SIGHT_NOBODY && marked == 0 &&
		claims == 0 && on_floor > 2000, what);

	forget();
	film.scene.nobody = false;
	film.scene.aside = 1.9f;
	film_show(&film, MOVE_MARCH, LEFT);
	go_to(0.1f, film.scene.away, 45);
	film_show(&film, MOVE_NONE, LEFT);
	run(40);
	const uint32_t person = first_told(SIGHT_PERSON);
	const uint32_t somebody = first_told(SIGHT_SOMEBODY) < person ? first_told(SIGHT_SOMEBODY) : person;
	(void)put(what, sizeof what, "somebody comes in, and is well in the picture from the %uth on: %s; %.1f m away",
		(unsigned)told.shown_first, what_was_told(), (double)view.sight.away);
	tell(told.shown_first > 0 && somebody <= told.shown_first + 30 && person <= told.shown_first + 45 &&
		view.sight.found == SIGHT_PERSON && fabsf(view.sight.away - film.scene.away) < 0.2f, what);

	forget();
	film_show(&film, MOVE_MARCH, LEFT);
	go_to(-1.9f, film.scene.away, 40);
	film.scene.nobody = true;
	run(45);
	const uint32_t left = count_spots(SPOT_OTHER, SPOTS - 1);
	(void)put(what, sizeof what, "they go, and are in the picture up to the %uth: %s; %.1f m away, a box %.0f dots wide, %u "
		"places taken for theirs", (unsigned)told.shown_last, what_was_told(), (double)view.sight.away,
		(double)(view.sight.box[2] - view.sight.box[0]), (unsigned)left);
	tell(first_told(SIGHT_NOBODY) <= told.shown_last + 45 && view.sight.found == SIGHT_NOBODY && says_nothing() && left == 0,
		what);
}

// Something covers the lens, and is taken away again.
static void test_covered(void)
{
	char what[TEXT];
	start();
	run(KNOWN);
	check(view.sight.found == SIGHT_PERSON, "a person is there before the lens is covered");
	forget();
	// Nothing is near enough to be seen.
	film.scene.reaches = 0.1f;
	run(2);
	const uint32_t held = count_spots(SPOT_ROOM, SPOTS - 1);
	run(1);
	uint32_t lit = 0;
	for (uint32_t place = 0; place < OUTLINE_PLACES; place++)
		lit += dot_of(place) != player.sight.far[SPOT_SILENT][0];
	run(32);
	const uint32_t dark = first_told(SIGHT_DARK);
	(void)put(what, sizeof what, "the lens is covered: %s; %u places are held for two pictures, and %u dots aren't dark in the "
		"third", what_was_told(), (unsigned)held, (unsigned)lit);
	tell(dark >= 8 && dark <= 12 && view.sight.found == SIGHT_DARK && held > 500 && lit == 0 && says_nothing(), what);

	forget();
	film.scene.reaches = 0.0f;
	while (told.pictures < 75 && view.sight.found != SIGHT_PERSON)
		run(1);
	(void)put(what, sizeof what, "it is uncovered: %s", what_was_told());
	tell(first_told(SIGHT_PERSON) <= 60, what);
}

static void test_somebody_else(void)
{
	enum { WALKS = 30, STANDS = 15, PASSES = WALKS + STANDS + WALKS, BESIDE = 25 };
	char what[TEXT];
	start();
	run(KNOWN);
	forget();
	// They walk past nearer to the sensor, and stop for half a second right before the player.
	uint32_t hidden = 0;
	uint32_t seen = 0;
	for (uint32_t i = 0; i < PASSES; i++) {
		const float walked = i < WALKS ? (float)i / WALKS - 1.0f :
			i < WALKS + STANDS ? 0.0f : (float)(i - WALKS - STANDS) / WALKS;
		put_other(MOVE_MARCH, fmodf((float)i / 33.0f, 1.0f), 0.97f, 1.6f, 1.7f * walked, 1.5708f);
		run(1);
		// What nothing has been seen of for so long counts as seen no more.
		if (player.outline.hidden_for > 5) {
			hidden++;
			for (uint32_t part = PART_HEAD; part < PARTS; part++)
				seen += view.sight.part[part] == SURE_SEEN;
		}
	}
	film.scene.other = NULL;
	run(40);
	bool lost = false;
	for (uint32_t i = 0; i < told.runs; i++)
		lost = lost || told.run[i].found < SIGHT_HIDDEN;
	(void)put(what, sizeof what, "somebody walks past before the player: %s; somebody else told of from the %uth picture to the "
		"%uth; much was hidden for %u pictures, and %u parts were seen in those", what_was_told(), (unsigned)told.other_first,
		(unsigned)told.other_last, (unsigned)hidden, (unsigned)seen);
	tell(times_told(SIGHT_HIDDEN) >= 5 && !lost && view.sight.found == SIGHT_PERSON && !view.sight.other && hidden >= 5 &&
		seen == 0, what);

	forget();
	put_other(MOVE_NONE, 0.0f, 0.95f, 2.9f, -0.95f, 0.0f);
	run(BESIDE);
	film.scene.other = NULL;
	run(BESIDE);
	(void)put(what, sizeof what, "somebody stands beside the player for %u pictures: %s; told of from the %uth to the %uth",
		(unsigned)BESIDE, what_was_told(), (unsigned)told.other_first, (unsigned)told.other_last);
	tell(told.other_first > 5 && told.other_first <= 15 && told.other_last > BESIDE && told.other_last <= BESIDE + 15 &&
		told.runs == 1 && view.sight.found == SIGHT_PERSON, what);
}

// What has a person's shape, stood there from the first and never moves is never told to be one, and has neither head nor arms.
static void test_thing(void)
{
	char what[TEXT];
	uint32_t named = 0;
	start();
	for (uint32_t i = 0; i < 90; i++) {
		hold(&film.now, false);
		named += count_spots(SPOT_PLAYER + PART_HEAD, SPOT_PLAYER + PARTS - 1);
	}
	(void)put(what, sizeof what, "something with a person's shape that never moves: %s; it seems to have swayed by %.1f mm, and "
		"%u places are taken for a part of a person", what_was_told(), (double)player.outline.sways, (unsigned)named);
	tell(times_told(SIGHT_PERSON) + times_told(SIGHT_SOMEBODY) == 0 && view.sight.found == SIGHT_SOMETHING && named == 0, what);
}

// How much is claimed of the player's legs: their places, their joints and how sure they are.
static uint32_t legs_claimed(void)
{
	uint32_t claims = count_spots(SPOT_PLAYER + PART_LEG, SPOT_PLAYER + PARTS - 1);
	for (uint32_t part = PART_LEG; part < PARTS; part++)
		claims += view.sight.part[part] != SURE_NOT;
	for (uint32_t joint = JOINT_KNEE; joint < JOINTS; joint++)
		claims += view.sight.joint[joint] != SURE_NOT;
	return claims;
}

// Two who sit behind a table, which hides their legs, and have been there from the first. The player waves, then the other one, too,
// and then they only sit there again.
static void test_sitting(void)
{
	enum { WAVES = 75, OTHER_WAVES = 210, REST = 300, PICTURES = 450, SOON = 60, MARKED = 5 };
	// What is higher than this is above their laps, metres.
	static const float LAPS = 0.64f;
	static bool others[OUTLINE_PLACES];
	char what[TEXT];
	Marks marks = { .worst = 0.0f };
	uint32_t before = 0;
	uint32_t legs = 0;
	uint32_t beside = 0;
	uint32_t found = 0;
	uint32_t strange = 0;
	start();
	sitters_room(&film.scene);
	film.scene.other_shown = others;
	for (uint32_t n = 0; n < PICTURES; n++) {
		Pose pose;
		Skeleton figure;
		sitters_two(&film.scene, (float)n / 30.0f, (Waves){ WAVES / 30.0f, REST / 30.0f },
			(Waves){ OTHER_WAVES / 30.0f, REST / 30.0f }, 0.0f, &pose);
		figure_solve(&pose, &figure);
		if (n == WAVES)
			forget();
		hold(&figure, false);
		before += n < WAVES && !says_nothing();
		legs += legs_claimed();
		if (n < WAVES + SOON || n % MARKED)
			continue;
		add_marks(&marks, PART_LEG);
		for (uint32_t place = 0; n >= OTHER_WAVES + SOON && place < OUTLINE_PLACES; place++) {
			const bool told_so = player.sight.spot[place] == SPOT_OTHER;
			const bool above = others[place] && in_room(place).y > LAPS;
			beside += above;
			found += above && told_so;
			strange += told_so && !others[place];
		}
	}
	(void)put(what, sizeof what, "two who sit behind a table: something is said of them in %u pictures of the %u before they move; one "
		"waves: %s; %.1f m away, not %.1f", (unsigned)before, (unsigned)WAVES, what_was_told(), (double)view.sight.away,
		(double)film.scene.away);
	tell(before == 0 && first_told(SIGHT_PERSON) <= SOON && times_told(SIGHT_PERSON) + SOON >= PICTURES - WAVES &&
		view.sight.found == SIGHT_PERSON && fabsf(view.sight.away - film.scene.away) < 0.3f, what);
	report("Sitting", &marks, 80.0f, 2.0f);
	(void)put(what, sizeof what, "of the legs that nobody can see %u things are claimed", (unsigned)legs);
	tell(legs == 0, what);
	const uint32_t from = OTHER_WAVES - WAVES;
	(void)put(what, sizeof what, "the other one waves from the %uth picture on and is told of from the %uth to the %uth, by %.0f of 100 "
		"of their places, and as many as %.0f of 100 that aren't theirs", (unsigned)from, (unsigned)told.other_first,
		(unsigned)told.other_last, (double)percent(found, beside), (double)percent(strange, beside));
	tell(told.other_first > from && told.other_first <= from + SOON && told.other_last == told.pictures &&
		percent(found, beside) >= 80.0f && percent(strange, beside) <= 10.0f, what);
}

// The left arm is out of sight from now on, and they stand as the film has them; or as `figure` does, behind whose back only the hand is
// out of sight for certain: the elbow may be told to be seen, but only where it is.
static void arm_is_guessed(const char *how, const Skeleton *figure)
{
	enum { PICTURES = 60, SOON = 45 };
	const uint32_t elbow = JOINT_ELBOW + LEFT;
	char what[TEXT];
	uint32_t last = 0;
	uint32_t others = 0;
	float astray = 0.0f;
	for (uint32_t n = 1; n <= PICTURES; n++) {
		if (figure)
			hold(figure, true);
		else
			run(1);
		const SightSure *const part = view.sight.part;
		last = (figure ? view.sight.joint[JOINT_HAND + LEFT] : part[PART_ARM + LEFT]) == SURE_SEEN ? n : last;
		float x;
		float y;
		if (n > SOON && view.sight.joint[elbow] == SURE_SEEN && on_picture(truth[elbow], &x, &y))
			astray = fmaxf(astray, hypotf(view.sight.x[elbow] - x, view.sight.y[elbow] - y));
		others += part[PART_HEAD] != SURE_SEEN || part[PART_TRUNK] != SURE_SEEN || part[PART_ARM + RIGHT] != SURE_SEEN ||
			part[PART_LEG + RIGHT] != SURE_SEEN;
	}
	uint32_t places = 0;
	for (uint32_t i = 0; i < OUTLINE_PLACES; i++)
		places += theirs[i] && true_part(in_room(i)) == PART_ARM + LEFT;
	const uint32_t taken = count_spots(SPOT_PLAYER + PART_ARM + LEFT, SPOT_PLAYER + PART_ARM + LEFT);
	(void)put(what, sizeof what, "the left %s was last told to be seen in picture %u of %u; elbow %.2f and hand %.2f seen, the elbow up to "
		"%.1f dots from where it is while it is told to be; %u places of the arm show and %u are taken for it; head, body and right side "
		"weren't all seen in %u", how, (unsigned)last, (unsigned)PICTURES, (double)player.sight.sure[elbow],
		(double)player.sight.sure[JOINT_HAND + LEFT], (double)astray, (unsigned)places, (unsigned)taken, (unsigned)others);
	tell(last <= SOON && astray < 5.5f && others <= 5 && view.sight.found == SIGHT_PERSON, what);
}

static void test_arm_hidden(void)
{
	start();
	// A door that stands open nearer than the player, and has been there from the first.
	film.scene.box[0] = (SceneBox){ vec(-1.15f, 0.0f, 2.10f), vec(-0.50f, 1.98f, 2.15f) };
	film.scene.boxes = 1;
	film.scene.aside = 0.15f;
	run(KNOWN);
	check(view.sight.part[PART_ARM + LEFT] == SURE_SEEN, "the left arm beside an open door is seen");
	go_to(-0.47f, film.scene.away, 30);
	arm_is_guessed("arm behind an open door", NULL);

	start();
	run(20);
	const Skeleton before = film.now;
	Pose pose;
	Skeleton behind;
	pose_stand(&pose);
	pose.arm[LEFT] = (Limb){ .a = vec(0.35f, -0.75f, -0.55f), .b = vec(0.60f, 0.60f, -0.15f) };
	figure_solve(&pose, &behind);
	for (uint32_t i = 1; i <= 15; i++) {
		Skeleton between;
		figure_between(&before, &behind, ease((float)i / 15.0f), &between);
		hold(&between, true);
	}
	arm_is_guessed("hand behind the back", &behind);
}

// A place that says nothing for a picture or two stays what it was, and is dark in the third.
static void test_held(void)
{
	enum { SILENT_FOR = 3 };
	char what[TEXT];
	start();
	// They sway first, as nothing is named of what has never moved. From then on all is still, and the sensor without noise.
	run(KNOWN);
	film.scene.troubles = false;
	for (uint32_t i = 0; i < 20; i++)
		hold(&film.now, false);
	// One of the wall, and one of the player's between their chest and their waist.
	float x = 0.0f;
	float y = 0.0f;
	(void)on_picture(vec_mix(truth[JOINT_CHEST], truth[JOINT_WAIST], 0.5f), &x, &y);
	const uint32_t places[2] = { 40 * DEPTH_COLUMNS + 50, (uint32_t)y * DEPTH_COLUMNS + (DEPTH_COLUMNS - 1 - (uint32_t)x) };
	const uint32_t spots[2] = { player.sight.spot[places[0]], player.sight.spot[places[1]] };
	const Vec before[2] = { rgb_of(dot_of(places[0])), rgb_of(dot_of(places[1])) };
	(void)put(what, sizeof what, "a place of the wall is taken for %u, not %u, and one of the body for %u, not %u",
		(unsigned)spots[0], (unsigned)SPOT_ROOM, (unsigned)spots[1], (unsigned)(SPOT_PLAYER + PART_TRUNK));
	check(spots[0] == SPOT_ROOM && spots[1] == SPOT_PLAYER + PART_TRUNK, what);
	const uint32_t silent = player.sight.far[SPOT_SILENT][0];
	for (uint32_t n = 1; n <= SILENT_FOR + 1; n++) {
		stand_there(&film.now, false);
		for (uint32_t i = 0; i < 2 && n <= SILENT_FOR; i++)
			mm[places[i]] = 0;
		hand_over();
		for (uint32_t i = 0; i < 2; i++) {
			const uint32_t rgb = dot_of(places[i]);
			const float apart = vec_length(vec_sub(rgb_of(rgb), before[i]));
			(void)put(what, sizeof what, "a place of the %s, silent for %u pictures and looked at in the %uth, is 0x%06X, %.1f "
				"from what it was", i ? "body" : "wall", (unsigned)SILENT_FOR, (unsigned)n, (unsigned)rgb, (double)apart);
			check(n == SILENT_FOR ? rgb == silent : apart < 8.0f && rgb != silent, what);
		}
	}
	player_set(&player, &(PlayerTask){ .move = MOVE_NONE, .turn = turns });
	hold(&film.now, false);
	const bool off = view.sight.found == SIGHT_OFF;
	ask(MOVE_NONE);
	hold(&film.now, false);
	check(off && view.sight.found != SIGHT_OFF, "the picture is made while it is wanted, and only then");
}

int main(void)
{
	test_colours();
	test_bones();
	test_drawn_anywhere();
	test_standing();
	test_exercises();
	test_mirror();
	test_comes_and_goes();
	test_covered();
	test_somebody_else();
	test_thing();
	test_sitting();
	test_arm_hidden();
	test_half_out();
	test_held();
	printf("%u passed, %u failed\n", passed, failed);
	return failed != 0;
}
