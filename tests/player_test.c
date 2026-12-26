// Tests what the coach is told of the player, src/player.c, and the picture of them, src/mirror.c, on GitHub's machine, with
// somebody drawn standing in for them (src/film.h).

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/film.h"
#include "../src/follow.h"
#include "../src/mirror.h"
#include "../src/player.h"
#include "../src/put.h"
#include "../src/scene.h"
#include "picture.h"
#include "sitters.h"

static const double PICTURE_SECONDS = 1.0 / 30.0;
// The view of src/mirror.c, from 0.17 radians above.
static const float VIEW_COS = 0.98558f;
static const float VIEW_SIN = 0.16918f;

static unsigned passed;
static unsigned failed;
static Film film;
static Player player;
static PlayerView view;
static uint16_t mm[OUTLINE_PLACES];
static Skeleton placed;
static uint32_t turns;
static DrawList list;

static void check(bool good, const char *what)
{
	passed += good;
	failed += !good;
	if (!good)
		printf("FAIL: %s\n", what);
}

static void start(void)
{
	film_start(&film);
	player_start(&player);
	turns = 0;
}

static void run(uint32_t pictures)
{
	for (uint32_t i = 0; i < pictures; i++) {
		film_next(&film, PICTURE_SECONDS, mm, &placed);
		player_take(&player, mm, scene_up(&film.scene), (float)PICTURE_SECONDS, &view);
	}
}

static void ask(MoveId move, int side, bool counting, bool anew)
{
	turns += anew;
	player_set(&player, &(PlayerTask){ .move = move, .side = side, .turn = turns, .counting = counting });
}

// How far the joints are off on average, metres.
static float joints_off(void)
{
	Vec truth[JOINTS];
	follow_joints(&placed, truth);
	float sum = 0.0f;
	for (uint32_t i = 0; i < JOINTS; i++)
		sum += vec_length(vec_sub(view.body.joint[i], truth[i]));
	return sum / JOINTS;
}

// The box around the skin that shows, in the room.
static uint32_t skin(Vec *least, Vec *most)
{
	uint32_t count = 0;
	*least = vec(1e9f, 1e9f, 1e9f);
	*most = vec(-1e9f, -1e9f, -1e9f);
	for (uint32_t i = 0; i < view.mirror.columns * view.mirror.rows; i++) {
		const MirrorPoint *const point = &view.mirror.points[i];
		if (point->solid < 255)
			continue;
		count++;
		*least = vec(fminf(least->x, point->at.x), fminf(least->y, point->at.y), fminf(least->z, point->at.z));
		*most = vec(fmaxf(most->x, point->at.x), fmaxf(most->y, point->at.y), fmaxf(most->z, point->at.z));
	}
	return count;
}

static void test_standing(void)
{
	char what[200];
	start();
	film.scene.nobody = true;
	run(60);
	check(view.stand == PLAYER_NOBODY && !view.body.found && view.mirror.columns == 0 && view.number == 60, "an empty room has nobody in it");
	film.scene.nobody = false;
	run(30);
	(void)put(what, sizeof what, "somebody who stands there is seen whole: %s, %.2f m away, joints %.3f m off", player_stand_name(view.stand),
		(double)view.away, (double)joints_off());
	check(view.stand == PLAYER_WELL && view.body.found && fabsf(view.away - 2.7f) < 0.15f && joints_off() < 0.06f, what);
	Vec least;
	Vec most;
	const uint32_t count = skin(&least, &most);
	const float top = placed.skull.y + 0.12f * film.scene.tall;
	(void)put(what, sizeof what, "their skin is where they are: %u places, %.2f to %.2f m high, %.2f to %.2f m across, their head at %.2f m",
		(unsigned)count, (double)least.y, (double)most.y, (double)least.x, (double)most.x, (double)top);
	check(count > 800 && least.y < 0.12f && least.y > -0.05f && most.y > top - 0.12f && most.y < top + 0.03f &&
		(least.x + most.x) / 2.0f > 0.0f && (least.x + most.x) / 2.0f < 0.16f && most.x - least.x > 0.35f && most.x - least.x < 0.9f, what);
	// The light comes from the upper left, and what faces the sensor is lit well.
	float light = 0.0f;
	for (uint32_t i = 0; i < view.mirror.columns * view.mirror.rows; i++)
		light += view.mirror.points[i].solid == 255 ? (float)view.mirror.points[i].light / (float)count : 0.0f;
	(void)put(what, sizeof what, "whoever faces the sensor is lit: %.0f of 255", (double)light);
	check(light > 150.0f && light < 235.0f, what);
	// Gone again: it takes a few pictures to be sure, and they fade meanwhile.
	film.scene.nobody = true;
	run(3);
	check(view.stand == PLAYER_WELL && fabsf(view.away - 2.7f) < 0.15f, "whoever isn't in a picture or two hasn't jumped onto the sensor");
	run(9);
	check(view.mirror.columns == 0 && view.stand == PLAYER_NOBODY && view.away == 0.0f, "whoever has gone leaves nothing behind");
	run(60);
	check(!view.body.found, "nor their joints");
}

// Whoever stands as still as a post for half a minute is taken for a piece of furniture; people sway, and so does somebody drawn.
static void test_standing_long(void)
{
	start();
	run(1200);
	char what[120];
	(void)put(what, sizeof what, "somebody drawn who only stands there is still seen after 40 s: %s, joints %.3f m off",
		player_stand_name(view.stand), (double)joints_off());
	check(view.stand == PLAYER_WELL && joints_off() < 0.06f, what);
}

typedef struct {
	const char *name;
	float away, aside, high, down;
	PlayerStand stand;
	// How tall they are, against somebody of 1.76 m; or 0 for as tall as in the film.
	float tall;
	bool table;
} Place;

