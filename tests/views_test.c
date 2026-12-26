// How well the tracker follows somebody drawn as people stand before a sensor at home, which the films of tests/body_test.c show little
// of: from before, aslant, from the side and from behind, with their legs together, before a lens on a low shelf that looks up at them
// from near by; and whether their squats count. Each is played without a glance, as the tracker was before there was one, and with one
// (tests/pretend.h). It says for each how far off the joints are; how much they jump, that is move beyond how the true ones do; and
// what decides whether a squat counts: how high the hips are, how the thighs slope and how the trunk leans.
//   views_test [<n> [all|with]]
// It plays every nth film only; with `all` it has a line for each, else one for each kind of them; `with` leaves out those without a glance.
//   views_test look <picture> <film> [<from> <every>]
// Twelve moments of one of them, from so many seconds on and so many apart: the joints found green, or red where they are 10 cm off or
// more, the true ones white, and those that the glance alone has blue.

#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#include "../src/depth.h"
#include "../src/draw.h"
#include "../src/figure.h"
#include "../src/film.h"
#include "../src/follow.h"
#include "../src/glance.h"
#include "../src/moves.h"
#include "../src/outline.h"
#include "../src/put.h"
#include "../src/reps.h"
#include "../src/scene.h"
#include "picture.h"
#include "pretend.h"

enum {
	RATE = 30,
	// Pictures of a film, and how many of its first ones don't count: they face the sensor first, and then turn.
	PICTURES = 11 * RATE,
	SETTLING = 3 * RATE,
	TRIES = 6,
	PROCESSES = 4,
	// Every so manieth film is what the limits below are for, and what each build plays.
	USUAL_EVERY = 7,
	LINE = 220,
	// The takes of a film: without a glance, with one, and by the glance alone.
	WITHOUT = 0,
	WITH,
	ALONE,
	TAKES,
	// The moments that are looked at, beside and below each other, and the pixels to a place of the depth picture.
	ACROSS = 4,
	MOMENTS = 12,
	LARGER = 2,
};

static const float PI = 3.14159265f;
static const float DEGREE = 3.14159265f / 180.0f;

// Where the sensor stands: how far off the player is and how high the lens, metres, and how far it looks down, radians.
typedef struct {
	const char *name;
	float away, high, down;
} Lens;

static const Lens lenses[] = {
	{ "as usual, 2.5 m off", 2.50f, 0.90f, 0.04f },
	{ "low, looks up, 2.0 m", 2.00f, 0.60f, -0.105f },
	{ "low, looks up, 1.6 m", 1.60f, 0.60f, -0.105f },
	{ "low, looks up, 1.2 m", 1.20f, 0.60f, -0.105f },
	// The head is above the picture's edge, or just below it.
	{ "low, level, 1.6 m", 1.60f, 0.60f, 0.024f },
};
enum { LENSES = sizeof lenses / sizeof lenses[0] };

static const float turns[] = { 0.0f, 45.0f, 90.0f, 180.0f };
enum { TURNS = sizeof turns / sizeof turns[0] };

// What they do: a move of the coach's, or squats of their own, their ankles so far from the middle and their knees pointing so far
// outwards, and so deep, against the coach's.
typedef struct {
	const char *name;
	MoveId move;
	float feet, out, deep;
} Doing;

static const Doing doings[] = {
	{ "squat", MOVE_SQUAT, 0.165f, 0.42f, 1.0f },
	{ "squat, legs together", MOVE_SQUAT, 0.055f, 0.0f, 1.0f },
	{ "deep, legs together", MOVE_SQUAT, 0.055f, 0.0f, 1.15f },
	{ "march", MOVE_MARCH, 0.0f, 0.0f, 0.0f },
	{ "lunge", MOVE_LUNGE, 0.0f, 0.0f, 0.0f },
	{ "standing", MOVE_NONE, 0.0f, 0.0f, 0.0f },
};
enum { DOINGS = sizeof doings / sizeof doings[0] };

// What they wear.
enum { NOTHING_LOOSE, T_SHIRT, WIDE_TOP, ANYTHING, DRESSES_, FILMS = LENSES * TURNS * DOINGS * DRESSES_ };
static const char *const dresses[DRESSES_] = { "nothing loose", "a T-shirt", "a long, wide top", "anything" };

