// Tests the tracker, src/outline.c and src/follow.c, on GitHub's machine, which has no sensor: src/scene.c draws what
// one would see of someone at each exercise, and knows where every joint really is.
//   body_test <folder for the pictures> [<n>]
// It leaves two pictures of each exercise there: body-<exercise>.png from the middle of it, and body-<exercise>-worst.png
// from when the joints were farthest off. With a number it plays only every nth film, and holds them to less.

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#include "../src/app_log.h"
#include "../src/depth.h"
#include "../src/draw.h"
#include "../src/figure.h"
#include "../src/follow.h"
#include "../src/glance.h"
#include "../src/moves.h"
#include "../src/outline.h"
#include "../src/put.h"
#include "../src/reps.h"
#include "../src/scene.h"
#include "../src/vec.h"
#include "picture.h"
#include "pretend.h"
#include "sitters.h"

// What the tracker must reach: the share of the pictures in which a joint is within 10 cm of the true one, at exercises on
// the feet and on the mat; the share in which the player is found; and how far off the floor may be, metres.
static const float NEAR_LEAST_FEET = 0.97f;
static const float NEAR_LEAST_MAT = 0.90f;
static const float FOUND_LEAST = 0.99f;
static const float FLOOR_MOST = 0.03f;

enum {
	// Pictures a second; how many of a film show the player standing; and how many, going over into the exercise.
	RATE = 30,
	STANDING = RATE,
	GOING_OVER = RATE * 3 / 2,
	// So many at first count only for whether the player is found.
	SETTLING = RATE / 2,
	// Seconds of an exercise, at most: four rounds of it, or one if it is held.
	SECONDS_MOST = 10,
	SECONDS_HELD = 6,
	// The poses of its round that the tracker is told of, as the coach would.
	TRIES = 6,
	FILMS = MOVES - 1,
	PROCESSES_MAX = 8,
	// How often a film's room is drawn at most, until the standing player fits the picture; 1 takes it as it comes.
	DRAWS_MOST = 100,
	// How far off a joint is, in steps of 1 cm, the last for a metre and more; and how many of them are near enough.
	STEPS = 101,
	NEAR_STEPS = 10,
	ALL_JOINTS = (1 << JOINTS) - 1,
	// Pixels to a place of the depth picture, each way.
	LARGER = 4,
};

// How far into the exercise's first round the picture is taken that is left, as a share of it.
static const float SHOWN_AT = 0.5f;

// How far one joint was from where it really is, over many pictures.
typedef struct {
	uint32_t steps[STEPS];
	// The pictures in which the player was found, and how far off it was in those, metres, added up.
	uint32_t found;
	double sum;
	// Those in which the true joint was beyond the picture's edge.
	uint32_t beyond;
} Tally;

// A film from SETTLING on, or the exercise in it alone.
typedef enum { WHOLE, EXERCISE, FILM_PARTS } Part;

// Which exercises are put together.
typedef enum { ON_FEET = 1, ON_MAT = 2, ANYWHERE = 3 } Where;

// What came of one film. Only the process that plays it writes here.
typedef struct {
	// Whether it was played to its end, and whether the exercise is one for a mat.
	bool done, mat;
	// How far the player has turned at the exercise, radians.
	float turned;
	Tally tallies[FILM_PARTS][JOINTS];
	// How many pictures it has, and in how many the player wasn't found.
	uint32_t pictures, lost;
	// How often a joint of a player who was found was no number at all.
	uint32_t nowhere;
	// The places that show the player, those of them outline.c left out, and those it took that show something else.
	uint32_t places, missed, wrong;
	// Repetitions src/reps.c counted, and those the player did; and how unlike the coach's poses it found them, metres, on
	// average and at most.
	uint32_t counted;
	float did;
	// How many tries weren't one; for how many seconds of those that the film has a pose was held, or an exercise kept up; and what was
	// said last.
	uint32_t misses;
	bool holds;
	float held, seconds;
	const char *said;
	float unlike, most_unlike;
	// For each of the exercise's pictures, how far along they were said to be, in hundredths, and whether one was counted.
	uint32_t steps;
	int16_t at[SECONDS_MOST * RATE + 1];
	bool one[SECONDS_MOST * RATE + 1];
	// How far off the floor was, metres.
	float floor;
	// The processor's time for outline_take and follow_take, and the most that both took for one picture, microseconds.
	double outline_us, follow_us, longest_us;
} Film;

// What some joints come to, put together: how far off they are on average, cm; the share of the pictures in which they
// are near enough; how many cm 95 of 100 pictures stay within; and the share in which they are beyond the edge.
typedef struct {
	float mean;
	float near;
	uint32_t most;
	float beyond;
} Score;