static void test_places(void)
{
	static const Place places[] = {
		{ "2.7 m off", 2.7f, 0.0f, 0.9f, 0.01f, PLAYER_WELL, 0.0f, false },
		{ "1.3 m off", 1.3f, 0.0f, 0.9f, 0.01f, PLAYER_NEAR, 0.0f, false },
		{ "4.3 m off", 4.3f, 0.0f, 0.9f, 0.06f, PLAYER_FAR, 0.0f, false },
		{ "far to the right", 2.7f, 1.35f, 0.9f, 0.01f, PLAYER_ASIDE, 0.0f, false },
		{ "far to the left", 2.7f, -1.35f, 0.9f, 0.01f, PLAYER_ASIDE, 0.0f, false },
		{ "a sensor that looks too far down", 2.6f, 0.0f, 0.9f, 0.24f, PLAYER_LOOKS_LOW, 0.0f, false },
		{ "on a low shelf, looking down a little", 2.5f, 0.0f, 0.6f, 0.025f, PLAYER_LOOKS_LOW, 0.0f, false },
		{ "on a low shelf, looking up as it should", 2.5f, 0.0f, 0.6f, -0.11f, PLAYER_WELL, 0.0f, false },
		{ "on a low shelf, looking up, 2.1 m off", 2.1f, 0.0f, 0.6f, -0.15f, PLAYER_FEET_OUT, 1.0f, false },
		{ "on a low shelf, looking up, 1.8 m off", 1.8f, 0.0f, 0.6f, -0.13f, PLAYER_NEAR, 0.0f, false },
		{ "on a low shelf, looking down, 1.8 m off", 1.8f, 0.0f, 0.6f, 0.025f, PLAYER_HEAD_OUT, 0.0f, false },
		{ "a sensor that looks too far up", 2.6f, 0.0f, 0.9f, -0.12f, PLAYER_LOOKS_HIGH, 0.0f, false },
		{ "1.9 m off, and the sensor high up", 1.9f, 0.0f, 1.2f, 0.0f, PLAYER_FEET_OUT, 0.0f, false },
		// A step back would only take them too far away.
		{ "3.9 m off, and the sensor high up and looking up", 3.9f, 0.0f, 1.2f, -0.09f, PLAYER_LOOKS_HIGH, 0.0f, false },
		{ "behind a table that hides their legs", 2.7f, 0.0f, 0.9f, 0.01f, PLAYER_LEGS_HIDDEN, 0.0f, true },
	};
	for (uint32_t i = 0; i < sizeof places / sizeof places[0]; i++) {
		const Place *const place = &places[i];
		start();
		film.scene.away = place->away;
		film.scene.aside = place->aside;
		film.scene.high = place->high;
		film.scene.down = place->down;
		film.scene.tall = place->tall > 0.0f ? place->tall : film.scene.tall;
		film.scene.box[0] = (SceneBox){ vec(-0.9f, 0.0f, 1.9f), vec(0.9f, 0.70f, 2.2f) };
		film.scene.boxes = place->table;
		film.scene.wall = 5.0f;
		film.scene.nobody = true;
		run(30);
		film.scene.nobody = false;
		run(150);
		char what[200];
		const Outline *const outline = &player.outline;
		(void)put(what, sizeof what, "%s: %s, not %s; seen from %.2f to %.2f m, something has hidden their legs in %u pictures, floor %d",
			place->name, player_stand_name(place->stand), player_stand_name(view.stand), (double)outline->low, (double)outline->top,
			(unsigned)outline->behind_for, (int)outline->floor);
		check(view.stand == place->stand, what);
	}
}

// Whoever sits is told to be there and to sit, and is counted at nothing, however they wave.
static void test_sitting(void)
{
	enum { PICTURES = 240, WAVES = 60, SOON = 60 };
	start();
	sitters_room(&film.scene);
	ask(MOVE_JACKS, LEFT, true, true);
	uint32_t sits = 0;
	for (uint32_t n = 0; n < PICTURES; n++) {
		const float seconds = (float)n * (float)PICTURE_SECONDS;
		const Waves waves = { WAVES * (float)PICTURE_SECONDS, 60.0f };
		Pose pose;
		Skeleton figure;
		sitters_two(&film.scene, seconds, waves, waves, 0.0f, &pose);
		figure_solve(&pose, &figure);
		scene_place(&film.scene, &figure, &placed);
		film.scene.seed = n + 1;
		scene_see(&film.scene, &placed, mm, NULL);
		player_take(&player, mm, scene_up(&film.scene), (float)PICTURE_SECONDS, &view);
		sits += n >= WAVES + SOON && view.stand == PLAYER_SITS && view.body.found;
	}
	char what[160];
	(void)put(what, sizeof what, "two who sit and wave: the player sits in %u pictures of %u, and %u jumping jacks are counted", (unsigned)sits,
		(unsigned)(PICTURES - WAVES - SOON), (unsigned)view.count);
	check(sits == PICTURES - WAVES - SOON && view.count == 0, what);
}

// Whoever raises an arm out of the picture still has their head in it.
static void test_arms_up(void)
{
	static const MoveId moves[] = { MOVE_SIDE_REACH, MOVE_JACKS };
	for (uint32_t i = 0; i < sizeof moves / sizeof moves[0]; i++) {
		start();
		run(40);
		ask(moves[i], LEFT, true, true);
		film_show(&film, moves[i], LEFT);
		uint32_t beyond = 0;
		uint32_t wrong = 0;
		for (uint32_t n = 0; n < 300; n++) {
			run(1);
			uint32_t at_edge = 0;
			for (uint32_t column = 0; column < DEPTH_COLUMNS; column++)
				at_edge += player.outline.player[DEPTH_COLUMNS + column];
			beyond += at_edge >= 4;
			wrong += view.stand != PLAYER_WELL;
		}
		char what[160];
		(void)put(what, sizeof what, "%s: an arm is beyond the picture's upper edge in %u pictures of 300, the head is said to be in %u",
			move_get(moves[i])->name, (unsigned)beyond, (unsigned)wrong);
		check(beyond > 30 && wrong == 0, what);
	}
}