static void dress(Scene *scene, uint32_t which, uint32_t number)
{
	scene->own = which != NOTHING_LOOSE;
	if (which == T_SHIRT)
		scene->wears = (SceneClothes){ .top = 0.60f, .top_loose = 0.03f, .sleeve = 0.35f, .sleeve_loose = 0.03f, .trouser = 1.0f,
			.trouser_loose = 0.02f, .stuff = 0.004f, .folds = 0.008f, .hair_silent = 0.3f };
	else if (which == WIDE_TOP)
		dress_wide(scene);
	else if (which == ANYTHING)
		scene_dress(scene, number);
}

// Which of all these a film is about.
typedef struct {
	uint32_t lens, turn, doing, dress;
} About;

static About about(uint32_t film)
{
	return (About){ film / DOINGS / TURNS % LENSES, film / DOINGS % TURNS, film % DOINGS, film / DOINGS / TURNS / LENSES };
}

typedef struct {
	bool done;
	// Pictures that count, and those of them in which the player was found.
	uint32_t pictures, found;
	double off[JOINTS];
	uint32_t near[JOINTS];
	// How far the joints moved beyond how they should have, metres: added up, the most of one, and how often by more than 5 cm.
	double jumps;
	float jump;
	uint32_t leaps;
	// How far off the hips' height is, metres, and the slope of the thighs and the lean of the trunk, degrees, added up.
	double hips, thighs, trunk;
	// How badly the figure says that it fits, added up; and how many joints are said to be seen that are 15 cm off or more, and how many
	// to be hidden that are where they should be.
	double fits;
	uint32_t lies, shy;
	uint32_t count;
	float did;
	double us, us_most;
} Take;

static Take *takes;

static double microseconds(void)
{
	struct timespec now;
	(void)clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &now);
	return (double)now.tv_sec * 1e6 + (double)now.tv_nsec / 1e3;
}

// A squat of their own, so far down, 0 to 1 and a little more, the arms coming up as the coach's do or not at all.
static void squat(const Doing *doing, float down, bool arms, Skeleton *figure)
{
	Pose pose;
	pose_stand(&pose);
	const float hips = down * doing->deep;
	pose.hips = vec(0.0f, 0.945f - 0.435f * hips, -0.235f * down);
	pose.pitch = 0.66f * hips;
	pose.bend = -0.05f * down;
	pose.nod = -0.35f * down;
	for (int side = LEFT; side <= RIGHT; side++) {
		const float s = side == LEFT ? -1.0f : 1.0f;
		pose.leg[side] = (Limb){ .planted = true, .a = vec(doing->feet * s, 0.085f, 0.0f), .b = vec(doing->out * s, 0.0f, 1.0f) };
		const float raise = arms ? down * (PI / 2.0f + 0.56f) : 0.6f * down;
		pose.arm[side] = (Limb){ .a = vec(0.10f * s, -cosf(raise), sinf(raise)), .b = vec(0.02f * s, -cosf(raise), sinf(raise) + 0.12f) };
	}
	figure_solve(&pose, figure);
}

static float degrees_from_up(Vec way)
{
	return acosf(fminf(fmaxf(way.y / vec_length(way), -1.0f), 1.0f)) / DEGREE;
}

static void compare(Take *take, const Vec found[JOINTS], const Vec before[JOINTS], const Vec truth[JOINTS], const Vec true_before[JOINTS],
	const Body *body)
{
	take->fits += body ? body->off : 0.0f;
	for (uint32_t i = 0; i < JOINTS; i++) {
		const float off = fminf(vec_length(vec_sub(found[i], truth[i])), 1.0f);
		take->off[i] += off;
		take->near[i] += off < 0.10f;
		take->lies += body && off >= 0.15f && body->sure[i] > 0.5f;
		take->shy += body && off < 0.10f && body->sure[i] < 0.35f;
		const float jump = vec_length(vec_sub(vec_sub(found[i], before[i]), vec_sub(truth[i], true_before[i])));
		take->jumps += jump;
		take->jump = fmaxf(take->jump, jump);
		take->leaps += jump > 0.05f;
	}
	take->hips += fabsf(found[JOINT_HIPS].y - truth[JOINT_HIPS].y);
	for (uint32_t side = LEFT; side <= RIGHT; side++)
		take->thighs += 0.5f * fabsf(degrees_from_up(vec_sub(found[JOINT_HIP + side], found[JOINT_KNEE + side])) -
			degrees_from_up(vec_sub(truth[JOINT_HIP + side], truth[JOINT_KNEE + side])));
	take->trunk += fabsf(degrees_from_up(vec_sub(found[JOINT_CHEST], found[JOINT_HIPS])) -
		degrees_from_up(vec_sub(truth[JOINT_CHEST], truth[JOINT_HIPS])));
}

