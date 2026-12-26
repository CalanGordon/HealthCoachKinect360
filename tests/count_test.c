// Tests what is counted as a repetition with the whole of the tracker before it, on GitHub's machine: somebody drawn (src/scene.c) does
// squats as the coach does, or goes down only a little, or bows, before a sensor that stands where one stands in a home, and
// src/player.c, which is shown their pictures alone, has to count the squats and nothing else, and to say what was wrong with the
// others. tests/reps_test.c does so with joints that are known.
// Then every exercise, as src/film.c has somebody drawn do it: as far as the coach goes, not quite so far, and only a little of the way.
// And lunges as people do them, who lean forward, and may leave their feet where they are.
//   count_test [all]
//   count_test trace <place, from 0> <exercise> <share>
//   count_test trace-squat <place, from 0> <which way to do one, from 0> <tempo, from 0>
//   count_test trace-lunges <which film of them, from 0>
// A line for every film with `all`, and from more places, else for those that go wrong; or one for every picture of the one asked for.

#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include "../src/figure.h"
#include "../src/film.h"
#include "../src/follow.h"
#include "../src/form.h"
#include "../src/moves.h"
#include "../src/player.h"
#include "../src/put.h"
#include "../src/reps.h"
#include "../src/scene.h"
#include "pretend.h"

enum {
	TIMES = 5,
	PROCESSES = 4,
	// A film that goes wrong is drawn again with other noise, so often in all, and is bad if most of them go wrong.
	ROLLS = 9,
};

static const float PI = 3.14159265f;

// Where the sensor stands and who stands before it.
typedef struct {
	const char *name;
	float tall, away, high, down;
	bool table;
} Place;

static const Place places[] = {
	// On a low shelf, from where it looks up, and the feet are below the picture's edge.
	{ "small, low, looks up", 0.76f, 1.70f, 0.55f, -0.095f, false },
	{ "small, low, level", 0.76f, 1.85f, 0.69f, 0.0f, false },
	{ "middling, low", 0.90f, 2.10f, 0.60f, -0.04f, false },
	{ "as usual", 1.00f, 2.50f, 0.90f, 0.04f, false },
	{ "tall, farther off", 1.08f, 2.80f, 0.75f, 0.0f, false },
};
enum { PLACES = sizeof places / sizeof places[0] };

// Where only squats are tried: too near for the head to be in the picture as they stand; and with a table before them that hides their legs.
static const Place cut_places[] = {
	{ "near, the head out", 0.93f, 1.60f, 0.60f, 0.030f, false },
	{ "behind a table", 0.93f, 2.30f, 0.60f, -0.060f, true },
};
enum { SQUAT_PLACES = PLACES + sizeof cut_places / sizeof cut_places[0] };

typedef enum { ARMS_AS_COACH, ARMS_HANG, ARMS_ON_THIGHS, ARMS_TO_SHOE } Arms;

// What they do: a squat so deep, the trunk leaning so much more than the coach's, radians; or a bow so far, with the hips so high, metres
// on a person of 1.75 m, and so far back; the feet so far to either side, or where the coach has them; turned so far to their own right,
// degrees, once they have been seen to stand there; and whether they wear a wide top and wide trousers. Whoever has their hands at a shoe is
// down on the other knee.
typedef struct {
	const char *name;
	// Whether it is one: 1 for yes, 0 for no, -1 where either may be said.
	int counts;
	float squat;
	float bow, hips, back;
	Arms arms;
	float feet, turned;
	bool wide;
} Motion;