// The joints that the table of the exercises puts together, a bit each.
static const struct {
	const char *name;
	uint32_t joints;
} groups[] = {
	{ "head", 1u << JOINT_HEAD },
	{ "trunk", 1u << JOINT_HIPS | 1u << JOINT_WAIST | 1u << JOINT_CHEST | 3u << JOINT_SHOULDER | 3u << JOINT_HIP },
	{ "elbows", 3u << JOINT_ELBOW },
	{ "hands", 3u << JOINT_HAND },
	{ "knees", 3u << JOINT_KNEE },
	{ "ankles", 3u << JOINT_ANKLE },
	{ "all", ALL_JOINTS },
};
enum { GROUPS = sizeof groups / sizeof groups[0] };

static const char *folder;
// What the figure goes by.
static GlanceKind told_by;
// Only every so many of the films are played.
static uint32_t every = 1;
// All the films' results, in memory that the processes share.
static Film *films;

// The film this process is playing: the room, what the sensor says of it, which places of that are really the player's
// and where the joints really are; and the tracker.
static Scene scene;
static uint16_t mm[OUTLINE_PLACES];
static bool player[OUTLINE_PLACES];
static Vec truth[JOINTS];
static Outline outline;
static GlanceView view;
static Glance glance;
static Facing facing;
static Follower follower;
static Reps reps;

static DrawList list;
static Picture canvas;
// The moment of a film in which the joints were farthest off, all of them together.
static Picture worst;

static float ease(float t)
{
	return t <= 0.0f ? 0.0f : t >= 1.0f ? 1.0f : t * t * (3.0f - 2.0f * t);
}

// From low to high, all as likely. It is the films' own, so that they stay the same whatever else changes.
static float between(uint32_t *seed, float low, float high)
{
	*seed = *seed * 1664525u + 1013904223u;
	return low + (high - low) * (float)(*seed >> 8) / 16777216.0f;
}

// Where a place in the room is for the sensor (src/depth.h), by the scene itself and not by what outline.c makes of it.
static Vec to_lens(Vec at)
{
	const Vec up = scene_up(&scene);
	const Vec ahead = vec(0.0f, -up.z, up.y);
	return vec_along(vec_along(vec(at.x, 0.0f, 0.0f), up, at.y - scene.high), ahead, -at.z);
}

static bool in_picture(Vec at)
{
	const Vec lens = to_lens(at);
	float column;
	float row;
	return depth_seen(lens.x, lens.y, lens.z, &column, &row) && column > -0.5f && row > -0.5f && column < DEPTH_COLUMNS - 0.5f &&
		row < DEPTH_ROWS - 0.5f;
}

// The player of a film, and the room they stand in, by its number. Returns how far they have turned once they are at
// the exercise: on a mat they are sideways to the sensor.
static float set_scene(uint32_t number, const Skeleton *standing, bool mat)
{
	uint32_t seed = (number + 1) * 2654435761u;
	bool fits = false;
	// Of rooms taken as they come, half would leave a part of the head beyond the picture's edge.
	for (uint32_t i = 0; i < DRAWS_MOST && !fits; i++) {
		scene_usual(&scene);
		scene.tall = between(&seed, 0.88f, 1.12f);
		scene.trunk = between(&seed, 0.95f, 1.05f);
		scene.arms = between(&seed, 0.95f, 1.05f);
		scene.legs = between(&seed, 0.95f, 1.05f);
		scene.stout = between(&seed, 0.90f, 1.25f);
		scene.away = between(&seed, 2.2f, 3.0f);
		scene.aside = between(&seed, -0.3f, 0.3f);
		scene.turned = between(&seed, -0.15f, 0.15f);
		scene.high = between(&seed, 0.6f, 1.2f);
		scene.down = between(&seed, 0.0f, 0.15f);
		scene.sofa = number % 3 == 0;
		// The player doesn't stand in the wall, nor in the sofa before it.
		scene.wall = between(&seed, fmaxf(3.6f, scene.away + (scene.sofa ? 1.4f : 1.0f)), 4.4f);
		Skeleton placed;
		scene_place(&scene, standing, &placed);
		// The top of the head is so far above the skull's middle.
		fits = in_picture(vec_along(placed.skull, placed.head.up, 0.12f * scene.tall)) && in_picture(placed.toe[LEFT]) &&
			in_picture(placed.toe[RIGHT]);
	}
	if (!mat)
		return scene.turned;
	const float turned = between(&seed, 1.1f, 1.5f);
	return between(&seed, -1.0f, 1.0f) < 0.0f ? -turned : turned;
}

static uint32_t step_of(float metres)
{
	const float steps = metres * 100.0f;
	return steps < STEPS - 1 ? (uint32_t)steps : STEPS - 1;
}

// One picture more. Where the player isn't found a joint is as far off as can be, which the mean leaves out.
static void tally_add(Tally *tally, bool found, float off, bool beyond)
{
	tally->steps[found ? step_of(off) : STEPS - 1]++;
	tally->found += found;
	tally->sum += found ? off : 0.0f;
	tally->beyond += beyond;
}

static float off_by(uint32_t joint)
{
	return vec_length(vec_sub(follower.body.joint[joint], truth[joint]));
}