// Whoever is cut off at one edge or the other as they go down and up is asked one thing, not now this and now that, nor now this and now nothing.
static void test_one_hint(void)
{
	static const struct {
		MoveId move;
		float away, high, down;
	} places[] = {
		{ MOVE_SIDE_REACH, 2.4f, 0.9f, -0.105f }, { MOVE_JACKS, 2.4f, 0.9f, -0.105f }, { MOVE_LUNGE, 2.2f, 0.9f, -0.105f },
		{ MOVE_SQUAT, 1.8f, 0.6f, 0.025f }, { MOVE_SQUAT, 1.9f, 0.6f, -0.12f }, { MOVE_SQUAT, 2.0f, 1.2f, 0.10f },
		{ MOVE_SQUAT, 2.3f, 0.6f, 0.025f }, { MOVE_LUNGE, 2.0f, 0.6f, 0.025f },
	};
	for (uint32_t i = 0; i < sizeof places / sizeof places[0]; i++) {
		start();
		film.scene.away = places[i].away;
		film.scene.high = places[i].high;
		film.scene.down = places[i].down;
		film.scene.tall = 1.0f;
		run(150);
		ask(places[i].move, LEFT, true, true);
		film_show(&film, places[i].move, LEFT);
		// What is asked of them in the course of it, how often that is another thing than the last, and how often nothing any more.
		PlayerStand asked = view.stand;
		uint32_t others = 0;
		uint32_t gone = 0;
		bool well = view.stand == PLAYER_WELL;
		for (uint32_t n = 0; n < 600; n++) {
			run(1);
			gone += view.stand == PLAYER_WELL && !well;
			well = view.stand == PLAYER_WELL;
			if (well || view.stand == PLAYER_NOBODY)
				continue;
			others += asked != view.stand && asked != PLAYER_WELL;
			asked = view.stand;
		}
		char what[200];
		(void)put(what, sizeof what, "%s, %.1f m off, the lens %.1f m high: in 20 s they are asked something else %u times, and nothing any more %u times; %s at last",
			move_get(places[i].move)->name, (double)places[i].away, (double)places[i].high, (unsigned)others, (unsigned)gone, player_stand_name(asked));
		printf("%s\n", what);
		check(others <= 1 && gone <= 1, what);
	}
}

// What they were asked as they stood is taken back once it is no longer so, on the mat too, where they seem now this and now that.
static void test_no_old_hint(void)
{
	static const struct {
		MoveId move;
		float tall, away, high;
		// Whether it is their head that is out of the picture as they stand, or their feet.
		bool head;
	} places[] = {
		{ MOVE_PLANK, 1.0f, 2.4f, 0.6f, false }, { MOVE_PUSH_UP, 0.86f, 1.85f, 1.2f, true }, { MOVE_PLANK, 0.86f, 1.85f, 0.6f, true },
		{ MOVE_KNEE_PUSH_UP, 1.07f, 2.1f, 1.2f, false }, { MOVE_BICYCLE, 1.07f, 2.4f, 0.6f, true },
		// These two were asked it for 18 s on end before `asked_for` was there.
		{ MOVE_PUSH_UP, 1.0f, 2.1f, 1.2f, true }, { MOVE_PLANK, 0.86f, 1.85f, 1.2f, false },
	};
	for (uint32_t i = 0; i < sizeof places / sizeof places[0]; i++) {
		start();
		film.scene.away = places[i].away;
		film.scene.high = places[i].high;
		film.scene.tall = places[i].tall;
		// The picture's edge cuts them off by 3 degrees.
		film.scene.down = places[i].head ? 0.445f - atan2f(1.757f * places[i].tall - places[i].high, places[i].away)
			: atan2f(places[i].high, places[i].away) - 0.445f;
		run(120);
		const PlayerStand asked = view.stand;
		ask(places[i].move, LEFT, true, true);
		film_show(&film, places[i].move, LEFT);
		// For how many pictures on end they have been asked what none of them said.
		uint32_t old = 0;
		uint32_t longest = 0;
		for (uint32_t n = 0; n < 600; n++) {
			run(1);
			old = view.stand == PLAYER_WELL || player.seems == view.stand ? 0 : old + 1;
			longest = old > longest ? old : longest;
		}
		char what[200];
		(void)put(what, sizeof what, "%s, %.1f m off, the lens %.1f m high: they are asked for %u pictures at most what is no longer so; %s at first, and %s at last",
			move_get(places[i].move)->name, (double)places[i].away, (double)places[i].high, (unsigned)longest, player_stand_name(asked),
			player_stand_name(view.stand));
		printf("%s\n", what);
		check(longest <= 100, what);
	}
}

// Whoever's head is above the picture as they stand is known to be on their feet all the same: what looks like sitting on a chair afterwards,
// their head in the picture for the first time, is a wall sit or a squat.
static void test_down_from_above(void)
{
	static const struct {
		float tall, away, high, down;
	} places[] = {
		{ 0.90f, 2.10f, 0.60f, -0.04f }, { 0.97f, 1.85f, 0.60f, 0.02f }, { 1.06f, 2.10f, 0.75f, 0.0f }, { 0.90f, 1.70f, 0.55f, -0.04f },
	};
	for (uint32_t i = 0; i < sizeof places / sizeof places[0]; i++) {
		start();
		film.scene.tall = places[i].tall;
		film.scene.away = places[i].away;
		film.scene.high = places[i].high;
		film.scene.down = places[i].down;
		run(45);
		ask(MOVE_WALL_SIT, LEFT, true, true);
		film_show(&film, MOVE_WALL_SIT, LEFT);
		uint32_t sat = 0;
		for (uint32_t n = 0; n < 450; n++) {
			run(1);
			sat += view.stand == PLAYER_SITS;
		}
		char what[200];
		(void)put(what, sizeof what, "a wall sit by whoever is %.2f m tall, %.2f m off, the lens %.2f m high: held for %.1f s of 15, and in %u of 450 pictures they sit",
			1.75 * (double)places[i].tall, (double)places[i].away, (double)places[i].high, (double)view.held, (unsigned)sat);
		printf("%s\n", what);
		check(view.held > 11.0f && sat == 0, what);
	}
}