static const Motion motions[] = {
	{ "squat, as the coach", 1, 1.0f, 0.0f, 0.0f, 0.0f, ARMS_AS_COACH, 0.0f, 0.0f, false },
	{ "squat, arms hanging", 1, 1.0f, 0.0f, 0.0f, 0.0f, ARMS_HANG, 0.0f, 0.0f, false },
	{ "squat, 0.85 as deep", 1, 0.85f, 0.0f, 0.0f, 0.0f, ARMS_HANG, 0.0f, 0.0f, false },
	{ "squat, 0.7 as deep", 1, 0.70f, 0.0f, 0.0f, 0.0f, ARMS_AS_COACH, 0.0f, 0.0f, false },
	{ "squat, leaning more", 1, 1.0f, 0.30f, 0.0f, 0.0f, ARMS_AS_COACH, 0.0f, 0.0f, false },
	{ "the same, 0.75 deep", 1, 0.75f, 0.36f, 0.0f, 0.0f, ARMS_HANG, 0.0f, 0.0f, false },
	{ "squat, legs together", 1, 1.0f, 0.0f, 0.0f, 0.0f, ARMS_AS_COACH, 0.055f, 0.0f, false },
	{ "the same, arms down", 1, 1.0f, 0.0f, 0.0f, 0.0f, ARMS_HANG, 0.055f, 0.0f, false },
	{ "the same, 0.75 deep", 1, 0.75f, 0.0f, 0.0f, 0.0f, ARMS_HANG, 0.075f, 0.0f, false },
	{ "the same, deeper", 1, 1.18f, 0.0f, 0.0f, 0.0f, ARMS_HANG, 0.055f, 0.0f, false },
	{ "dip, legs together", 0, 0.38f, 0.0f, 0.0f, 0.0f, ARMS_HANG, 0.055f, 0.0f, false },
	{ "bow, legs together", 0, 0.0f, 1.22f, 0.930f, -0.17f, ARMS_HANG, 0.055f, 0.0f, false },
	{ "squat, 0.55 as deep", -1, 0.55f, 0.0f, 0.0f, 0.0f, ARMS_HANG, 0.0f, 0.0f, false },
	{ "dip, 0.4 as deep", 0, 0.40f, 0.0f, 0.0f, 0.0f, ARMS_HANG, 0.0f, 0.0f, false },
	{ "dip, 0.3 as deep", 0, 0.30f, 0.0f, 0.0f, 0.0f, ARMS_HANG, 0.0f, 0.0f, false },
	{ "dip, 0.2 as deep", 0, 0.20f, 0.0f, 0.0f, 0.0f, ARMS_AS_COACH, 0.0f, 0.0f, false },
	{ "bow, 45 degrees", 0, 0.0f, 0.78f, 0.940f, -0.12f, ARMS_HANG, 0.0f, 0.0f, false },
	{ "bow, 70 degrees", 0, 0.0f, 1.22f, 0.930f, -0.17f, ARMS_HANG, 0.0f, 0.0f, false },
	{ "bow, 95 degrees", 0, 0.0f, 1.66f, 0.925f, -0.20f, ARMS_HANG, 0.0f, 0.0f, false },
	{ "bow, hands on thighs", 0, 0.0f, 1.10f, 0.930f, -0.17f, ARMS_ON_THIGHS, 0.0f, 0.0f, false },
	{ "bow, knees soft", 0, 0.0f, 1.30f, 0.860f, -0.20f, ARMS_HANG, 0.0f, 0.0f, false },
	{ "bow, 120 degrees", 0, 0.0f, 2.10f, 0.920f, -0.22f, ARMS_HANG, 0.0f, 0.0f, false },
	{ "bow, to the toes", 0, 0.0f, 2.45f, 0.915f, -0.20f, ARMS_HANG, 0.0f, 0.0f, false },
	{ "squat, turned by 45", 1, 1.0f, 0.0f, 0.0f, 0.0f, ARMS_AS_COACH, 0.0f, 45.0f, false },
	{ "squat, turned by 90", 1, 1.0f, 0.0f, 0.0f, 0.0f, ARMS_AS_COACH, 0.0f, 90.0f, false },
	{ "together, by 45", 1, 1.0f, 0.0f, 0.0f, 0.0f, ARMS_HANG, 0.055f, -45.0f, false },
	{ "together, by 90", 1, 1.0f, 0.0f, 0.0f, 0.0f, ARMS_HANG, 0.055f, -90.0f, false },
	{ "squat, wide clothes", 1, 1.0f, 0.0f, 0.0f, 0.0f, ARMS_AS_COACH, 0.0f, 0.0f, true },
	{ "wide, together", 1, 1.0f, 0.0f, 0.0f, 0.0f, ARMS_HANG, 0.055f, 0.0f, true },
	{ "wide, together, deep", 1, 1.18f, 0.0f, 0.0f, 0.0f, ARMS_AS_COACH, 0.055f, 0.0f, true },
	{ "wide, by 45", 1, 1.0f, 0.0f, 0.0f, 0.0f, ARMS_AS_COACH, 0.055f, 45.0f, true },
	{ "wide, by 90", 1, 1.0f, 0.0f, 0.0f, 0.0f, ARMS_AS_COACH, 0.055f, 90.0f, true },
	{ "dip, wide clothes", 0, 0.42f, 0.0f, 0.0f, 0.0f, ARMS_HANG, 0.055f, 0.0f, true },
	{ "bow, wide clothes", 0, 0.0f, 1.22f, 0.930f, -0.17f, ARMS_HANG, 0.0f, 0.0f, true },
	{ "a shoe, on one knee", 0, 0.0f, 0.79f, 0.500f, -0.05f, ARMS_TO_SHOE, 0.0f, 0.0f, false },
	{ "a shoe, wide clothes", 0, 0.0f, 0.79f, 0.500f, -0.05f, ARMS_TO_SHOE, 0.0f, 0.0f, true },
};
enum { MOTIONS = sizeof motions / sizeof motions[0] };

// Lunges as people do them: leaning forward by so much, radians, turned so far to their own right, degrees, in wide clothes or not; swapping legs each
// time, or with their feet staying where they are for three of them. And somebody who only bobs up and down there, a hand's breadth, which is one at the
// most.
typedef struct {
	const char *name;
	float lean, turned;
	bool wide, stays, bobs;
} Lunges;