// Holds what the tracker makes of a picture against what the scene knows.
static void compare(Film *film, bool found, bool exercising)
{
	for (uint32_t joint = 0; joint < JOINTS; joint++) {
		const float off = off_by(joint);
		const bool somewhere = found && isfinite(off);
		const bool beyond = !in_picture(truth[joint]);
		film->nowhere += found && !somewhere;
		tally_add(&film->tallies[WHOLE][joint], somewhere, off, beyond);
		if (exercising)
			tally_add(&film->tallies[EXERCISE][joint], somewhere, off, beyond);
	}
	for (uint32_t place = 0; place < OUTLINE_PLACES; place++) {
		film->places += player[place];
		film->missed += player[place] && !outline.player[place];
		film->wrong += outline.player[place] && !player[place];
	}
}

// How far off the floor is that outline.c found, metres: how high it has the lens above it, or how high the true floor
// under the player, whichever is worse, as a floor that leans may be right in one place alone. A metre if it has none.
static float floor_off(void)
{
	const Vec under = to_lens(vec(scene.aside, 0.0f, -scene.away));
	const float lens = fabsf(outline.high - scene.high);
	const float feet = fabsf(vec_dot(under, outline.up) + outline.high);
	return outline.floor == FLOOR_SEEN && lens < 1.0f && feet < 1.0f ? fmaxf(lens, feet) : 1.0f;
}

// Where a place that the sensor sees is in the picture that is left, pixels.
static bool on_canvas(Vec lens, float *x, float *y)
{
	if (!depth_seen(lens.x, lens.y, lens.z, x, y))
		return false;
	*x = (*x + 0.5f) * LARGER;
	*y = (*y + 0.5f) * LARGER;
	return true;
}

// Lines from joint to joint, each half in the colour of the joint it is next to.
static void draw_bones(const Vec lens[JOINTS], const uint32_t argb[JOINTS], float width)
{
	static const uint8_t bones[][2] = {
		{ JOINT_HEAD, JOINT_CHEST }, { JOINT_CHEST, JOINT_WAIST }, { JOINT_WAIST, JOINT_HIPS },
		{ JOINT_CHEST, JOINT_SHOULDER }, { JOINT_SHOULDER, JOINT_ELBOW }, { JOINT_ELBOW, JOINT_HAND },
		{ JOINT_CHEST, JOINT_SHOULDER + 1 }, { JOINT_SHOULDER + 1, JOINT_ELBOW + 1 }, { JOINT_ELBOW + 1, JOINT_HAND + 1 },
		{ JOINT_HIPS, JOINT_HIP }, { JOINT_HIP, JOINT_KNEE }, { JOINT_KNEE, JOINT_ANKLE }, { JOINT_ANKLE, JOINT_TOE },
		{ JOINT_HIPS, JOINT_HIP + 1 }, { JOINT_HIP + 1, JOINT_KNEE + 1 }, { JOINT_KNEE + 1, JOINT_ANKLE + 1 },
		{ JOINT_ANKLE + 1, JOINT_TOE + 1 },
	};
	for (uint32_t i = 0; i < sizeof bones / sizeof bones[0]; i++) {
		const uint32_t from = bones[i][0];
		const uint32_t to = bones[i][1];
		float x[2];
		float y[2];
		if (!on_canvas(lens[from], &x[0], &y[0]) || !on_canvas(lens[to], &x[1], &y[1]))
			continue;
		const float x_middle = (x[0] + x[1]) / 2.0f;
		const float y_middle = (y[0] + y[1]) / 2.0f;
		draw_line(&list, x[0], y[0], x_middle, y_middle, width, argb[from]);
		draw_line(&list, x_middle, y_middle, x[1], y[1], width, argb[to]);
	}
}

// The depth picture, darkened, though less where outline.c has the player; over it the joints that were found, green,
// or red for those that are 10 cm off or more; and over them the true ones, thin and white.
static void show_moment(bool found)
{
	for (uint32_t y = 0; y < DEPTH_ROWS * LARGER; y++) {
		for (uint32_t x = 0; x < DEPTH_COLUMNS * LARGER; x++) {
			const uint32_t place = y / LARGER * DEPTH_COLUMNS + x / LARGER;
			const uint32_t rgb = argb_light(depth_rgb(mm[place]), outline.player[place] ? 0.6f : 0.3f);
			for (uint32_t i = 0; i < 3; i++)
				canvas.pixels[y][x][i] = (uint8_t)(rgb >> (16 - 8 * i));
		}
	}
	draw_start(&list);
	Vec lens[JOINTS];
	uint32_t argb[JOINTS];
	if (found) {
		// With a dark rim, as the depth picture is red itself at a player's distance.
		for (uint32_t joint = 0; joint < JOINTS; joint++) {
			lens[joint] = outline_to_lens(&outline, follower.body.joint[joint]);
			argb[joint] = 0xFF000000;
		}
		draw_bones(lens, argb, 6.0f);
		for (uint32_t joint = 0; joint < JOINTS; joint++)
			argb[joint] = step_of(off_by(joint)) < NEAR_STEPS ? 0xFF30E850 : 0xFFFF3030;
		draw_bones(lens, argb, 3.5f);
	}
	for (uint32_t joint = 0; joint < JOINTS; joint++) {
		lens[joint] = to_lens(truth[joint]);
		argb[joint] = 0xFFFFFFFF;
	}
	draw_bones(lens, argb, 1.2f);
	picture_draw(&canvas, &list);
}