// The one film that is looked at.
static struct {
	bool on;
	float from, every;
	uint32_t shown;
} look;
static Picture sheet;

static void draw_bones(DrawList *list, const Outline *outline, const Vec joint[JOINTS], const Vec truth[JOINTS], uint32_t argb, float width)
{
	static const uint8_t bones[][2] = { { JOINT_HEAD, JOINT_CHEST }, { JOINT_CHEST, JOINT_WAIST }, { JOINT_WAIST, JOINT_HIPS },
		{ JOINT_CHEST, JOINT_SHOULDER }, { JOINT_SHOULDER, JOINT_ELBOW }, { JOINT_ELBOW, JOINT_HAND }, { JOINT_CHEST, JOINT_SHOULDER + 1 },
		{ JOINT_SHOULDER + 1, JOINT_ELBOW + 1 }, { JOINT_ELBOW + 1, JOINT_HAND + 1 }, { JOINT_HIPS, JOINT_HIP }, { JOINT_HIP, JOINT_KNEE },
		{ JOINT_KNEE, JOINT_ANKLE }, { JOINT_ANKLE, JOINT_TOE }, { JOINT_HIPS, JOINT_HIP + 1 }, { JOINT_HIP + 1, JOINT_KNEE + 1 },
		{ JOINT_KNEE + 1, JOINT_ANKLE + 1 }, { JOINT_ANKLE + 1, JOINT_TOE + 1 } };
	const float left = (float)(look.shown % ACROSS * DEPTH_COLUMNS * LARGER);
	const float top = (float)(look.shown / ACROSS * DEPTH_ROWS * LARGER);
	for (uint32_t i = 0; i < sizeof bones / sizeof bones[0]; i++) {
		float x[2];
		float y[2];
		bool seen = true;
		for (uint32_t end = 0; end < 2; end++) {
			const Vec lens = outline_to_lens(outline, joint[bones[i][end]]);
			seen = depth_seen(lens.x, lens.y, lens.z, &x[end], &y[end]) && seen;
			x[end] = left + (fminf(fmaxf(x[end], 0.0f), DEPTH_COLUMNS - 1.0f) + 0.5f) * LARGER;
			y[end] = top + (fminf(fmaxf(y[end], 0.0f), DEPTH_ROWS - 1.0f) + 0.5f) * LARGER;
		}
		for (uint32_t end = 0; seen && end < 2; end++) {
			const uint32_t of = bones[i][end];
			const bool wrong = truth && vec_length(vec_sub(joint[of], truth[of])) >= 0.10f;
			draw_line(list, x[end], y[end], 0.5f * (x[0] + x[1]), 0.5f * (y[0] + y[1]), width, wrong ? 0xFFFF3030 : argb);
		}
	}
}

static void look_at(const Outline *outline, const uint16_t mm[OUTLINE_PLACES], const Vec found[JOINTS], const Vec alone[JOINTS],
	const Vec truth[JOINTS])
{
	static DrawList list;
	for (uint32_t y = 0; y < DEPTH_ROWS * LARGER; y++) {
		for (uint32_t x = 0; x < DEPTH_COLUMNS * LARGER; x++) {
			const uint32_t place = y / LARGER * DEPTH_COLUMNS + x / LARGER;
			// Grey, lighter by 1 for every 8 mm that the player is nearer; and the room dark.
			const float near = 128.0f + ((float)mm[place] / 1000.0f + outline->middle.z) * -125.0f;
			const uint8_t grey = outline->player[place] ? (uint8_t)fminf(fmaxf(near, 60.0f), 235.0f) : mm[place] ? 30 : 0;
			memset(sheet.pixels[look.shown / ACROSS * DEPTH_ROWS * LARGER + y][look.shown % ACROSS * DEPTH_COLUMNS * LARGER + x], grey, 3);
		}
	}
	draw_start(&list);
	draw_bones(&list, outline, alone, NULL, 0xFF3060FF, 2.0f);
	draw_bones(&list, outline, found, truth, 0xFF20C040, 2.6f);
	draw_bones(&list, outline, truth, NULL, 0xFFFFFFFF, 1.0f);
	picture_draw(&sheet, &list);
	look.shown++;
}