static const Lunges lunges[] = {
	{ "lunges, leaning far", 0.55f, 0.0f, false, false, false },
	{ "in wide clothes, too", 0.55f, 0.0f, true, false, false },
	{ "and turned by 30", 0.55f, 30.0f, true, false, false },
	{ "or the other way", 0.55f, -30.0f, true, false, false },
	{ "their feet staying", 0.35f, 0.0f, false, true, false },
	{ "and turned by 30", 0.35f, 30.0f, true, true, false },
	{ "bobs", 0.35f, 0.0f, false, true, true },
	{ "bobs, turned by 30", 0.35f, 30.0f, true, true, true },
};
enum { LUNGES = 2 * sizeof lunges / sizeof lunges[0], LUNGES_EACH = 6, BOBS = 10 };

static const float tempos[] = { 2.6f, 1.3f };
enum { TEMPOS = sizeof tempos / sizeof tempos[0], SQUATS = SQUAT_PLACES * MOTIONS * TEMPOS };

// How far somebody goes in the other exercises, against the coach.
static const float shares[] = { 1.0f, 0.75f, 0.36f };
enum { SHARES = sizeof shares / sizeof shares[0], MOVES_ = MOVES - MOVE_NONE - 1 };

// A body's pose in a few numbers: how high the hips are, how upright the thighs and the trunk, 1 for wholly, and how far the head is
// before the ankles; the lengths as on a person of 1.75 m.
typedef struct {
	float hips, thighs, trunk, ahead;
} Facts;

typedef struct {
	uint32_t count, misses, pictures, found;
	const char *said;
	float most_at, off;
	Facts seen, true_;
	uint32_t wrong;
	bool done;
	// How many the player did, for how many seconds they held it, or kept it up, and of how many; and what the same rules make of where
	// their joints really were.
	float did, held, seconds;
	uint32_t true_count;
	float true_held;
	// What each thing that is looked for came to in the last try, or on average in what is held; as found, and as it was.
	float told[WANTS_MAX], true_told[WANTS_MAX];
} Take;

static Take *takes;
// What the figure goes by (tests/pretend.h).
static GlanceKind told_by;

static void hold_arms(Arms arms, float lean, Pose *pose)
{
	for (int side = LEFT; arms != ARMS_AS_COACH && side <= RIGHT; side++) {
		const float s = side == LEFT ? -1.0f : 1.0f;
		if (arms == ARMS_HANG)
			// Straight down in the room, however the chest leans.
			pose->arm[side] = (Limb){ .a = vec(0.12f * s, -cosf(lean), sinf(lean)), .b = vec(0.04f * s, -cosf(lean) + 0.1f, sinf(lean) + 0.1f) };
		else if (arms == ARMS_TO_SHOE)
			pose->arm[side] = (Limb){ .a = vec(0.12f * s, -0.88f, 0.48f), .b = vec(0.12f * s, -0.88f, 0.48f) };
		else
			pose->arm[side] = (Limb){ .planted = true, .a = vec(0.13f * s, 0.62f, 0.06f), .b = vec(1.0f * s, 0.3f, -0.3f) };
	}
}

// Puts the feet that far to either side, the knees straight ahead.
static void stand_so(float feet, Pose *pose)
{
	for (int side = LEFT; feet > 0.0f && side <= RIGHT; side++) {
		const float s = side == LEFT ? -1.0f : 1.0f;
		pose->leg[side] = (Limb){ .planted = true, .a = vec(s * feet, 0.085f, 0.0f), .b = vec(0.0f, 0.0f, 1.0f) };
		pose->foot[side].out = 0.05f;
	}
}

static void farthest(const Motion *motion, Skeleton *rest, Skeleton *far)
{
	Pose pose;
	move_pose(MOVE_SQUAT, 0.0f, LEFT, &pose);
	stand_so(motion->feet, &pose);
	hold_arms(motion->arms == ARMS_AS_COACH ? ARMS_AS_COACH : ARMS_HANG, 0.0f, &pose);
	figure_solve(&pose, rest);
	if (motion->squat > 0.0f) {
		Skeleton down;
		move_pose(MOVE_SQUAT, 0.46f, LEFT, &pose);
		pose.pitch += 0.6f * motion->bow;
		pose.bend += 0.4f * motion->bow;
		stand_so(motion->feet, &pose);
		hold_arms(motion->arms, pose.pitch + pose.bend, &pose);
		figure_solve(&pose, &down);
		figure_between(rest, &down, motion->squat, far);
		return;
	}
	pose_stand(&pose);
	pose.hips = vec(0.0f, motion->hips, motion->back);
	pose.pitch = 0.62f * motion->bow;
	pose.bend = 0.38f * motion->bow;
	for (int side = LEFT; side <= RIGHT; side++)
		pose.leg[side].a = vec(side == LEFT ? -0.13f : 0.13f, 0.085f, 0.0f);
	stand_so(motion->feet, &pose);
	if (motion->arms == ARMS_TO_SHOE) {
		pose.leg[LEFT] = (Limb){ .planted = true, .a = vec(-0.12f, 0.085f, 0.35f), .b = vec(0.0f, 0.4f, 1.0f) };
		pose.leg[RIGHT] = (Limb){ .planted = true, .a = vec(0.12f, 0.08f, -0.42f), .b = vec(0.0f, -1.0f, 0.4f) };
	}
	hold_arms(motion->arms, motion->bow, &pose);
	figure_solve(&pose, far);
}