static void write_picture(const Picture *picture, const char *name, const char *which)
{
	char path[512];
	(void)put(path, sizeof path, "%s/body-%s%s.png", folder, name, which);
	// The picture is a whole screen's, of which this is the upper left.
	if (!stbi_write_png(path, DEPTH_COLUMNS * LARGER, DEPTH_ROWS * LARGER, 3, picture->pixels, DRAW_WIDTH * 3)) {
		fprintf(stderr, "body_test: couldn't write %s\n", path);
		exit(1);
	}
}

// How far off the joints are now, all of them together, metres; none counts as more than half a metre.
static float all_off(bool found)
{
	float sum = 0.0f;
	for (uint32_t joint = 0; joint < JOINTS; joint++)
		sum += found ? fminf(off_by(joint), 0.5f) : 0.5f;
	return sum;
}

static double microseconds(clockid_t by)
{
	struct timespec now;
	(void)clock_gettime(by, &now);
	return (double)now.tv_sec * 1e6 + (double)now.tv_nsec / 1e3;
}

// Off by up to `most`: more than half of it always, the rest coming and going.
static float drift(uint32_t *seed, float seconds, float most)
{
	const float always = between(seed, -0.6f, 0.6f);
	const float often = between(seed, 0.8f, 2.4f);
	const float from = between(seed, 0.0f, 6.28f);
	return most * (always + 0.4f * sinf(seconds * often + from));
}

static Vec drift_all(uint32_t *seed, float seconds, Vec most)
{
	const float x = drift(seed, seconds, most.x);
	const float y = drift(seed, seconds, most.y);
	return vec(x, y, drift(seed, seconds, most.z));
}

// Nobody does it as the coach shows it: another bend in the back, a hand or a foot elsewhere, the eyes on the television.
static void in_their_own_way(uint32_t number, float seconds, Pose *pose)
{
	uint32_t seed = (number + 101) * 2654435761u;
	Skeleton shown;
	figure_solve(pose, &shown);
	pose->pitch += drift(&seed, seconds, 0.07f);
	pose->roll += drift(&seed, seconds, 0.05f);
	pose->yaw += drift(&seed, seconds, 0.12f);
	pose->bend += drift(&seed, seconds, 0.10f);
	pose->side += drift(&seed, seconds, 0.07f);
	pose->twist += drift(&seed, seconds, 0.10f);
	pose->nod += drift(&seed, seconds, 0.20f);
	pose->tilt += drift(&seed, seconds, 0.12f);
	pose->look += drift(&seed, seconds, 0.35f);
	pose->hips = vec_add(pose->hips, drift_all(&seed, seconds, vec(0.03f, 0.02f, 0.03f)));
	Limb *const limbs[] = { &pose->arm[LEFT], &pose->arm[RIGHT], &pose->leg[LEFT], &pose->leg[RIGHT] };
	for (uint32_t i = 0; i < 4; i++) {
		// What stands on the floor stays on it.
		const Vec most = limbs[i]->planted ? vec(0.06f, 0.0f, 0.06f) : vec(0.16f, 0.16f, 0.16f);
		limbs[i]->a = vec_add(limbs[i]->a, drift_all(&seed, seconds, most));
		limbs[i]->b = vec_add(limbs[i]->b, drift_all(&seed, seconds, vec(0.16f, 0.16f, 0.16f)));
	}
	// As high above the floor as the coach is.
	Skeleton made;
	figure_solve(pose, &made);
	const float up = figure_lowest(&shown) - figure_lowest(&made);
	pose->hips.y += up;
	for (uint32_t i = 0; i < 4; i++)
		limbs[i]->a.y += limbs[i]->planted ? up : 0.0f;
}

