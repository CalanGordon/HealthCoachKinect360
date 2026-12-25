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
} Place;

static void test_places(void)
{
	static const Place places[] = {
		{ "2.7 m off", 2.7f, 0.0f, 0.9f, 0.01f, PLAYER_WELL, 0.0f },
		{ "1.3 m off", 1.3f, 0.0f, 0.9f, 0.01f, PLAYER_NEAR, 0.0f },
		{ "4.3 m off", 4.3f, 0.0f, 0.9f, 0.06f, PLAYER_FAR, 0.0f },
		{ "far to the right", 2.7f, 1.35f, 0.9f, 0.01f, PLAYER_ASIDE, 0.0f },
		{ "far to the left", 2.7f, -1.35f, 0.9f, 0.01f, PLAYER_ASIDE, 0.0f },
		{ "a sensor that looks too far down", 2.6f, 0.0f, 0.9f, 0.24f, PLAYER_LOOKS_LOW, 0.0f },
		{ "on a low shelf, looking down a little", 2.5f, 0.0f, 0.6f, 0.025f, PLAYER_LOOKS_LOW, 0.0f },
		{ "on a low shelf, looking up as it should", 2.5f, 0.0f, 0.6f, -0.11f, PLAYER_WELL, 0.0f },
		{ "on a low shelf, looking up, 2.1 m off", 2.1f, 0.0f, 0.6f, -0.15f, PLAYER_FEET_OUT, 1.0f },
		{ "on a low shelf, looking up, 1.8 m off", 1.8f, 0.0f, 0.6f, -0.13f, PLAYER_NEAR, 0.0f },
		{ "on a low shelf, looking down, 1.8 m off", 1.8f, 0.0f, 0.6f, 0.025f, PLAYER_HEAD_OUT, 0.0f },
		{ "a sensor that looks too far up", 2.6f, 0.0f, 0.9f, -0.12f, PLAYER_LOOKS_HIGH, 0.0f },
		{ "1.9 m off, and the sensor high up", 1.9f, 0.0f, 1.2f, 0.0f, PLAYER_FEET_OUT, 0.0f },
		// A step back would only take them too far away.
		{ "3.9 m off, and the sensor high up and looking up", 3.9f, 0.0f, 1.2f, -0.09f, PLAYER_LOOKS_HIGH, 0.0f },
	};
	for (uint32_t i = 0; i < sizeof places / sizeof places[0]; i++) {
		const Place *const place = &places[i];
		start();
		film.scene.away = place->away;
		film.scene.aside = place->aside;
		film.scene.high = place->high;
		film.scene.down = place->down;
		film.scene.tall = place->tall > 0.0f ? place->tall : film.scene.tall;
		film.scene.wall = 5.0f;
		film.scene.nobody = true;
		run(30);
		film.scene.nobody = false;
		run(150);
		char what[120];
		(void)put(what, sizeof what, "%s: %s, not %s", place->name, player_stand_name(place->stand), player_stand_name(view.stand));
		check(view.stand == place->stand, what);
	}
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
	test_arms_up();
	test_one_hint();
	test_counting();
	test_moved();
	test_tilted_or_carried();
	test_drawn();
	test_still();
	test_in_front();
	printf("%u passed, %u failed\n", passed, failed);
	return failed != 0;
}