static Facts facts_of(const Vec joint[JOINTS], float size)
{
	const Vec trunk = vec_sub(joint[JOINT_CHEST], joint[JOINT_HIPS]);
	float thighs = 0.0f;
	for (uint32_t side = LEFT; side <= RIGHT; side++) {
		const Vec thigh = vec_sub(joint[JOINT_HIP + side], joint[JOINT_KNEE + side]);
		thighs += 0.5f * thigh.y / vec_length(thigh);
	}
	return (Facts){ joint[JOINT_HIPS].y / size, thighs, trunk.y / vec_length(trunk),
		(joint[JOINT_HEAD].z - 0.5f * (joint[JOINT_ANKLE].z + joint[JOINT_ANKLE + 1].z)) / size };
}

static void add_facts(Facts *sum, Facts one)
{
	sum->hips += one.hips;
	sum->thighs += one.thighs;
	sum->trunk += one.trunk;
	sum->ahead += one.ahead;
}

static void share_facts(Facts *sum, float n)
{
	*sum = (Facts){ sum->hips / n, sum->thighs / n, sum->trunk / n, sum->ahead / n };
}

// Of one of the films of lunges.
static const Place *lunge_place(uint32_t film)
{
	return &places[2 + film % 2];
}

// Of one of the films of squats.
static const Place *squat_place(uint32_t film)
{
	const uint32_t place = film / (MOTIONS * TEMPOS);
	return place < PLACES ? &places[place] : &cut_places[place - PLACES];
}

// What the counting makes of a picture.
static bool tracing;
static void trace(const Reps *reps, float seconds, float did);

static void play(const Place *place, const Motion *motion, float tempo, uint32_t seed, Take *take)
{
	static Player player;
	static PlayerView view;
	static uint16_t mm[DEPTH_ROWS * DEPTH_COLUMNS];
	Scene scene;
	scene_usual(&scene);
	scene.tall = place->tall;
	scene.away = place->away;
	scene.high = place->high;
	scene.down = place->down;
	scene.aside = 0.05f;
	scene.troubles = true;
	if (motion->wide)
		dress_wide(&scene);
	if (place->table)
		scene.box[scene.boxes++] = (SceneBox){ vec(-0.35f, 0.0f, 1.15f), vec(0.45f, 0.47f, 1.55f) };
	Skeleton rest;
	Skeleton far;
	farthest(motion, &rest, &far);
	player_start(&player);
	pretend_start(told_by, seed);
	const PlayerTask task = { .move = MOVE_SQUAT, .side = LEFT, .turn = 1, .counting = true };
	player_set(&player, &task);
	// As many pictures a second as the sensor gives, and the tracker gets through on the console.
	const float each = 1.0f / 30.0f;
	const bool turns = motion->turned != 0.0f;
	const float before = turns ? 3.0f : 1.5f;
	const float all = before + (float)TIMES * tempo + 1.2f;
	uint32_t bottoms = 0;
	for (float now = 0.0f; now < all; now += each) {
		const float gone = now - before;
		const bool moving = gone > 0.0f && gone < (float)TIMES * tempo;
		const float share = moving ? 0.5f - 0.5f * cosf(gone / tempo * 2.0f * PI) : 0.0f;
		Skeleton figure;
		Skeleton placed;
		figure_between(&rest, &far, share, &figure);
		Scene sways = scene;
		sways.away += 0.012f * sinf(1.1f * now);
		sways.aside += 0.008f * sinf(0.7f * now);
		const float turning = fminf(fmaxf((now - 0.7f) / 1.0f, 0.0f), 1.0f);
		sways.turned += motion->turned * PI / 180.0f * turning * turning * (3.0f - 2.0f * turning);
		scene_place(&sways, &figure, &placed);
		sways.seed = ++seed;
		scene_see(&sways, &placed, mm, NULL);
		Vec joint[JOINTS];
		follow_joints(&placed, joint);
		pretend_see(joint, place->tall);
		player_take(&player, mm, scene_up(&scene), each, &view);
		take->pictures++;
		take->found += view.body.found;
		take->most_at = fmaxf(take->most_at, view.at);
		take->said = view.say ? view.say : take->said;
		if (tracing)
			trace(&player.reps, gone, moving ? gone / tempo : 0.0f);
		if (share > 0.97f) {
			Vec truth[JOINTS];
			follow_joints(&placed, truth);
			add_facts(&take->true_, facts_of(truth, place->tall));
			add_facts(&take->seen, facts_of(view.body.joint, view.body.size));
			take->off += view.body.off;
			bottoms++;
		}
	}
	share_facts(&take->true_, (float)bottoms);
	share_facts(&take->seen, (float)bottoms);
	take->off /= (float)bottoms;
	take->count = view.count;
	take->misses = view.misses;
	take->done = true;
}

// Adds what each thing looked for in what is held is in a picture, shares of the coach's way or the sign itself.
static void add_told(const Reps *reps, float sum[WANTS_MAX])
{
	for (uint32_t i = 0; reps->holds && i < reps->form.count; i++)
		sum[i] += reps->form.wants[i].kind == WANT_GOES ? 100.0f * form_gone(&reps->form, &reps->seen_form, i, true) : reps->seen_form.sign[i];
}