// Plays a film to the tracker, picture by picture, and writes down how it does.
static void play(uint32_t number, Film *film)
{
	const MoveId id = (MoveId)(number + 1);
	const Move *const move = move_get(id);
	const int side = move->sided && id % 2 ? RIGHT : LEFT;
	Pose pose;
	Skeleton standing;
	pose_stand(&pose);
	figure_solve(&pose, &standing);
	Skeleton tries[TRIES];
	for (uint32_t i = 0; i < TRIES; i++) {
		move_pose(id, (float)i / TRIES, side, &pose);
		figure_solve(&pose, &tries[i]);
	}
	const float turned = set_scene(number, &standing, move->mat);
	const float turned_before = scene.turned;
	const float seconds = move->reps ? fminf(move->seconds * 4.0f, SECONDS_MOST) : fminf(move->seconds, SECONDS_HELD);
	const uint32_t begins = STANDING + GOING_OVER;
	// Of a round that is cut short, what the film has of it counts as the round.
	const uint32_t shown = begins + (uint32_t)(fminf(move->seconds, seconds) * RATE * SHOWN_AT);
	film->mat = move->mat;
	film->turned = turned;
	film->pictures = begins + (uint32_t)(seconds * RATE + 0.5f);
	float most_off = 0.0f;
	outline_start(&outline);
	follow_start(&follower);
	facing_start(&facing);
	pretend_start(told_by, number + 1);
	reps_start(&reps, id, side);
	for (uint32_t i = 0; i < film->pictures; i++) {
		const float over = ease(((float)i - STANDING) / GOING_OVER);
		scene.turned = turned_before + (turned - turned_before) * over;
		Skeleton figure;
		if (i < begins) {
			figure_between(&standing, &tries[0], over, &figure);
		} else {
			// Behind the coach by a third of a second or so, and not always the same.
			const float now = (float)(i - begins) / RATE;
			const float late = 0.35f + 0.25f * sinf(now * 0.9f + (float)number);
			const float rounds = fmaxf(now - late, 0.0f) / move->seconds;
			move_pose(id, rounds - floorf(rounds), side, &pose);
			film->did = rounds * (float)move->reps;
			in_their_own_way(number, now, &pose);
			figure_solve(&pose, &figure);
		}
		Skeleton placed;
		scene_place(&scene, &figure, &placed);
		follow_joints(&placed, truth);
		scene.seed = number * 1000 + i + 1;
		scene_see(&scene, &placed, mm, player);

		// By the time this process has had, as the other tests run beside it.
		const double start = microseconds(CLOCK_PROCESS_CPUTIME_ID);
		(void)outline_take(&outline, mm, scene_up(&scene));
		const bool told = told_by != GLANCE_NONE && glance_look(&outline, &view);
		if (told) {
			pretend_see(truth, scene.tall);
			glance_think(&view, &glance);
			facing_take(&facing, &glance, 1.0f / RATE);
		}
		const double half_way = microseconds(CLOCK_PROCESS_CPUTIME_ID);
		const bool found = follow_take(&follower, &outline, told ? &glance : NULL, told ? &facing : NULL, tries, i < STANDING ? 0 : TRIES,
			1.0f / RATE);
		const double end = microseconds(CLOCK_PROCESS_CPUTIME_ID);
		film->outline_us += half_way - start;
		film->follow_us += end - half_way;
		film->longest_us = fmax(film->longest_us, end - start);

		film->lost += !found;
		if (i >= begins) {
			const bool one = reps_take(&reps, &follower.body, 1.0f / RATE);
			if (film->steps < sizeof film->one / sizeof film->one[0]) {
				film->one[film->steps] = one;
				film->at[film->steps++] = (int16_t)lroundf(fminf(fmaxf(reps.at, -9.0f), 9.0f) * 100.0f);
			}
			film->said = reps_say(&reps) ? reps_say(&reps) : film->said;
			film->unlike += reps.unlike;
			film->most_unlike = fmaxf(film->most_unlike, reps.unlike);
		}
		if (i >= SETTLING)
			compare(film, found, i >= begins);
		if (i >= SETTLING && all_off(found) > most_off) {
			most_off = all_off(found);
			show_moment(found);
			worst = canvas;
		}
		if (i == shown) {
			show_moment(found);
			write_picture(&canvas, move_key(id), "");
		}
	}
	write_picture(&worst, move_key(id), "-worst");
	film->floor = floor_off();
	film->counted = reps.count;
	film->misses = reps.misses;
	film->holds = reps.holds;
	film->held = reps.held;
	film->seconds = seconds;
	film->unlike /= (float)(film->pictures - begins);
	film->done = true;
}

// Some joints, a bit each, over `count` films from `from` on, but for those that weren't played to their end.
static Score score(const Film *from, uint32_t count, Where where, Part part, uint32_t joints)
{
	Tally all = { .found = 0 };
	uint32_t pictures = 0;
	for (uint32_t i = 0; i < count; i++) {
		const Where here = from[i].mat ? ON_MAT : ON_FEET;
		if (!from[i].done || !(where & here))
			continue;
		for (uint32_t joint = 0; joint < JOINTS; joint++) {
			if (!(joints >> joint & 1))
				continue;
			const Tally *const tally = &from[i].tallies[part][joint];
			for (uint32_t step = 0; step < STEPS; step++) {
				all.steps[step] += tally->steps[step];
				pictures += tally->steps[step];
			}
			all.found += tally->found;
			all.sum += tally->sum;
			all.beyond += tally->beyond;
		}
	}
	Score made = { .mean = all.found ? (float)(all.sum / all.found * 100.0) : NAN };
	if (!pictures)
		return made;
	made.beyond = (float)all.beyond / (float)pictures;
	uint32_t within = 0;
	for (uint32_t step = 0; step < STEPS; step++) {
		within += all.steps[step];
		if (step < NEAR_STEPS)
			made.near = (float)within / (float)pictures;
		if (!made.most && within * 100 >= pictures * 95)
			made.most = step + 1;
	}
	return made;
}