static void play(GlanceKind kind, uint32_t number, Take *take, Take *take_alone)
{
	static Film film;
	static Outline outline;
	static Follower follower;
	static Reps reps;
	static GlanceView view;
	static Glance glance;
	static uint16_t mm[OUTLINE_PLACES];
	Facing facing;
	const About is = about(number);
	const Doing *const doing = &doings[is.doing];
	const Lens *const lens = &lenses[is.lens];
	static Skeleton tries[TRIES];
	for (uint32_t i = 0; i < TRIES && doing->move != MOVE_NONE; i++) {
		Pose pose;
		move_pose(doing->move, (float)i / TRIES, LEFT, &pose);
		figure_solve(&pose, &tries[i]);
	}
	film_start(&film);
	Scene *const scene = &film.scene;
	const uint32_t who = number * 2654435761u >> 8;
	scene->tall = 0.78f + 0.01f * (float)(who % 26);
	scene->away = lens->away;
	scene->high = lens->high;
	scene->down = lens->down;
	scene->aside = 0.05f;
	scene->trunk = 0.96f + 0.02f * (float)(who / 26 % 5);
	scene->arms = 0.96f + 0.02f * (float)(who / 130 % 5);
	scene->legs = 0.96f + 0.02f * (float)(who / 650 % 5);
	scene->stout = 0.95f + 0.05f * (float)(who / 3250 % 6);
	scene->troubles = true;
	dress(scene, is.dress, number);
	outline_start(&outline);
	follow_start(&follower);
	facing_start(&facing);
	reps_start(&reps, doing->move, LEFT);
	pretend_start(kind, number + 77);
	Vec truth[JOINTS];
	Vec true_before[JOINTS];
	Vec before[JOINTS];
	Vec alone[JOINTS];
	Vec alone_before[JOINTS];
	memset(alone, 0, sizeof alone);
	memset(before, 0, sizeof before);
	memset(truth, 0, sizeof truth);
	const float tempo = 2.4f;
	const float begins = 2.5f;
	for (uint32_t i = 0; i < PICTURES; i++) {
		const float now = (float)i / RATE;
		const float gone = fmaxf(now - begins, 0.0f);
		const float turning = fminf(fmaxf((now - 0.7f) / 1.3f, 0.0f), 1.0f);
		if (now >= begins)
			film_show(&film, doing->move, LEFT);
		Skeleton placed;
		film_step(&film, 1.0 / RATE, &placed);
		Scene sways = *scene;
		sways.turned = scene->turned + turns[is.turn] * DEGREE * turning * turning * (3.0f - 2.0f * turning);
		sways.away += 0.012f * sinf(1.1f * now);
		sways.aside += 0.008f * sinf(0.7f * now);
		sways.seed = number * 1000 + i + 1;
		Skeleton figure = film.now;
		if (doing->deep > 0.0f)
			squat(doing, 0.5f - 0.5f * cosf(gone / tempo * 2.0f * PI), (is.doing + is.turn + is.lens + is.dress) % 2, &figure);
		scene_place(&sways, &figure, &placed);
		memcpy(true_before, truth, sizeof truth);
		follow_joints(&placed, truth);
		scene_see(&sways, &placed, mm, NULL);
		pretend_see(truth, scene->tall);

		(void)outline_take(&outline, mm, scene_up(&sways));
		bool told = false;
		if (kind != GLANCE_NONE && glance_look(&outline, &view)) {
			glance_think(&view, &glance);
			facing_take(&facing, &glance, 1.0f / RATE);
			memcpy(alone_before, alone, sizeof alone);
			float off[JOINTS];
			glance_joints(&glance, facing.turned, alone, off);
			told = true;
		}
		const double start = microseconds();
		const bool found = follow_take(&follower, &outline, told ? &glance : NULL, told ? &facing : NULL, tries,
			now < begins || doing->move == MOVE_NONE ? 0 : TRIES, 1.0f / RATE);
		const double end = microseconds();
		take->us += end - start;
		take->us_most = fmax(take->us_most, end - start);
		if (now >= begins && doing->move != MOVE_NONE)
			(void)reps_take(&reps, &follower.body, 1.0f / RATE);
		if (i >= SETTLING) {
			take->pictures++;
			take->found += found;
			if (found)
				compare(take, follower.body.joint, before, truth, true_before, &follower.body);
			if (told && take_alone) {
				take_alone->pictures++;
				take_alone->found++;
				compare(take_alone, alone, alone_before, truth, true_before, NULL);
			}
		}
		if (look.on && look.shown < MOMENTS && now >= look.from + (float)look.shown * look.every)
			look_at(&outline, mm, follower.body.joint, alone, truth);
		memcpy(before, follower.body.joint, sizeof before);
		take->did = doing->deep > 0.0f ? gone / tempo : film_reps(&film);
	}
	take->count = reps.count;
	take->done = true;
	if (take_alone) {
		take_alone->did = take->did;
		take_alone->done = true;
	}
}