static void trace(const Reps *reps, float seconds, float did)
{
	static uint32_t misses;
	static uint32_t count;
	const Try *const try_ = &reps->try_;
	const FormSeen *const seen = &reps->seen_form;
	const bool far = !reps->swaps || reps->at > 0.5f;
	printf("%6.2f s, %5.2f done: at %5.2f, end %2d, unlike %.2f, lacks %u, held %.1f, try %2d %5.2f %5.2f from %5.2f for %.2f%s%s",
		(double)seconds, (double)did, (double)reps->at, reps->end, (double)reps->unlike, (unsigned)reps->lacks, (double)reps->held,
		try_->side, (double)try_->out, (double)try_->signs, (double)reps->try_from, (double)try_->lasts, try_->over ? ", over" : "",
		reps->settled ? "" : ", unsettled");
	for (uint32_t i = 0; i < reps->form.count; i++) {
		printf(" | %s %.2f", form_sign_name(reps->form.wants[i].sign), (double)seen->sign[i]);
		if (reps->form.wants[i].kind == WANT_GOES)
			printf(" %.0f%%", 100.0 * (double)form_gone(&reps->form, seen, i, far));
		if (!seen->seen[i])
			printf(" unseen");
	}
	printf(" | %u counted%s, %u not%s\n", (unsigned)reps->count, reps->count != count ? " <-" : "", (unsigned)reps->misses,
		reps->misses != misses ? " <-" : "");
	misses = reps->misses;
	count = reps->count;
}

// The one foot so far back and the hips down by so much, shares of the coach's; the trunk leaning by `lean`, radians.
static void lunge_at(int back, float step, float down, float lean, Skeleton *figure)
{
	Pose pose;
	move_pose(MOVE_LUNGE, 0.0f, LEFT, &pose);
	pose.hips = vec(0.0f, 0.948f - 0.385f * down, -0.34f * step);
	pose.pitch = lean;
	for (int side = LEFT; side <= RIGHT; side++) {
		const float behind = side == back ? step : 0.0f;
		const float out = side == LEFT ? -1.0f : 1.0f;
		pose.leg[side] = (Limb){ .planted = true, .a = vec(0.10f * out, 0.085f + 0.10f * behind, -0.80f * behind),
			.b = vec((side == back ? 0.05f : 0.10f) * out, -1.1f * behind, 1.0f) };
		pose.foot[side].pitch = 0.95f * behind;
	}
	hold_arms(ARMS_HANG, lean, &pose);
	figure_solve(&pose, figure);
}

static void play_lunges(const Place *place, const Lunges *way, uint32_t seed, Take *take)
{
	static Player player;
	static PlayerView view;
	static uint16_t mm[DEPTH_ROWS * DEPTH_COLUMNS];
	const float each = 1.0f / 30.0f;
	const float before = 3.0f;
	const float tempo = way->bobs ? 1.5f : 2.6f;
	const uint32_t of = way->bobs ? BOBS : LUNGES_EACH;
	Scene scene;
	scene_usual(&scene);
	scene.tall = place->tall;
	scene.away = place->away;
	scene.high = place->high;
	scene.down = place->down;
	scene.aside = 0.05f;
	scene.troubles = true;
	if (way->wide)
		dress_wide(&scene);
	player_start(&player);
	pretend_start(told_by, seed);
	const PlayerTask task = { .move = MOVE_LUNGE, .side = LEFT, .turn = 1, .counting = true };
	player_set(&player, &task);
	for (float now = 0.0f; now < before + (float)of * tempo + 1.0f; now += each) {
		const float gone = (now - before) / tempo;
		const uint32_t number = gone > 0.0f ? (uint32_t)gone : 0;
		const bool moving = gone > 0.0f && number < of;
		const float t = moving ? gone - (float)number : 0.0f;
		// Out and back, with a moment's rest at either end.
		const float share = 0.5f - 0.5f * cosf(PI * fminf((t < 0.5f ? t : 1.0f - t) / 0.38f, 1.0f));
		const uint32_t together = way->bobs ? BOBS : 3;
		const float step = !moving ? 0.0f : !way->stays || number % together == (t < 0.5f ? 0 : together - 1) ? share : 1.0f;
		// Nobody stands as tall with their feet apart.
		const float down = way->bobs ? 0.36f * step + 0.20f * share : fmaxf(0.92f * share, way->stays ? 0.21f * step : 0.0f);
		Skeleton figure;
		Skeleton placed;
		lunge_at((way->stays ? number / together : number) % 2 ? RIGHT : LEFT, 0.85f * step, down, 0.05f + (way->lean - 0.05f) * share, &figure);
		Scene sways = scene;
		sways.away += 0.012f * sinf(1.1f * now);
		sways.aside += 0.008f * sinf(0.7f * now);
		const float turning = fminf(fmaxf((now - 0.7f) / 1.0f, 0.0f), 1.0f);
		sways.turned += way->turned * PI / 180.0f * turning * turning * (3.0f - 2.0f * turning);
		scene_place(&sways, &figure, &placed);
		sways.seed = ++seed;
		scene_see(&sways, &placed, mm, NULL);
		Vec joint[JOINTS];
		follow_joints(&placed, joint);
		pretend_see(joint, place->tall);
		player_take(&player, mm, scene_up(&scene), each, &view);
		take->pictures++;
		take->found += view.body.found;
		take->said = view.say ? view.say : take->said;
		if (tracing)
			trace(&player.reps, now - before, fmaxf(gone, 0.0f));
	}
	take->count = view.count;
	take->misses = view.misses;
	take->done = true;
}