static void print_films(void)
{
	app_log("mean: how far the joints are from where they really are, cm. head to all: of 100 pictures, those they are within");
	app_log("10 cm in. alone: the same of the exercise itself, and how many cm 95 of 100 pictures stay within, 101 for a metre");
	app_log("or more. lost: pictures the player isn't found in. out: of 100 true joints, those beyond the picture's edge.");
	app_log("missed, wrong: places outline.c left out, and places it took that show something else, to 100 of the player's.");
	app_log("floor: how far off it is, cm. worst: the joint that is farthest off, and its mean.");
	char line[160];
	size_t used = put(line, sizeof line, "%-12s %6s | %5s", "exercise", "turned", "mean");
	for (uint32_t i = 0; i < GROUPS; i++)
		used = put_more(line, sizeof line, used, "%7s", groups[i].name);
	(void)put_more(line, sizeof line, used, " | %5s %5s %4s | %4s %4s %6s %5s %5s | %s", "alone", "all", "95%", "lost", "out",
		"missed", "wrong", "floor", "worst");
	app_log("%s", line);
	for (uint32_t i = 0; i < FILMS; i++) {
		const Film *const film = &films[i];
		const char *const name = move_key((MoveId)(i + 1));
		if (i % every)
			continue;
		if (!film->done) {
			app_log("%-12s wasn't played to its end", name);
			continue;
		}
		const Score whole = score(film, 1, ANYWHERE, WHOLE, ALL_JOINTS);
		const Score alone = score(film, 1, ANYWHERE, EXERCISE, ALL_JOINTS);
		used = put(line, sizeof line, "%-12s %6.2f | %5.1f", name, (double)film->turned, (double)whole.mean);
		for (uint32_t group = 0; group < GROUPS; group++)
			used = put_more(line, sizeof line, used, "%7.0f",
				(double)(score(film, 1, ANYWHERE, WHOLE, groups[group].joints).near * 100.0f));
		const char *worst = "none";
		float worst_mean = 0.0f;
		for (uint32_t joint = 0; joint < JOINTS; joint++) {
			const float mean = score(film, 1, ANYWHERE, WHOLE, 1u << joint).mean;
			if (mean > worst_mean) {
				worst_mean = mean;
				worst = follow_joint_name(joint);
			}
		}
		const float to_places = 100.0f / fmaxf((float)film->places, 1.0f);
		(void)put_more(line, sizeof line, used, " | %5.1f %5.0f %4u | %4u %4.0f %6.1f %5.1f %5.1f | %s %.0f", (double)alone.mean,
			(double)(alone.near * 100.0f), (unsigned)alone.most, (unsigned)film->lost, (double)(whole.beyond * 100.0f),
			(double)((float)film->missed * to_places), (double)((float)film->wrong * to_places), (double)(film->floor * 100.0f),
			worst, (double)worst_mean);
		app_log("%s", line);
	}
}

// The same three numbers for every joint over all films, and in the last line for all of them.
static void print_joints(void)
{
	static const struct {
		const char *name;
		Where where;
		Part part;
	} columns[] = {
		{ "all pictures", ANYWHERE, WHOLE },
		{ "exercises alone", ANYWHERE, EXERCISE },
		{ "on the feet", ON_FEET, EXERCISE },
		{ "on the mat", ON_MAT, EXERCISE },
	};
	enum { COLUMNS = sizeof columns / sizeof columns[0] };
	app_log("near: of 100 pictures, those the joint is within 10 cm in. On the feet, on the mat: of the exercises alone, too.");
	char above[160];
	char line[160];
	size_t used_above = put(above, sizeof above, "%-14s", "");
	size_t used = put(line, sizeof line, "%-14s", "joint");
	for (uint32_t i = 0; i < COLUMNS; i++) {
		used_above = put_more(above, sizeof above, used_above, " | %-16s", columns[i].name);
		used = put_more(line, sizeof line, used, " | %5s %5s %4s", "mean", "near", "95%");
	}
	app_log("%s |", above);
	app_log("%s | %4s", line, "out");
	for (uint32_t joint = 0; joint <= JOINTS; joint++) {
		const uint32_t joints = joint < JOINTS ? 1u << joint : ALL_JOINTS;
		used = put(line, sizeof line, "%-14s", joint < JOINTS ? follow_joint_name(joint) : "all");
		for (uint32_t i = 0; i < COLUMNS; i++) {
			const Score made = score(films, FILMS, columns[i].where, columns[i].part, joints);
			used = put_more(line, sizeof line, used, " | %5.1f %5.0f %4u", (double)made.mean, (double)(made.near * 100.0f),
				(unsigned)made.most);
		}
		app_log("%s | %4.0f", line, (double)(score(films, FILMS, ANYWHERE, WHOLE, joints).beyond * 100.0f));
	}
}