static void add(Take *sum, const Take *one)
{
	for (uint32_t i = 0; i < JOINTS; i++) {
		sum->off[i] += one->off[i];
		sum->near[i] += one->near[i];
	}
	sum->pictures += one->pictures;
	sum->found += one->found;
	sum->jumps += one->jumps;
	sum->jump = fmaxf(sum->jump, one->jump);
	sum->leaps += one->leaps;
	sum->hips += one->hips;
	sum->thighs += one->thighs;
	sum->trunk += one->trunk;
	sum->fits += one->fits;
	sum->lies += one->lies;
	sum->shy += one->shy;
	sum->us += one->us;
	sum->us_most = fmax(sum->us_most, one->us_most);
}

// The joints of the table, each with its other side's.
static const struct {
	const char *name;
	uint32_t first, end;
} groups[] = { { "head", JOINT_HEAD, JOINT_HEAD + 1 }, { "trunk", JOINT_HIPS, JOINT_CHEST + 1 }, { "shldr", JOINT_SHOULDER, JOINT_SHOULDER + 2 },
	{ "elbow", JOINT_ELBOW, JOINT_ELBOW + 2 }, { "hand", JOINT_HAND, JOINT_HAND + 2 }, { "hip", JOINT_HIP, JOINT_HIP + 2 },
	{ "knee", JOINT_KNEE, JOINT_KNEE + 2 }, { "ankle", JOINT_ANKLE, JOINT_ANKLE + 2 }, { "toe", JOINT_TOE, JOINT_TOE + 2 },
	{ "all", 0, JOINTS } };
enum { GROUPS = sizeof groups / sizeof groups[0] };

static void print_head(const char *name)
{
	char line[LINE];
	size_t used = put(line, sizeof line, "%-15s: %-16s", name, "mean, cm");
	for (uint32_t i = 0; i < GROUPS; i++)
		used = put_more(line, sizeof line, used, "%6s", groups[i].name);
	(void)put_more(line, sizeof line, used, " | near hip kne ank | jumps leaps most |  hips thigh trunk | off lies shy lost |   us  most");
	printf("%s\n", line);
}