// Nor does whoever goes down to the mat from there, whose head comes into the picture for the first time then: what they do there counts.
static void test_down_to_the_mat(void)
{
	static const MoveId moves[] = { MOVE_CRUNCH, MOVE_BICYCLE, MOVE_BRIDGE, MOVE_WALL_SIT };
	for (uint32_t i = 0; i < sizeof moves / sizeof moves[0]; i++) {
		start();
		film.scene.away = 2.1f;
		film.scene.high = 0.6f;
		film.scene.down = 0.0f;
		film.scene.tall = 1.0f;
		run(90);
		ask(moves[i], LEFT, true, true);
		film_show(&film, moves[i], LEFT);
		uint32_t sits = 0;
		for (uint32_t n = 0; n < 600; n++) {
			run(1);
			sits += player.outline.sits;
		}
		const float reps = film_reps(&film);
		char what[200];
		(void)put(what, sizeof what, "%s, the head out of the picture before: they are taken to sit in %u pictures of 600; %u counted of %.1f, held for %.1f s",
			move_get(moves[i])->name, (unsigned)sits, (unsigned)view.count, (double)reps, (double)view.held);
		printf("%s\n", what);
		check(sits == 0 && (view.counts ? (float)view.count > 0.7f * reps - 1.0f : view.held > 14.0f), what);
	}
}

// How many were counted, and how many there were.
static bool counts(const char *what, uint32_t least, uint32_t most)
{
	char text[160];
	(void)put(text, sizeof text, "%s: %u counted of %.1f", what, (unsigned)view.count, (double)film_reps(&film));
	check(view.count >= least && view.count <= most, text);
	return view.count >= least && view.count <= most;
}

static void test_counting(void)
{
	start();
	run(40);
	ask(MOVE_SQUAT, LEFT, false, false);
	film_show(&film, MOVE_SQUAT, LEFT);
	run(30);
	ask(MOVE_SQUAT, LEFT, true, true);
	check(view.count == 0, "nothing is counted before it is asked for");
	const float once = move_get(MOVE_SQUAT)->seconds / (float)move_get(MOVE_SQUAT)->reps;
	run((uint32_t)(5.0f * once * 30.0f) + 24);
	check(view.counts && view.turn == turns, "squats are there to be counted");
	const uint32_t reps = (uint32_t)film_reps(&film);
	(void)counts("squats", reps - (reps > 0), reps + 1);
	// A rest, with the next move in sight: what was counted stays, and goes no higher.
	const uint32_t before = view.count;
	ask(MOVE_LUNGE, LEFT, false, false);
	run(60);
	check(view.count == before, "a rest counts nothing, and loses nothing");
	film_show(&film, MOVE_NONE, LEFT);
	run(40);
	ask(MOVE_JACKS, LEFT, true, true);
	run(2);
	check(view.count == 0 && view.turn == turns, "another go begins at nothing");
	film_show(&film, MOVE_JACKS, LEFT);
	run(200);
	const uint32_t jacks = (uint32_t)film_reps(&film);
	(void)counts("jumping jacks", jacks - (jacks > 0), jacks + 1);
	ask(MOVE_PLANK, LEFT, true, true);
	run(5);
	check(!view.counts && view.count == 0, "a plank has nothing to count");
}

// The sensor's motor, or somebody's hand, tilts it.
static void test_moved(void)
{
	start();
	film.scene.down = 0.04f;
	film.scene.nobody = true;
	run(30);
	film.scene.nobody = false;
	run(40);
	// Upwards, by some six degrees: they are all in its sight before and after.
	for (uint32_t i = 0; i < 20; i++) {
		film.scene.down -= 0.0055f;
		run(1);
	}
	run(90);
	char what[160];
	(void)put(what, sizeof what, "a sensor that has been tilted finds its floor again: %.3f m high, not %.3f m; joints %.3f m off",
		(double)player.outline.high, (double)film.scene.high, (double)joints_off());
	// Where the lens is above it is far from what it sees of the floor now, so that is known less well than the player's feet.
	check(player.outline.floor == FLOOR_SEEN && fabsf(player.outline.high - film.scene.high) < 0.06f && view.body.found && joints_off() < 0.05f, what);
	// A landing shakes it for a moment only.
	const uint32_t learnt = player.outline.pictures;
	for (uint32_t i = 0; i < 6; i++) {
		film_next(&film, PICTURE_SECONDS, mm, &placed);
		const Vec up = scene_up(&film.scene);
		player_take(&player, mm, vec(up.x, up.y + (i % 2 ? 0.3f : -0.3f), up.z + (i % 2 ? -0.2f : 0.2f)), (float)PICTURE_SECONDS, &view);
	}
	run(60);
	check(player.outline.pictures == learnt + 66, "a landing isn't taken for a move of the sensor");
}

// The accelerometer of a sensor that nobody touches wavers all the same: smoothed, the console's does by a fifth of a degree, and the first reading may
// be as far off as any. The room isn't forgotten for that; but it is once somebody has nudged the sensor by half a degree.
static void test_wavers(void)
{
	enum { BEFORE = 900, AFTER = 240 };
	static const float DEGREE = 3.14159265f / 180.0f;
	start();
	film.scene.high = 0.6f;
	film.scene.down = 0.0f;
	film.scene.away = 2.4f;
	uint32_t before = 0;
	for (uint32_t i = 0; i < BEFORE + AFTER; i++) {
		film.scene.down = i < BEFORE ? 0.0f : 0.5f * DEGREE;
		film_next(&film, PICTURE_SECONDS, mm, &placed);
		Scene told = film.scene;
		told.down += DEGREE * (i ? -0.20f * sinf(1.3f * (float)i * (float)PICTURE_SECONDS) : 0.26f);
		player_take(&player, mm, scene_up(&told), (float)PICTURE_SECONDS, &view);
		before = i + 1 == BEFORE ? player.outline.pictures : before;
	}
	char what[200];
	(void)put(what, sizeof what, "a sensor that nobody touches: its room has been known for %u pictures of %d; and for %u of the %d since it was nudged", (unsigned)before,
		(int)BEFORE, (unsigned)player.outline.pictures, (int)AFTER);
	printf("%s\n", what);
	check(before == BEFORE && player.outline.pictures < AFTER, what);
}