// How far along the player was said to be, a line a second and ten times in it; a star after it says that one was counted.
static void print_steps(const Film *film)
{
	char line[160];
	for (uint32_t from = 0; from < film->steps; from += RATE) {
		size_t used = put(line, sizeof line, "  | %2u s", (unsigned)(from / RATE));
		for (uint32_t i = from; i + 2 < film->steps && i < from + RATE; i += 3)
			used = put_more(line, sizeof line, used, " %5.2f%s", (double)film->at[i] / 100.0,
				film->one[i] || film->one[i + 1] || film->one[i + 2] ? "*" : " ");
		app_log("%s", line);
	}
}

// How the repetitions came out. One more or less is how a round ends that the film cuts off.
static void print_reps(void)
{
	uint32_t right = 0;
	uint32_t all = 0;
	uint32_t held = 0;
	uint32_t holds = 0;
	app_log("repetitions counted, and those the player did, or for how long they held it; how unlike the coach's poses theirs were, m, on "
		"average and at most; and what was said to them");
	for (uint32_t i = 0; i < FILMS; i++) {
		const Film *const film = &films[i];
		const MoveId id = (MoveId)(i + 1);
		if (!film->done)
			continue;
		const char *const said = film->said ? film->said : "";
		if (!move_get(id)->reps) {
			// All but the first second or two.
			const bool good = !film->holds || film->held > film->seconds - 2.5f;
			held += good;
			holds++;
			if (film->holds)
				app_log("%-14s %4.1f of %4.1f s | %.2f %.2f | \"%s\"%s", move_key(id), (double)film->held, (double)film->seconds,
					(double)film->unlike, (double)film->most_unlike, said, good ? "" : "  <- wrong");
			else
				app_log("%-14s not told       | %.2f %.2f", move_key(id), (double)film->unlike, (double)film->most_unlike);
			continue;
		}
		const bool good = fabsf((float)film->counted - film->did) <= 1.05f;
		right += good;
		all++;
		app_log("%-14s %2u of %4.1f, %u not | %.2f %.2f | \"%s\"%s", move_key(id), (unsigned)film->counted, (double)film->did,
			(unsigned)film->misses, (double)film->unlike, (double)film->most_unlike, said, good ? "" : "  <- wrong");
		if (!good)
			print_steps(film);
	}
	char what[120];
	(void)put(what, sizeof what, "body: the repetitions of %u of %u exercises are counted right", (unsigned)right, (unsigned)all);
	app_check(what, right == all);
	(void)put(what, sizeof what, "body: %u of %u exercises that are held are taken for that", (unsigned)held, (unsigned)holds);
	app_check(what, held == holds);
}

// The totals, and what they are held to.
static void conclude(bool ended_well, double seconds)
{
	static Film total;
	uint32_t played = 0;
	for (uint32_t i = 0; i < FILMS; i++) {
		const Film *const film = &films[i];
		if (!film->done)
			continue;
		played++;
		total.pictures += film->pictures;
		total.lost += film->lost;
		total.nowhere += film->nowhere;
		total.places += film->places;
		total.missed += film->missed;
		total.wrong += film->wrong;
		total.floor = fmaxf(total.floor, film->floor);
		total.outline_us += film->outline_us;
		total.follow_us += film->follow_us;
		total.longest_us = fmax(total.longest_us, film->longest_us);
	}
	const float pictures = fmaxf((float)total.pictures, 1.0f);
	const float to_places = 100.0f / fmaxf((float)total.places, 1.0f);
	app_log("%u films of %u pictures; the player isn't found in %u of them", (unsigned)played, (unsigned)total.pictures,
		(unsigned)total.lost);
	app_log("outline.c: of 100 places of the player's %.1f found, %.1f missed, and %.1f taken that aren't; the floor %.1f cm off",
		(double)((float)(total.places - total.missed) * to_places), (double)((float)total.missed * to_places),
		(double)((float)total.wrong * to_places), (double)(total.floor * 100.0f));
	app_log("us a picture on this machine: outline_take %.0f, follow_take %.0f, both %.0f at most; all films took %.0f s",
		total.outline_us / (double)pictures, total.follow_us / (double)pictures, total.longest_us, seconds);

	char what[160];
	app_check("body: every film was played to its end", ended_well && played == (FILMS + every - 1) / every);
	app_check("body: no joint of a player who is found is nowhere", total.nowhere == 0);
	const struct {
		const char *name;
		Where where;
		float least;
	} kinds[] = { { "on the feet", ON_FEET, NEAR_LEAST_FEET }, { "on the mat", ON_MAT, NEAR_LEAST_MAT } };
	for (uint32_t i = 0; i < 2; i++) {
		// A few films say less than all of them.
		const float least = every == 1 ? kinds[i].least : kinds[i].least - 0.10f;
		const float near = score(films, FILMS, kinds[i].where, EXERCISE, ALL_JOINTS).near;
		(void)put(what, sizeof what, "body: %s, the joints are within 10 cm in %.1f of 100 pictures, and must be in %.0f",
			kinds[i].name, (double)(near * 100.0f), (double)(least * 100.0f));
		app_check(what, near >= least);
	}
	const float found = (float)(total.pictures - total.lost) / pictures;
	(void)put(what, sizeof what, "body: the player is found in %.1f of 100 pictures, and must be in %.0f",
		(double)(found * 100.0f), (double)(FOUND_LEAST * 100.0f));
	app_check(what, found >= FOUND_LEAST);
	(void)put(what, sizeof what, "body: the floor is %.1f cm off at the worst film, and may be %.0f",
		(double)(total.floor * 100.0f), (double)(FLOOR_MOST * 100.0f));
	app_check(what, played > 0 && total.floor <= FLOOR_MOST);
}