static void print_line(const char *name, const char *more, const Take *take)
{
	char line[LINE];
	const double n = take->found ? (double)take->found : 1.0;
	size_t used = put(line, sizeof line, "  %-20s %10s", name, more);
	double near = 0.0;
	for (uint32_t i = 0; i < GROUPS; i++) {
		double off = 0.0;
		for (uint32_t k = groups[i].first; k < groups[i].end; k++)
			off += take->off[k];
		used = put_more(line, sizeof line, used, "%6.1f", off * 100.0 / n / (double)(groups[i].end - groups[i].first));
	}
	for (uint32_t i = 0; i < JOINTS; i++)
		near += take->near[i];
	const double pair = 100.0 / (2.0 * n);
	used = put_more(line, sizeof line, used, " | %4.0f %3.0f %3.0f %3.0f", near * 100.0 / n / JOINTS,
		(double)(take->near[JOINT_HIP] + take->near[JOINT_HIP + 1]) * pair, (double)(take->near[JOINT_KNEE] + take->near[JOINT_KNEE + 1]) * pair,
		(double)(take->near[JOINT_ANKLE] + take->near[JOINT_ANKLE + 1]) * pair);
	used = put_more(line, sizeof line, used, " | %5.1f %5.2f %4.0f | %5.1f %5.1f %5.1f", take->jumps * 1000.0 / n / JOINTS,
		(double)take->leaps / n, (double)take->jump * 100.0, take->hips * 100.0 / n, take->thighs / n, take->trunk / n);
	(void)put_more(line, sizeof line, used, " | %3.0f %4.1f %3.0f %4u | %4.0f %5.0f", take->fits * 100.0 / n, take->lies * 100.0 / n / JOINTS,
		take->shy * 100.0 / n / JOINTS, (unsigned)(take->pictures - take->found), take->us / PICTURES, take->us_most);
	printf("%s\n", line);
}

typedef enum { BY_TURN, BY_DOING, BY_LENS, BY_DRESS, BY_NOTHING, WAYS } By;

static void print_table(const char *name_of_it, const Take played[FILMS], bool all)
{
	print_head(name_of_it);
	for (uint32_t i = 0; all && i < FILMS; i++) {
		const About is = about(i);
		if (!played[i].done)
			continue;
		char name[60];
		char counted[40];
		(void)put(name, sizeof name, "%.5s%s %.0f %.1fm", doings[is.doing].name, doings[is.doing].feet < 0.1f && doings[is.doing].deep > 0.0f ? "*" : "",
			(double)turns[is.turn], (double)lenses[is.lens].away);
		(void)put(counted, sizeof counted, "%.6s %u/%.0f", dresses[is.dress], (unsigned)played[i].count, (double)floorf(played[i].did));
		print_line(name, counted, &played[i]);
	}
	static const uint32_t many[WAYS] = { TURNS, DOINGS, LENSES, DRESSES_, 1 };
	for (By by = BY_TURN; by < WAYS; by++) {
		for (uint32_t k = 0; k < many[by]; k++) {
			Take sum = { .done = true };
			uint32_t films = 0;
			uint32_t right = 0;
			uint32_t squats = 0;
			for (uint32_t i = 0; i < FILMS; i++) {
				const About is = about(i);
				const uint32_t of[WAYS] = { is.turn, is.doing, is.lens, is.dress, 0 };
				if (of[by] != k || !played[i].done)
					continue;
				const Take *const take = &played[i];
				add(&sum, take);
				films++;
				if (doings[is.doing].deep > 0.0f) {
					squats += (uint32_t)take->did;
					right += take->count < (uint32_t)take->did ? take->count : (uint32_t)take->did;
				}
			}
			sum.us /= films ? films : 1;
			char name[60];
			char counted[40];
			if (by == BY_TURN)
				(void)put(name, sizeof name, "turned by %.0f", (double)turns[k]);
			else
				(void)put(name, sizeof name, "%s", by == BY_DOING ? doings[k].name : by == BY_LENS ? lenses[k].name :
					by == BY_DRESS ? dresses[k] : "all");
			(void)put(counted, sizeof counted, "%u of %u", (unsigned)right, (unsigned)squats);
			print_line(name, counted, &sum);
		}
	}
}