// One of the exercises, so much of the way.
static void play_move(const Place *place, MoveId move, float share, uint32_t seed, Take *take)
{
	static Player player;
	static PlayerView view;
	static Film film;
	static uint16_t mm[DEPTH_ROWS * DEPTH_COLUMNS];
	const float each = 1.0f / 30.0f;
	const float before = 1.5f;
	const float all = before + fminf(fmaxf(5.0f * move_get(move)->seconds, 10.0f), 24.0f);
	film_start(&film);
	film.scene.tall = place->tall;
	film.scene.away = place->away;
	film.scene.high = place->high;
	film.scene.down = place->down;
	film.scene.aside = 0.05f;
	film.scene.troubles = true;
	film.far = share;
	film.pictures = seed;
	player_start(&player);
	pretend_start(told_by, seed);
	static Reps truth;
	Body really = { .found = true, .size = place->tall };
	for (uint32_t i = 0; i < JOINTS; i++)
		really.seen[i] = 1.0f;
	reps_start(&truth, move, LEFT);
	uint32_t held = 0;
	PlayerTask task = { .move = MOVE_NONE, .side = LEFT, .turn = 1, .counting = false };
	for (float now = 0.0f; now < all; now += each) {
		if (now >= before) {
			task.move = move;
			task.counting = true;
			film_show(&film, move, LEFT);
		}
		player_set(&player, &task);
		Skeleton placed;
		film_next(&film, each, mm, &placed);
		follow_joints(&placed, really.joint);
		pretend_see(really.joint, place->tall);
		player_take(&player, mm, scene_up(&film.scene), each, &view);
		if (now < before)
			continue;
		(void)reps_take(&truth, &really, each);
		if (now > before + 3.0f) {
			add_told(&player.reps, take->told);
			add_told(&truth, take->true_told);
			held++;
		}
		take->pictures++;
		take->found += view.body.found;
		take->most_at = fmaxf(take->most_at, view.at);
		take->off += view.body.off;
		if (tracing)
			trace(&player.reps, now - before, film_reps(&film));
		// While they get into it they may be told that they aren't yet.
		take->said = now > before + 4.0f && view.say ? view.say : take->said;
	}
	take->off /= (float)take->pictures;
	take->count = view.count;
	take->misses = view.misses;
	for (uint32_t i = 0; i < WANTS_MAX; i++) {
		take->told[i] = truth.holds ? take->told[i] / (float)held : view.told[i];
		take->true_told[i] = truth.holds ? take->true_told[i] / (float)held : truth.told[i];
	}
	take->did = film_reps(&film);
	take->held = view.held;
	take->true_count = truth.count;
	take->true_held = truth.held;
	take->seconds = all - before - (float)film.over - 0.3f;
	take->done = true;
}

static unsigned passed;
static unsigned failed;

static void note(bool good, bool all, const char *line)
{
	passed += good;
	failed += !good;
	if (all || !good)
		printf("%s %s\n", good ? "  ok" : "FAIL", line);
}

// One of `wrong` draws in ROLLS: only what most of them get wrong is.
static void note_film(bool good, uint32_t wrong, bool all, const char *line)
{
	if (!good && wrong * 2 < ROLLS) {
		printf(" luck %s, wrong in %u of %d draws\n", line, (unsigned)wrong, ROLLS);
		note(true, false, line);
		return;
	}
	note(good, all, line);
}

static bool squats_good(uint32_t film, const Take *take)
{
	const Motion *const motion = &motions[film / TEMPOS % MOTIONS];
	const uint32_t least = motion->counts == 1 ? TIMES : 0;
	const uint32_t most = motion->counts == 0 ? 0 : TIMES;
	// Whoever bows is told so, in one way or the other where their arms or their chest hide the knees; and whoever goes down only a
	// little that; and nobody of what they did right. Hardly going down at all may pass for standing about, and in wide clothes less than
	// half-way does: what is seen of them then is mostly their clothes.
	const bool dips = motion->squat > 0.0f;
	const char *const say = dips ? "Go a little lower" : "Bend your knees, not your back";
	const bool so = take->said && (strcmp(take->said, say) == 0 || (!dips && strcmp(take->said, "Keep your chest up") == 0));
	const bool hardly = dips && motion->squat < (motion->wide ? 0.45f : 0.35f);
	// And of a knee on the floor any of it is right.
	const bool knee = motion->arms == ARMS_TO_SHOE;
	const bool told = motion->counts == 1 ? !take->said : motion->counts < 0 || so || knee || (!take->said && hardly);
	return take->done && take->count >= least && take->count <= most && told;
}