// Whoever only tilts the sensor leaves it as high as it was; whoever has it in their hands for longer may put it elsewhere.
static void test_tilted_or_carried(void)
{
	static const struct {
		const char *what;
		float seconds;
		bool kept;
	} moves[] = { { "tilted in one go", 0.6f, true }, { "tilted slowly", 1.6f, true }, { "in somebody's hands for 4 s", 4.0f, false } };
	for (uint32_t i = 0; i < sizeof moves / sizeof moves[0]; i++) {
		start();
		film.scene.down = -0.02f;
		film.scene.high = 0.7f;
		film.scene.away = 2.4f;
		run(60);
		const bool seen = player.outline.floor == FLOOR_SEEN;
		// Upwards, until there is no floor in sight, nor their feet.
		bool kept = false;
		for (uint32_t n = 0; n < 240; n++) {
			const float t = fminf((float)n * (float)PICTURE_SECONDS / moves[i].seconds, 1.0f);
			film.scene.down = -0.02f - 0.24f * t * t * (3.0f - 2.0f * t);
			run(1);
			kept = kept || player.outline.floor == FLOOR_KEPT;
		}
		char what[200];
		(void)put(what, sizeof what, "a sensor %s is held to be as high as it was%s: %.2f m, not %.2f", moves[i].what, moves[i].kept ? "" : " no longer",
			(double)player.outline.high, (double)film.scene.high);
		// While it is carried slowly the floor may be in sight until it is no longer held to be a tilt.
		check(seen && (kept || !moves[i].kept) && (player.outline.floor == FLOOR_KEPT) == moves[i].kept &&
			fabsf(player.outline.high - film.scene.high) < (moves[i].kept ? 0.05f : 0.15f), what);
	}
}

// Raising the right hand raises the one on the right, as in a mirror; and what is drawn fits the list.
// Whoever has started the app at the television goes back to their place with their back to the sensor, and turns round to it then: from a
// second after that on they face it, and their left hand is their left one.
static void test_from_the_television(void)
{
	static const struct {
		float speed, turns_for, way;
		uint32_t wears;
	} comes[] = { { 0.7f, 0.6f, 1.0f, 0 }, { 1.2f, 0.6f, -1.0f, 0 }, { 0.7f, 1.2f, -1.0f, 3 }, { 1.2f, 1.2f, 1.0f, 5 } };
	for (uint32_t i = 0; i < sizeof comes / sizeof comes[0]; i++) {
		start();
		film.scene.tall = 1.0f;
		film.scene.high = 0.60f;
		film.scene.down = -0.05f;
		film.scene.aside = -0.1f;
		film.scene.troubles = true;
		if (comes[i].wears)
			scene_dress(&film.scene, comes[i].wears);
		ask(MOVE_NONE, LEFT, false, true);
		const float there = 1.0f + 1.4f / comes[i].speed;
		const float round = there + comes[i].turns_for;
		uint32_t pictures = 0, facing = 0, right = 0;
		for (float now = 0.0f; now < round + 5.0f; now += (float)PICTURE_SECONDS) {
			film.scene.nobody = now < 1.0f;
			film.scene.away = 1.0f + 1.4f * fminf(fmaxf((now - 1.0f) / (there - 1.0f), 0.0f), 1.0f);
			film.faces = comes[i].way * 3.14159265f * (1.0f - fminf(fmaxf((now - there) / (round - there), 0.0f), 1.0f));
			run(1);
			if (now < round + 1.0f)
				continue;
			pictures++;
			facing += view.side == PLAYER_FRONT;
			right += view.body.found && view.body.joint[JOINT_SHOULDER + RIGHT].x > view.body.joint[JOINT_SHOULDER + LEFT].x;
		}
		char text[160];
		(void)put(text, sizeof text, "whoever comes from the television and turns round faces it: %u of %u pictures, left is left in %u",
			(unsigned)facing, (unsigned)pictures, (unsigned)right);
		check(facing * 100 >= pictures * 95 && right * 100 >= pictures * 95, text);
	}
}

// Which side of them the sensor sees is told as they are found to face, also of whoever turns their back by way of their right side.
static void test_sides(void)
{
	static const float PI = 3.14159265f;
	uint32_t pictures = 0;
	uint32_t other = 0;
	for (uint32_t i = 0; i < 12; i++) {
		start();
		film.scene.tall = 1.0f;
		film.scene.high = 0.6f;
		film.scene.down = 0.0f;
		film.scene.away = 2.0f;
		film.scene.aside = 0.0f;
		film.scene.wall = 3.4f;
		film.scene.troubles = true;
		if (i % 6)
			scene_dress(&film.scene, i % 6);
		run(60);
		const float to = i < 6 ? 2.79f : 3.0f;
		for (uint32_t turn = 0; turn < 2; turn++) {
			const float from = film.faces;
			const float goes = (turn ? -to : -0.5f * PI) - from;
			for (uint32_t n = 1; n <= 24; n++) {
				film.faces = from + goes * (float)n / 24.0f;
				run(1);
			}
			run(60);
		}
		uint32_t wrong = 0;
		for (uint32_t n = 0; n < 60; n++) {
			run(1);
			const float apart = remainderf(view.body.turned - (float)((int)view.side - PLAYER_FRONT) * PI / 2.0f, 2.0f * PI);
			wrong += view.side == PLAYER_ANY_SIDE || fabsf(apart) > PI / 3.0f + 0.05f;
		}
		printf("SIDES %u: turned to %.0f, found at %.0f, side %d, wrong in %u\n", (unsigned)i, (double)(film.faces * 180.0f / PI),
			(double)(view.body.turned * 180.0f / PI), (int)view.side, (unsigned)wrong);
		other += wrong;
		pictures += 60;
	}
	char what[200];
	(void)put(what, sizeof what, "whoever has turned their back by way of their right side is told to be seen from another side than they are found to face in %u pictures of %u",
		(unsigned)other, (unsigned)pictures);
	printf("%s\n", what);
	check(other * 20 < pictures, what);
}