// What the films with the net come to, all together. Whatever makes that a little worse than it was as this was written is told of here (6.99 cm,
// 85.7 of 100, 10.06 mm, 6.70 of 100, 102 of 108; without `learn_cloth` it was 7.19 cm and 98), else it would show in the tables alone: no
// other test holds the net and the tracker together to where the joints are of somebody who wears something, and turns.
static bool holds(const Take played[FILMS])
{
	static const double OFF_MOST = 7.15;
	static const double NEAR_LEAST = 85.0;
	static const double JUMPS_MOST = 10.4;
	static const double LIES_MOST = 7.2;
	static const double COUNTED_LEAST = 0.92;
	Take sum = { .done = true };
	double did = 0.0;
	double counted = 0.0;
	for (uint32_t i = 0; i < FILMS; i++) {
		if (!played[i].done)
			continue;
		add(&sum, &played[i]);
		if (doings[about(i).doing].deep > 0.0f) {
			did += floorf(played[i].did);
			counted += fmin(played[i].count, floorf(played[i].did));
		}
	}
	const double each = (double)(sum.found ? sum.found : 1) * JOINTS;
	double off = 0.0;
	double near = 0.0;
	for (uint32_t i = 0; i < JOINTS; i++) {
		off += sum.off[i] * 100.0 / each;
		near += sum.near[i] * 100.0 / each;
	}
	const double jumps = sum.jumps * 1000.0 / each;
	const double lies = sum.lies * 100.0 / each;
	const bool good = off < OFF_MOST && near > NEAR_LEAST && jumps < JUMPS_MOST && lies < LIES_MOST && counted > COUNTED_LEAST * did;
	printf("%s: views: with the net the joints are %.2f cm off, %.1f of 100 within 10 cm, %.2f mm a picture too restless, %.2f of 100 said to be seen "
		"and aren't there; %.0f squats counted of %.0f\n", good ? "PASS" : "FAIL", off, near, jumps, lies, counted, did);
	return good;
}

int main(int argc, char **argv)
{
	const GlanceKind kind = glance_kind(GLANCE_NET);
	if (argc > 3 && strcmp(argv[1], "look") == 0) {
		static Take take;
		look.on = true;
		look.from = argc > 4 ? (float)atof(argv[4]) : 3.0f;
		look.every = argc > 5 ? (float)atof(argv[5]) : 0.6f;
		play(kind, (uint32_t)atoi(argv[3]) % FILMS, &take, NULL);
		return !stbi_write_png(argv[2], DRAW_WIDTH, DRAW_HEIGHT, 3, sheet.pixels, DRAW_WIDTH * 3);
	}
	const uint32_t wanted = argc > 1 ? (uint32_t)atoi(argv[1]) : 1;
	const uint32_t every = wanted ? wanted : 1;
	const bool all = argc > 2 && strcmp(argv[2], "all") == 0;
	const bool without = argc < 3 || strcmp(argv[2], "with") != 0;
	takes = mmap(NULL, TAKES * FILMS * sizeof *takes, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (takes == MAP_FAILED)
		return 1;
	for (uint32_t process = 0; process < PROCESSES; process++) {
		if (fork() == 0) {
			for (uint32_t i = process * every; i < FILMS; i += PROCESSES * every) {
				if (without)
					play(GLANCE_NONE, i, &takes[WITHOUT * FILMS + i], NULL);
				if (kind != GLANCE_NONE)
					play(kind, i, &takes[WITH * FILMS + i], &takes[ALONE * FILMS + i]);
			}
			_exit(0);
		}
	}
	while (wait(NULL) > 0)
		;
	printf("near: of 100 pictures, those that a joint is within 10 cm in; the hips, the knees and the ankles by themselves, too. jumps: how far a\n"
		"joint moves from one picture to the next beyond the true one, mm; leaps: how many of the 18 by more than 5 cm; most, cm. hips: how far\n"
		"off their height is, cm; thigh, trunk: how far off the thighs' slope and the trunk's lean are, degrees. off: how badly the figure says\n"
		"it fits; lies: of 100 joints, those that are said to be seen and are 15 cm off or more; shy: those that are said to be hidden and\n"
		"are within 10 cm. After the name: the squats counted of those done. us: follow_take's time on this machine.\n");
	if (without)
		print_table("without", &takes[WITHOUT * FILMS], all);
	if (kind != GLANCE_NONE) {
		char name[40];
		print_table(glance_kind_name(kind), &takes[WITH * FILMS], all);
		(void)put(name, sizeof name, "%s alone", glance_kind_name(kind));
		print_table(name, &takes[ALONE * FILMS], false);
	}
	bool done = true;
	for (uint32_t i = 0; i < FILMS; i += every)
		done = done && (!without || takes[WITHOUT * FILMS + i].done) && (kind == GLANCE_NONE || takes[WITH * FILMS + i].done);
	printf("%s\n", done ? "PASS: views: every film was played to its end" : "FAIL: views: every film was played to its end");
	const bool good = kind != GLANCE_NET || every != USUAL_EVERY || holds(&takes[WITH * FILMS]);
	return !done || !good;
}