// What the tracker takes while it looks for heads: before two who sit behind a table, and wave after five seconds.
static void time_sitters(void)
{
	enum { STILL, WAVING, TIMES, PICTURES = 5 * RATE };
	static const char *const names[TIMES] = { "who only sit there", "who wave" };
	scene_usual(&scene);
	sitters_room(&scene);
	outline_start(&outline);
	follow_start(&follower);
	for (uint32_t time = 0; time < TIMES; time++) {
		double outline_us = 0.0;
		double follow_us = 0.0;
		double longest_us = 0.0;
		for (uint32_t i = 0; i < PICTURES; i++) {
			Pose pose;
			Skeleton figure;
			Skeleton placed;
			sitters_two(&scene, (float)(time * PICTURES + i) / RATE, (Waves){ 5.0f, 60.0f }, (Waves){ 5.3f, 60.0f }, 0.0f, &pose);
			figure_solve(&pose, &figure);
			scene_place(&scene, &figure, &placed);
			scene.seed = time * PICTURES + i + 1;
			scene_see(&scene, &placed, mm, NULL);
			const double start = microseconds(CLOCK_PROCESS_CPUTIME_ID);
			(void)outline_take(&outline, mm, scene_up(&scene));
			const double half_way = microseconds(CLOCK_PROCESS_CPUTIME_ID);
			(void)follow_take(&follower, &outline, NULL, NULL, NULL, 0, 1.0f / RATE);
			const double end = microseconds(CLOCK_PROCESS_CPUTIME_ID);
			outline_us += half_way - start;
			follow_us += end - half_way;
			longest_us = fmax(longest_us, half_way - start);
		}
		app_log("us a picture of two %s: outline_take %.0f, %.0f at most, follow_take %.0f", names[time], outline_us / PICTURES,
			longest_us, follow_us / PICTURES);
	}
}

int main(int argc, char **argv)
{
	if (argc < 2 || argc > 3) {
		fprintf(stderr, "usage: body_test <folder for the pictures> [<n>]\n");
		return 1;
	}
	folder = argv[1];
	told_by = glance_kind(GLANCE_NONE);
	every = argc > 2 ? (uint32_t)atoi(argv[2]) : 1;
	every = every ? every : 1;
	films = mmap(NULL, FILMS * sizeof(Film), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (films == MAP_FAILED) {
		perror("body_test: no memory to share");
		return 1;
	}
	const long processors = sysconf(_SC_NPROCESSORS_ONLN);
	const uint32_t processes = processors < 1 ? 1 : processors > PROCESSES_MAX ? PROCESSES_MAX : (uint32_t)processors;
	const double before = microseconds(CLOCK_MONOTONIC);
	pid_t children[PROCESSES_MAX] = { 0 };
	for (uint32_t i = 0; i < processes; i++) {
		children[i] = fork();
		if (children[i] == 0) {
			for (uint32_t number = i * every; number < FILMS; number += processes * every)
				play(number, &films[number]);
			_exit(0);
		}
	}
	bool ended_well = true;
	for (uint32_t i = 0; i < processes; i++) {
		int status = -1;
		if (children[i] > 0 && waitpid(children[i], &status, 0) == children[i] && WIFEXITED(status) && WEXITSTATUS(status) == 0)
			continue;
		app_log("process %u of %u ended badly: 0x%X", (unsigned)i + 1, (unsigned)processes, (unsigned)status);
		ended_well = false;
	}
	const double seconds = (microseconds(CLOCK_MONOTONIC) - before) / 1e6;
	print_films();
	print_joints();
	print_reps();
	conclude(ended_well, seconds);
	time_sitters();
	app_log_checks();
	uint32_t passed;
	uint32_t failed;
	app_check_counts(&passed, &failed);
	return failed == 0 ? 0 : 1;
}