// Whoever stands so near that their head is over the picture's upper edge comes into it as they bend their knees. They don't sit then, nor once
// they are up again, not even with a stool before them that hides their legs; and what they do is counted.
static void test_head_out(void)
{
	static const struct {
		MoveId move;
		float away, down, tall;
		bool stool;
	} places[] = {
		{ MOVE_WALL_SIT, 1.5f, 0.0f, 1.0f, false }, { MOVE_WALL_SIT, 1.7f, 0.0f, 1.0f, false }, { MOVE_WALL_SIT, 1.9f, 0.0f, 1.0f, false },
		{ MOVE_WALL_SIT, 2.1f, 0.0f, 1.0f, false }, { MOVE_WALL_SIT, 1.5f, -0.105f, 1.0f, false }, { MOVE_SQUAT, 1.4f, -0.105f, 1.0f, false },
		{ MOVE_SQUAT, 1.7f, 0.0f, 1.0f, false }, { MOVE_WALL_SIT, 1.85f, 0.022f, 0.94f, true }, { MOVE_WALL_SIT, 1.95f, 0.0f, 0.94f, true },
	};
	for (uint32_t i = 0; i < sizeof places / sizeof places[0]; i++) {
		start();
		film.scene.tall = places[i].tall;
		film.scene.high = 0.6f;
		film.scene.down = places[i].down;
		film.scene.away = places[i].away;
		film.scene.aside = 0.0f;
		film.scene.wall = places[i].away + 0.8f;
		if (places[i].stool) {
			// It was there before they came.
			film.scene.box[film.scene.boxes++] = (SceneBox){ vec(-0.47f, 0.0f, places[i].away - 1.0f), vec(0.63f, 0.56f, places[i].away - 0.62f) };
			film.scene.nobody = true;
			run(30);
			film.scene.nobody = false;
		}
		run(60);
		ask(places[i].move, LEFT, true, true);
		film_show(&film, places[i].move, LEFT);
		uint32_t sits = 0;
		for (uint32_t n = 0; n < 300; n++) {
			run(1);
			sits += player.outline.sits;
		}
		const float held = view.held;
		ask(MOVE_ARM_CIRCLES, LEFT, true, true);
		film_show(&film, MOVE_ARM_CIRCLES, LEFT);
		for (uint32_t n = 0; n < 240; n++) {
			run(1);
			sits += view.stand == PLAYER_SITS;
		}
		char what[200];
		(void)put(what, sizeof what, "%s, %.2f m off, the head out of the picture%s: held to sit in %u pictures of 540; %.1f s of the first held, %.1f of the next",
			move_get(places[i].move)->name, (double)places[i].away, places[i].stool ? ", behind a stool" : "", (unsigned)sits, (double)held,
			(double)view.held);
		printf("%s\n", what);
		check(sits == 0 && (places[i].move != MOVE_WALL_SIT || held > 6.0f), what);
	}
}

// Where a wall right behind them leaves nothing of the floor in the picture, nor their feet, the figure tells how high the lens is if their head isn't in
// it either, or they are small; and squats are counted. It does so again once the room has been forgotten: what it stood on before says nothing then.
static void test_no_floor(void)
{
	static const struct {
		float away, tall, high;
	} places[] = { { 1.4f, 1.0f, 0.6f }, { 1.5f, 1.0f, 0.6f }, { 1.6f, 1.0f, 0.6f }, { 1.4f, 0.92f, 0.6f }, { 1.6f, 1.06f, 0.6f },
		{ 1.7f, 0.80f, 0.6f }, { 1.4f, 1.0f, 0.7f } };
	for (uint32_t i = 0; i < sizeof places / sizeof places[0]; i++) {
		start();
		film.scene.tall = places[i].tall;
		film.scene.high = places[i].high;
		film.scene.down = -0.105f;
		film.scene.away = places[i].away;
		film.scene.aside = 0.0f;
		film.scene.wall = places[i].away + 0.45f;
		run(90);
		const float high = player.outline.high;
		const FloorKnown floor = player.outline.floor;
		player_forget_room(&player);
		run(60);
		const float again = player.outline.high;
		ask(MOVE_SQUAT, LEFT, true, true);
		film_show(&film, MOVE_SQUAT, LEFT);
		const float once = move_get(MOVE_SQUAT)->seconds / (float)move_get(MOVE_SQUAT)->reps;
		run((uint32_t)(5.0f * once * 30.0f) + 24);
		const uint32_t reps = (uint32_t)film_reps(&film);
		char what[200];
		(void)put(what, sizeof what, "%.1f m off, %.2f m tall, neither the floor nor their feet in the picture: the lens is held to be %.2f m high, not %.2f, by way %d, and %.2f m after another look; %u squats of %u",
			(double)places[i].away, (double)(1.757f * places[i].tall), (double)high, (double)film.scene.high, (int)floor, (double)again, (unsigned)view.count,
			(unsigned)reps);
		printf("%s\n", what);
		check(fabsf(high - film.scene.high) < 0.12f && fabsf(again - high) < 0.05f && view.count + 1 >= reps && view.count <= reps + 1, what);
	}
}