static void judge_squats(bool all)
{
	printf("At the bottom, as found and as it is: the hips' height, metres on a person of 1.75 m; how upright the thighs and the trunk are, 1 for\n"
		"wholly; how far the head is before the ankles; and how badly the figure fits.\n");
	for (uint32_t i = 0; i < SQUATS; i++) {
		const Take *const take = &takes[i];
		const Place *const place = squat_place(i);
		const Motion *const motion = &motions[i / TEMPOS % MOTIONS];
		char line[400];
		(void)put(line, sizeof line, "%-21s %-22s %.1f s: %u of %d, %u not, \"%s\", at %5.2f | hips %.2f %.2f, thighs %5.2f %5.2f, "
			"trunk %5.2f %5.2f, head %5.2f %5.2f | off %.2f, found %u of %u", place->name, motion->name, (double)tempos[i % TEMPOS],
			(unsigned)take->count, TIMES, (unsigned)take->misses, take->said ? take->said : "", (double)take->most_at,
			(double)take->seen.hips, (double)take->true_.hips, (double)take->seen.thighs, (double)take->true_.thighs,
			(double)take->seen.trunk, (double)take->true_.trunk, (double)take->seen.ahead, (double)take->true_.ahead,
			(double)take->off, (unsigned)take->found, (unsigned)take->pictures);
		note_film(squats_good(i, take), take->wrong, all, line);
	}
}

// All that somebody does counts, but for one at the most.
static bool lunges_good(const Lunges *way, const Take *take)
{
	return take->done && (way->bobs ? take->count <= 1 : take->count + 1 >= LUNGES_EACH && take->count <= LUNGES_EACH);
}

static void judge_lunges(bool all, uint32_t first)
{
	printf("Lunges as people do them\n");
	for (uint32_t i = 0; i < LUNGES; i++) {
		const Take *const take = &takes[first + i];
		char line[200];
		(void)put(line, sizeof line, "%-21s %-22s: %u of %d, %u not, \"%s\" | found %u of %u", lunge_place(i)->name, lunges[i / 2].name,
			(unsigned)take->count, lunges[i / 2].bobs ? 1 : LUNGES_EACH, (unsigned)take->misses, take->said ? take->said : "", (unsigned)take->found, (unsigned)take->pictures);
		note_film(lunges_good(&lunges[i / 2], take), take->wrong, all, line);
	}
}

// Whether a third as far as the coach is no repetition: of strength, whatever its list says, but for calf raises, whose way is so short.
static bool strict(MoveId move)
{
	return move_get(move)->kind == KIND_STRENGTH && move != MOVE_CALF_RAISE;
}

// The feet are out of sight from the first place, and so is all of whoever lies there.
static bool out_of_sight(uint32_t place, MoveId move)
{
	return place == 0 && move_get(move)->mat;
}

static bool move_good(MoveId move, float share, const Take *take)
{
	const bool counts = move_get(move)->reps > 0;
	uint32_t listed;
	(void)form_wants(move, &listed);
	if (counts && share > 0.5f) {
		// Whoever does it as the coach does has every one of them counted, and hears nothing; so does whoever goes nearly as far, if
		// that is enough by where their joints are.
		const float did = share < 1.0f ? fminf(take->did, (float)take->true_count) : take->did;
		return take->done && fabsf((float)take->count - did) <= (did > 12.0f ? 2.05f : 1.55f) && (share < 1.0f || !take->said);
	}
	if (counts)
		return take->done && (!strict(move) || take->count == 0);
	return take->done && (listed == 0 || (fabsf(take->held - take->true_held) <= (move_get(move)->mat ? 0.35f : 0.2f) * take->seconds &&
		(share < 1.0f || take->held > 0.75f * take->seconds)));
}

static void judge_moves(bool all, uint32_t of_places)
{
	printf("Every exercise, so much of the coach's way: counted of what was done, and by where the joints really were, or held of so many\n"
		"seconds, and the same; what was said; and what each thing that is looked for came to, as found and as it was\n");
	uint32_t lying = 0;
	uint32_t lying_wrong = 0;
	for (uint32_t i = 0; i < of_places * MOVES_ * SHARES; i++) {
		const Take *const take = &takes[SQUATS + i];
		const uint32_t where = PLACES - 1 - i / (MOVES_ * SHARES);
		const MoveId move = (MoveId)(MOVE_NONE + 1 + i / SHARES % MOVES_);
		if (out_of_sight(where, move))
			continue;
		const float share = shares[i % SHARES];
		const bool counts = move_get(move)->reps > 0;
		const bool mat = move_get(move)->mat;
		uint32_t listed;
		(void)form_wants(move, &listed);
		char line[300];
		size_t used = put(line, sizeof line, "%-21s %-13s %.2f: ", places[where].name, move_key(move), (double)share);
		used = counts ? put_more(line, sizeof line, used, "%3u of %4.1f, %2u, %2u not", (unsigned)take->count, (double)take->did,
			(unsigned)take->true_count, (unsigned)take->misses)
			: put_more(line, sizeof line, used, "%4.1f s of %4.1f, %4.1f", (double)take->held, (double)take->seconds, (double)take->true_held);
		used = put_more(line, sizeof line, used, ", \"%s\", at %5.2f", take->said ? take->said : "", (double)take->most_at);
		for (uint32_t k = 0; k < listed; k++)
			used = put_more(line, sizeof line, used, ", %.0f %.0f", (double)take->told[k], (double)take->true_told[k]);
		(void)put_more(line, sizeof line, used, " | off %.2f, found %u of %u", (double)take->off, (unsigned)take->found,
			(unsigned)take->pictures);
		const bool good = move_good(move, share, take);
		if (mat) {
			lying++;
			lying_wrong += !good;
			if (all || !good)
				printf("%s %s\n", good ? "  ok" : "poor", line);
			continue;
		}
		note_film(good, take->wrong, all, line);
	}
	// The tracker knows less of whoever lies there.
	char what[120];
	(void)put(what, sizeof what, "%u of %u films of exercises on the mat go wrong, and 1 in 10 may", (unsigned)lying_wrong, (unsigned)lying);
	note(lying_wrong * 10 <= lying, true, what);
}

// One film of all of them, by its number, with one draw of the noise or another; and whether it went as it should. The lunges come last.
static bool play_film(uint32_t film, uint32_t roll, uint32_t first_lunges, Take *take)
{
	const uint32_t seed = (film + 1) * 100000 + roll * 1000;
	if (film < SQUATS) {
		play(squat_place(film), &motions[film / TEMPOS % MOTIONS], tempos[film % TEMPOS], seed, take);
		return squats_good(film, take);
	}
	if (film >= first_lunges) {
		play_lunges(lunge_place(film - first_lunges), &lunges[(film - first_lunges) / 2], seed, take);
		return lunges_good(&lunges[(film - first_lunges) / 2], take);
	}
	const uint32_t k = film - SQUATS;
	const uint32_t where = PLACES - 1 - k / (MOVES_ * SHARES);
	const MoveId move = (MoveId)(MOVE_NONE + 1 + k / SHARES % MOVES_);
	if (out_of_sight(where, move))
		return true;
	play_move(&places[where], move, shares[k % SHARES], seed, take);
	// Of those on the mat 1 in 10 may go wrong as it is.
	return move_get(move)->mat || move_good(move, shares[k % SHARES], take);
}

int main(int argc, char **argv)
{
	const bool all = argc > 1 && strcmp(argv[1], "all") == 0;
	told_by = glance_kind(GLANCE_NET);
	if (argc > 4 && strcmp(argv[1], "trace") == 0) {
		static Take take;
		tracing = true;
		play_move(&places[(uint32_t)atoi(argv[2]) % PLACES], move_find(argv[3]), (float)atof(argv[4]), 100000, &take);
		return 0;
	}
	if (argc > 4 && strcmp(argv[1], "trace-squat") == 0) {
		static Take take;
		const uint32_t i = ((uint32_t)atoi(argv[2]) * MOTIONS + (uint32_t)atoi(argv[3])) * TEMPOS + (uint32_t)atoi(argv[4]);
		if (i >= SQUATS)
			return 1;
		tracing = true;
		printf("%s, %s, %.1f s\n", squat_place(i)->name, motions[i / TEMPOS % MOTIONS].name, (double)tempos[i % TEMPOS]);
		play(squat_place(i), &motions[i / TEMPOS % MOTIONS], tempos[i % TEMPOS], (i + 1) * 100000, &take);
		return 0;
	}
	if (argc > 2 && strcmp(argv[1], "trace-lunges") == 0) {
		static Take take;
		const uint32_t i = (uint32_t)atoi(argv[2]) % LUNGES;
		tracing = true;
		printf("%s, %s\n", lunge_place(i)->name, lunges[i / 2].name);
		play_lunges(lunge_place(i), &lunges[i / 2], (i + 1) * 100000, &take);
		return 0;
	}
	const uint32_t of_places = all ? PLACES : 1;
	const uint32_t first_lunges = SQUATS + of_places * MOVES_ * SHARES;
	const uint32_t takes_all = first_lunges + LUNGES;
	takes = mmap(NULL, takes_all * sizeof *takes, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (takes == MAP_FAILED)
		return 1;
	for (uint32_t process = 0; process < PROCESSES; process++) {
		if (fork() == 0) {
			for (uint32_t i = process; i < takes_all; i += PROCESSES) {
				if (play_film(i, 0, first_lunges, &takes[i]))
					continue;
				uint32_t wrong = 1;
				for (uint32_t roll = 1; roll < ROLLS; roll++) {
					static Take again;
					again = (Take){ .done = false };
					wrong += !play_film(i, roll, first_lunges, &again);
				}
				takes[i].wrong = wrong;
			}
			_exit(0);
		}
	}
	while (wait(NULL) > 0)
		;
	judge_squats(all);
	judge_moves(all, of_places);
	judge_lunges(all, first_lunges);
	printf("%u passed, %u failed\n", passed, failed);
	return failed != 0;
}