// Whoever has stood so near from the first picture on that its upper edge cuts them off lower than anybody's head is seen there all the same. Also
// in a skirt before a sensor that looks up, where their shins are a piece by themselves, if they show at all.
static void test_near_at_first(void)
{
	static const MoveId moves[] = { MOVE_TWIST, MOVE_BOXING, MOVE_CHEST };
	uint32_t known = 0;
	uint32_t all = 0;
	for (uint32_t i = 0; i < 27; i++) {
		const bool skirt = i >= 18;
		start();
		film.scene.tall = skirt ? 0.95f + 0.05f * (float)(i % 3) : 1.0f;
		film.scene.high = 0.6f;
		film.scene.down = skirt ? -0.105f : 0.0f;
		film.scene.away = 1.35f + 0.05f * (float)(i / 3 % 3);
		film.scene.aside = 0.0f;
		film.scene.wall = film.scene.away + 0.45f;
		film.scene.troubles = true;
		if (skirt) {
			film.scene.own = true;
			film.scene.wears = (SceneClothes){ .top = 0.45f, .top_loose = 0.02f, .sleeve = 0.30f, .sleeve_loose = 0.02f, .skirt = 0.62f,
				.skirt_loose = 0.04f, .skirt_flare = 0.12f, .stuff = 0.004f, .folds = 0.018f, .fingers = 0.06f };
		} else {
			if (i >= 9)
				scene_dress(&film.scene, 3);
			film_show(&film, moves[i % 3], LEFT);
		}
		run(60);
		printf("NEAR %u: %s at %.2f m, %s\n", (unsigned)i, skirt ? "stands in a skirt" : move_get(moves[i % 3])->name, (double)film.scene.away,
			view.known ? "seen" : "NOT SEEN");
		known += view.known;
		all++;
	}
	char what[160];
	(void)put(what, sizeof what, "of %u who have stood 1.35 to 1.45 m off from the first picture on, their heads out of it, %u are seen", (unsigned)all, (unsigned)known);
	printf("%s\n", what);
	check(known == all, what);
}

// A sofa stands right behind them from the first picture on, so that it is taken for a part of them: they are followed all the same.
static void test_sofa_behind(void)
{
	static const struct {
		float away, down;
		uint32_t clothes;
		float tall;
	} places[] = { { 2.2f, 0.0f, 0, 1.0f }, { 2.2f, -0.105f, 0, 1.0f }, { 2.1f, 0.0f, 1, 1.0f }, { 2.3f, -0.105f, 2, 1.0f }, { 2.2f, 0.0f, 3, 1.0f },
		// The sofa's seat is as high as the knees of these.
		{ 2.2f, 0.0f, 9, 0.80f }, { 2.2f, -0.105f, 9, 0.80f } };
	for (uint32_t i = 0; i < sizeof places / sizeof places[0]; i++) {
		start();
		film.scene.tall = places[i].tall;
		film.scene.high = 0.6f;
		film.scene.down = places[i].down;
		film.scene.away = places[i].away;
		film.scene.aside = 0.0f;
		film.scene.wall = places[i].away + 1.0f;
		film.scene.sofa = true;
		if (places[i].clothes)
			scene_dress(&film.scene, places[i].clothes);
		run(60);
		ask(MOVE_SQUAT, LEFT, true, true);
		film_show(&film, MOVE_SQUAT, LEFT);
		uint32_t known = 0;
		for (uint32_t n = 0; n < 300; n++) {
			run(1);
			known += view.known;
		}
		// One counts as they come up from it, a little before it is over.
		const uint32_t reps = (uint32_t)(film_reps(&film) + 0.2f);
		char what[200];
		(void)put(what, sizeof what, "%.2f m tall, %.1f m off, a sofa right behind them: known in %u pictures of 300; %u squats of %u",
			(double)(places[i].tall * 1.75f), (double)places[i].away, (unsigned)known, (unsigned)view.count, (unsigned)reps);
		printf("%s\n", what);
		check(known >= 290 && view.count + 1 >= reps && view.count <= reps, what);
	}
}

static void test_drawn(void)
{
	start();
	film_show(&film, MOVE_SIDE_REACH, RIGHT);
	run(150);
	Vec truth[JOINTS];
	follow_joints(&placed, truth);
	const uint32_t high = truth[JOINT_HAND + 1].y > truth[JOINT_HAND].y ? JOINT_HAND + 1 : JOINT_HAND;
	check(fabsf(truth[JOINT_HAND].y - truth[JOINT_HAND + 1].y) > 0.5f && view.body.joint[high].y > 1.6f, "the hand that is up is found up");
	const MirrorView at = { .x = 640.0f, .y = 600.0f, .scale = 200.0f, .centre = { film.scene.aside, 0.0f, -film.scene.away } };
	draw_start(&list);
	mirror_draw(&list, &view.mirror, &at, 0xFFB0C0D0, 9000);
	const uint32_t fine = list.corner_count;
	float x0 = 1e9f;
	float x1 = -1e9f;
	float y0 = 1e9f;
	float y1 = -1e9f;
	for (uint32_t i = 0; i < list.corner_count; i++) {
		x0 = fminf(x0, list.corners[i].x);
		x1 = fmaxf(x1, list.corners[i].x);
		y0 = fminf(y0, list.corners[i].y);
		y1 = fmaxf(y1, list.corners[i].y);
	}
	char what[200];
	(void)put(what, sizeof what, "they are drawn where they stand: %u corners from %.0f, %.0f to %.0f, %.0f", (unsigned)fine, (double)x0,
		(double)y0, (double)x1, (double)y1);
	check(list.dropped == 0 && fine > 6000 && fine < 27000 && x0 > 400.0f && x1 < 880.0f && y0 > 120.0f && y1 < 660.0f, what);
	draw_start(&list);
	mirror_draw(&list, &view.mirror, &at, 0xFFB0C0D0, 2000);
	(void)put(what, sizeof what, "they are drawn more coarsely where there is less room: %u corners", (unsigned)list.corner_count);
	check(list.corner_count < 6600 && list.corner_count > 1000, what);
	mirror_draw_shadow(&list, &view.body, &at);
	mirror_draw_bones(&list, &view.body, &at, 4.0f, 0xFFFFFFFF);
	check(list.dropped == 0, "their joints and their shadow find room");
	// Whoever comes so near that they fill the picture still fits.
	start();
	film.scene.away = 1.0f;
	run(20);
	draw_start(&list);
	mirror_draw(&list, &view.mirror, &at, 0xFFB0C0D0, 9000);
	(void)put(what, sizeof what, "somebody very near fits the list: %u corners", (unsigned)list.corner_count);
	check(list.dropped == 0 && list.corner_count < 33000, what);
}

// The skin as the coach's screens draw it, on black.
static void paint(float scale, Picture *picture)
{
	const MirrorView at = { .x = 640.0f, .y = 600.0f, .scale = scale, .centre = { film.scene.aside, 0.0f, -film.scene.away } };
	draw_start(&list);
	mirror_draw(&list, &view.mirror, &at, 0xFFD0D0D0, 7000);
	picture_clear(picture, 0xFF000000);
	picture_draw(picture, &list);
}

// Somebody who stands still is drawn still, however much the sensor's noise nibbles at them.
static void test_still(void)
{
	enum { PICTURES = 60 };
	static const struct { float away, scale; } cases[] = { { 2.1f, 190.0f }, { 2.4f, 164.0f }, { 2.7f, 164.0f } };
	static Picture pictures[2];
	for (uint32_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
		start();
		film.scene.away = cases[i].away;
		run(60);
		double changed = 0.0;
		for (uint32_t n = 0; n <= PICTURES; n++) {
			run(1);
			// In one light, so that only their outline can change.
			for (uint32_t place = 0; place < view.mirror.columns * view.mirror.rows; place++)
				view.mirror.points[place].light = 200;
			paint(cases[i].scale, &pictures[n % 2]);
			for (uint32_t y = 0; n > 0 && y < DRAW_HEIGHT; y++) {
				for (uint32_t x = 0; x < DRAW_WIDTH; x++)
					changed += abs((int)pictures[0].pixels[y][x][0] - (int)pictures[1].pixels[y][x][0]) / 208.0 / PICTURES;
			}
		}
		char what[160];
		(void)put(what, sizeof what, "somebody still, %.1f m off: %.0f pixels change from one picture to the next", (double)cases[i].away, changed);
		printf("%s\n", what);
		// Two pictures drawn on grids of different widths, one with the other, came to 880 at 2.1 m and 500 at 2.4.
		check(changed < 470.0, what);
	}
}

// Triangles by how bright they are, which is how near.
static int nearer_last(const void *one, const void *other)
{
	const DrawCorner *const a = one;
	const DrawCorner *const b = other;
	int sum = 0;
	for (uint32_t i = 0; i < 3; i++)
		sum += (int)(a[i].argb & 0xFF) - (int)(b[i].argb & 0xFF);
	return sum;
}

// Whatever is nearer to whoever looks is drawn over what is behind it: a hand over the chest.
static void test_in_front(void)
{
	static const MoveId moves[] = { MOVE_SQUAT, MOVE_BOXING, MOVE_PUSH_UP };
	static Picture drawn;
	static Picture sorted;
	for (uint32_t i = 0; i < sizeof moves / sizeof moves[0]; i++) {
		start();
		run(40);
		film_show(&film, moves[i], LEFT);
		run(30);
		float worst = 0.0f;
		for (uint32_t n = 0; n < 30; n++) {
			run(4);
			float least = 1e9f;
			float most = -1e9f;
			const uint32_t places = view.mirror.columns * view.mirror.rows;
			for (uint32_t place = 0; place < places; place++) {
				const MirrorPoint *const point = &view.mirror.points[place];
				const float near = point->at.z * VIEW_COS + point->at.y * VIEW_SIN;
				least = point->solid ? fminf(least, near) : least;
				most = point->solid ? fmaxf(most, near) : most;
			}
			// The nearer, the brighter.
			for (uint32_t place = 0; place < places; place++) {
				MirrorPoint *const point = &view.mirror.points[place];
				const float near = point->at.z * VIEW_COS + point->at.y * VIEW_SIN;
				point->light = (uint8_t)(fminf(fmaxf((near - least) / (most - least), 0.0f), 1.0f) * 255.0f);
			}
			paint(164.0f, &drawn);
			qsort(list.corners, list.corner_count / 3, 3 * sizeof list.corners[0], nearer_last);
			picture_clear(&sorted, 0xFF000000);
			picture_draw(&sorted, &list);
			// 5 cm nearer is brighter by so much.
			const int step = (int)(0.92f * 208.0f * 0.05f / (most - least)) + 1;
			uint32_t shown = 0;
			uint32_t hidden = 0;
			for (uint32_t y = 0; y < DRAW_HEIGHT; y++) {
				for (uint32_t x = 0; x < DRAW_WIDTH; x++) {
					shown += sorted.pixels[y][x][0] > 0;
					hidden += (int)drawn.pixels[y][x][0] + step < (int)sorted.pixels[y][x][0];
				}
			}
			worst = fmaxf(worst, shown ? (float)hidden / (float)shown : 1.0f);
		}
		char what[160];
		(void)put(what, sizeof what, "%s: at worst %.2f%% of the skin has something farther off painted over it", move_get(moves[i])->name,
			(double)worst * 100.0);
		printf("%s\n", what);
		check(worst < 0.005f, what);
	}
}

int main(void)
{
	test_standing();
	test_standing_long();
	test_places();
	test_sitting();
	test_arms_up();
	test_one_hint();
	test_no_old_hint();
	test_down_from_above();
	test_down_to_the_mat();
	test_counting();
	test_moved();
	test_wavers();
	test_tilted_or_carried();
	test_from_the_television();
	test_sides();
	test_head_out();
	test_no_floor();
	test_near_at_first();
	test_sofa_behind();
	test_drawn();
	test_still();
	test_in_front();
	printf("%u passed, %u failed\n", passed, failed);
	return failed != 0;
}
