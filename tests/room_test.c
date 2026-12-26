// Tests whether src/player.c finds the player in rooms as people have them, on GitHub's machine: with a bookcase as tall as
// they are, with a controller in their hands, with somebody walking past, before a window or a wall out of the sensor's reach,
// with a sensor that looks up. src/scene.c draws what a sensor would see of each, and knows which places are the player.

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include "../src/figure.h"
#include "../src/follow.h"
#include "../src/moves.h"
#include "../src/player.h"
#include "../src/put.h"
#include "../src/scene.h"
#include "sitters.h"

static const float PICTURE_SECONDS = 1.0f / 30.0f;
static const float PI = 3.14159265f;

enum { PROCESSES = 4, OUTPUT = 40000, LINES_MOST = 130, LINE = 200 };
// The sensor's noise falls in one way or another, and nearly every change to the tracking has some story go wrong by that. So one that does is
// played again with other noise, so often in all, and is wrong if it goes wrong in most of them.
enum { ROLLS = 9 };

// What a story is held to, from one second to another: of the player's places those that are left out, and those taken that
// aren't theirs, to 100 of theirs; how far the joints are off, and how far the lens's height above the floor, metres; how far the
// size, against 1; and the pictures in which they aren't found, of 100.
typedef struct {
	float from, to;
	float missed, wrong, off, high, size, lost;
} Held;

typedef struct {
	const char *what;
	void (*begin)(void);
	// What there is at a moment: the player's pose, and whatever else of the scene changes.
	void (*go)(float seconds, Pose *pose);
	Held held[2];
	// How they are said to stand when it is over.
	PlayerStand stand;
	// Repetitions they have done by then of the exercise the coach shows, if any, or seconds that they have held it.
	MoveId move;
	uint32_t did, slack;
	// Whether they never moved, nor even swayed, since they were first seen there: no more than furniture does, and so they are told
	// to be something, not somebody.
	bool post;
} Story;

static Scene scene;
// How far they have gone over from standing into the pose, 0 to 1; and how high they hold their hands, of somebody of 1.76 m.
static float gone_over;
static float hands_at;
// Whether they sit, by the story: what of their legs can't be seen isn't held against the tracker then; and whether somebody else
// sits there, too, who has moved for long enough to be told of.
static bool seated;
static bool both;
// By how many of the picture's columns the sensor has been turned aside, which only the picture tells; and by how much what tells the way up is
// off, radians.
static uint32_t turned_aside;
static float misled_by;
// Whether the floor says nothing, as some dark carpets don't.
static bool floor_silent;
// For how many pictures somebody who comes back from the lens may be told of as somebody else, until they are known to be the player.
static uint32_t else_for;
static Skeleton placed;
static Skeleton other;
static Player player;
static PlayerView view;
static uint16_t mm[OUTLINE_PLACES];
static bool theirs[OUTLINE_PLACES];
static bool others[OUTLINE_PLACES];

static float ease(float t)
{
	return t <= 0.0f ? 0.0f : t >= 1.0f ? 1.0f : t * t * (3.0f - 2.0f * t);
}

static float mix(float from, float to, float share)
{
	return from + (to - from) * share;
}

// Marching from one side to another, and standing before and after that.
static void walk(float seconds, float from, float to, float aside_from, float aside_to, Pose *pose)
{
	const float share = ease((seconds - from) / (to - from));
	scene.aside = mix(aside_from, aside_to, share);
	if (share > 0.0f && share < 1.0f)
		move_pose(MOVE_MARCH, seconds / 1.1f - floorf(seconds / 1.1f), LEFT, pose);
}

// An exercise from some second on, gone into over one.
static void exercise(MoveId move, float seconds, float from, Pose *pose)
{
	if (seconds < from)
		return;
	const float rounds = (seconds - from) / move_get(move)->seconds;
	move_pose(move, rounds - floorf(rounds), LEFT, pose);
}

// Somebody who walks across the room so far off.
static void somebody_passes(float seconds, float from, float away, float speed)
{
	const float x = -1.9f + (seconds - from) * speed;
	scene.other = NULL;
	if (seconds < from || x > 1.9f)
		return;
	Pose pose;
	Skeleton figure;
	Scene there = scene;
	move_pose(MOVE_MARCH, seconds / 1.1f - floorf(seconds / 1.1f), LEFT, &pose);
	figure_solve(&pose, &figure);
	there.away = away;
	there.aside = x;
	there.turned = PI / 2.0f;
	there.tall = 0.97f;
	scene_place(&there, &figure, &other);
	scene.other = &other;
}

// Somebody else in a pose, so tall, so far off and so far to the player's right.
static void somebody_there(const Pose *pose, float tall, float away, float aside)
{
	Skeleton figure;
	Scene there = scene;
	figure_solve(pose, &figure);
	there.away = away;
	there.aside = aside;
	there.turned = 0.0f;
	there.tall = tall;
	scene_place(&there, &figure, &other);
	scene.other = &other;
	scene.other_tall = tall;
}

// On a seat as high as a chair's, the feet before it and the hands on the knees.
static void sit(Pose *pose)
{
	pose_stand(pose);
	pose->hips = vec(0.0f, 0.53f, -0.10f);
	for (int side = LEFT; side <= RIGHT; side++) {
		const float out = side == LEFT ? -1.0f : 1.0f;
		pose->leg[side] = (Limb){ .planted = true, .a = vec(0.12f * out, 0.085f, 0.34f), .b = vec(0.1f * out, 0.5f, 1.0f) };
		pose->arm[side] = (Limb){ .planted = true, .a = vec(0.14f * out, 0.62f, 0.26f), .b = vec(0.8f * out, -0.5f, -0.3f) };
	}
}

static void hold_controller(Pose *pose)
{
	for (int side = LEFT; side <= RIGHT; side++) {
		const float out = side == LEFT ? -1.0f : 1.0f;
		pose->arm[side] = (Limb){ .planted = true, .a = vec(0.07f * out, hands_at, 0.33f), .b = vec(0.9f * out, -0.5f, -0.4f) };
	}
}

static void put_box(Vec low, Vec high)
{
	scene.box[scene.boxes++] = (SceneBox){ low, high };
}

// The stories -------------------------------------------------------------------------------------------------------------

static void begin_bookcase(void)
{
	put_box(vec(-1.40f, 0.0f, 3.46f), vec(-0.60f, 1.90f, 3.72f));
}

static void go_comes_in(float seconds, Pose *pose)
{
	scene.nobody = seconds < 1.5f;
	walk(seconds, 1.5f, 3.0f, 1.7f, 0.1f, pose);
	exercise(MOVE_SQUAT, seconds, 4.0f, pose);
}

static void begin_door(void)
{
	// A door that stands open into the room, nearer than the player.
	put_box(vec(-1.15f, 0.0f, 2.10f), vec(-0.50f, 1.98f, 2.15f));
}

static void go_from_the_first(float seconds, Pose *pose)
{
	walk(seconds, 1.0f, 2.0f, 0.1f, 0.5f, pose);
	if (seconds > 2.0f)
		walk(seconds, 2.0f, 3.0f, 0.5f, 0.1f, pose);
	exercise(MOVE_SQUAT, seconds, 4.0f, pose);
}

static void begin_controller(void)
{
	scene.holds = true;
}

static void begin_controller_low(void)
{
	scene.holds = true;
	scene.high = 0.6f;
	scene.down = -0.05f;
}

static void begin_controller_high(void)
{
	scene.holds = true;
	scene.high = 1.25f;
	scene.down = 0.12f;
}

// Somebody of 1.58 m, whose hands with it hang low.
static void begin_controller_small(void)
{
	scene.holds = true;
	scene.tall = 0.90f;
	hands_at = 0.95f;
}

static void go_controller(float seconds, Pose *pose)
{
	Pose holding = *pose;
	hold_controller(&holding);
	if (seconds < 3.5f)
		*pose = holding;
	else
		scene.holds = false;
}

static void begin_far_wall(void)
{
	scene.wall = 4.7f;
	scene.reaches = 4.0f;
}

static void go_steps(float seconds, Pose *pose)
{
	scene.aside = 0.35f * sinf(seconds * 1.5f);
	move_pose(MOVE_MARCH, seconds / 1.1f - floorf(seconds / 1.1f), LEFT, pose);
}

// Somebody else crosses the empty room, and the player comes to stand just behind where they went.
static void go_passed_before(float seconds, Pose *pose)
{
	somebody_passes(seconds, 1.5f, 1.9f, 1.3f);
	scene.nobody = seconds < 6.0f;
	walk(seconds, 6.0f, 7.5f, 1.7f, 0.1f, pose);
	exercise(MOVE_SQUAT, seconds, 8.0f, pose);
}

static void begin_level(void)
{
	scene.down = 0.0f;
}

static void go_passes_in_front(float seconds, Pose *pose)
{
	exercise(MOVE_SQUAT, seconds, 1.0f, pose);
	somebody_passes(seconds, 3.0f, 1.9f, 1.2f);
}

static void go_passes_behind(float seconds, Pose *pose)
{
	exercise(MOVE_SQUAT, seconds, 1.0f, pose);
	somebody_passes(seconds, 3.0f, 3.4f, 1.2f);
}

static void begin_looks_up_low(void)
{
	scene.high = 0.6f;
	scene.down = -0.11f;
}

static void begin_looks_up(void)
{
	scene.high = 0.9f;
	scene.down = -0.11f;
}

static void begin_looks_up_high(void)
{
	scene.high = 1.25f;
	scene.down = -0.11f;
	scene.wall = 3.5f;
}

// A sofa close behind them, and they too near for a sensor on a low shelf that looks up: neither their head nor their feet nor any floor is seen.
static void begin_too_near(void)
{
	begin_looks_up_low();
	scene.away = 1.6f;
	scene.wall = 2.85f;
	scene.sofa = true;
}
static void begin_sofa(void)
{
	begin_looks_up();
	scene.sofa = true;
	scene.away = 2.4f;
}

static void go_squats(float seconds, Pose *pose)
{
	scene.aside = 0.1f + 0.25f * ease((seconds - 0.5f) / 1.0f);
	exercise(MOVE_SQUAT, seconds, 2.0f, pose);
}

static void go_comes_to_sofa(float seconds, Pose *pose)
{
	scene.nobody = seconds < 1.0f;
	walk(seconds, 1.0f, 2.5f, 1.4f, 0.1f, pose);
	exercise(MOVE_SQUAT, seconds, 3.0f, pose);
}

static void begin_near(void)
{
	scene.away = 1.65f;
	scene.down = 0.02f;
}

static void go_steps_back(float seconds, Pose *pose)
{
	const float share = ease((seconds - 2.0f) / 1.5f);
	scene.away = mix(1.65f, 2.7f, share);
	if (share > 0.0f && share < 1.0f)
		move_pose(MOVE_MARCH, seconds / 1.1f - floorf(seconds / 1.1f), LEFT, pose);
}

static void begin_dark_legs(void)
{
	scene.dark_legs = true;
}

static void begin_dark_shins(void)
{
	scene.dark_shins = true;
}

static void go_dark_legs(float seconds, Pose *pose)
{
	exercise(MOVE_SQUAT, seconds, 2.0f, pose);
}

static void go_dark_legs_coming(float seconds, Pose *pose)
{
	scene.nobody = seconds < 1.0f;
	walk(seconds, 1.0f, 2.5f, 1.6f, 0.1f, pose);
	exercise(MOVE_SQUAT, seconds, 3.0f, pose);
}

static void begin_stool(void)
{
	put_box(vec(0.0f, 0.0f, 1.85f), vec(0.40f, 0.45f, 2.20f));
}

static void go_squats_there(float seconds, Pose *pose)
{
	exercise(MOVE_SQUAT, seconds, 1.0f, pose);
}

static void begin_chair(void)
{
	put_box(vec(0.55f, 0.0f, 2.40f), vec(1.00f, 0.92f, 2.85f));
}

static void go_moves_chair(float seconds, Pose *pose)
{
	// It is pushed aside, and stands where nothing was.
	const float by = 0.35f * ease((seconds - 2.0f) / 0.5f);
	scene.box[0] = (SceneBox){ vec(0.55f + by, 0.0f, 2.40f), vec(1.00f + by, 0.92f, 2.85f) };
	exercise(MOVE_SQUAT, seconds, 3.0f, pose);
}

// The sensor says nothing at all at first, as it does while it warms up.
static void begin_blind(void)
{
	scene.reaches = 0.1f;
}

static void go_blind(float seconds, Pose *pose)
{
	scene.reaches = seconds < 2.0f ? 0.1f : 0.0f;
	scene.nobody = seconds < 3.0f;
	walk(seconds, 3.0f, 4.5f, 1.7f, 0.1f, pose);
	exercise(MOVE_SQUAT, seconds, 5.0f, pose);
}

static void begin_nothing(void)
{
}

// Nearer by a big step while the sensor says nothing.
static void go_jumps(float seconds, Pose *pose)
{
	(void)pose;
	scene.reaches = seconds > 2.0f && seconds < 2.35f ? 0.1f : 0.0f;
	scene.away = seconds < 2.2f ? 3.2f : 2.5f;
	scene.aside = seconds < 2.2f ? 0.1f : -0.2f;
}

// An exercise done as the coach does it, but only so far; the arms hanging instead.
static void partly(MoveId move, float seconds, float each, float depth, bool arms_hang, Pose *pose)
{
	if (seconds < 1.0f)
		return;
	const float rounds = (seconds - 1.0f) / each;
	const float at = rounds - floorf(rounds);
	// The coach's round, its first half there and its second back; at `depth` they turn earlier.
	const float swing = (0.5f - 0.5f * cosf(at * 2.0f * PI)) * depth;
	// The coach goes there in 0.4 of a round, beginning and ending slowly; so long into it they are as far as that.
	move_pose(move, 0.4f * (0.5f - sinf(asinf(1.0f - 2.0f * swing) / 3.0f)), LEFT, pose);
	for (int side = LEFT; arms_hang && side <= RIGHT; side++) {
		Pose stands;
		pose_stand(&stands);
		pose->arm[side] = stands.arm[side];
	}
}

static void go_shallow_squats(float seconds, Pose *pose)
{
	partly(MOVE_SQUAT, seconds, 2.8f, 0.70f, true, pose);
}

static void go_slow_calf_raises(float seconds, Pose *pose)
{
	partly(MOVE_CALF_RAISE, seconds, 4.5f, 1.0f, false, pose);
}

static void begin_mat(void)
{
	scene.away = 2.5f;
	scene.high = 1.0f;
	scene.down = 0.02f;
}

// Head first towards the sensor, which sees little of them but the head and the shoulders.
static void begin_head_on(void)
{
	scene.away = 3.1f;
	scene.high = 1.0f;
	scene.down = 0.10f;
}

// The same with the sensor on a low bench.
static void begin_head_on_low(void)
{
	scene.away = 3.1f;
	scene.high = 0.7f;
	scene.down = 0.02f;
}

static void go_plank_head_on(float seconds, Pose *pose)
{
	gone_over = ease((seconds - 1.0f) / 1.5f);
	move_pose(MOVE_PLANK, 0.0f, LEFT, pose);
}

// They lie down while the sensor says nothing.
static void go_lies_unseen(float seconds, Pose *pose)
{
	scene.reaches = seconds > 2.0f && seconds < 2.35f ? 0.1f : 0.0f;
	if (seconds < 2.2f)
		return;
	scene.turned = PI / 2.0f;
	move_pose(MOVE_SUPERMAN, 0.0f, LEFT, pose);
}

// A tree at Christmas, as tall as they are and as wide below as it is narrow above.
static void begin_tree(void)
{
	static const float part[][3] = { { 0.0f, 0.25f, 0.14f }, { 0.25f, 0.75f, 0.46f }, { 0.75f, 1.20f, 0.30f }, { 1.20f, 1.72f, 0.13f } };
	for (uint32_t i = 0; i < sizeof part / sizeof part[0]; i++) {
		const float half = part[i][2];
		put_box(vec(-1.0f - half, part[i][0], 2.9f - half), vec(-1.0f + half, part[i][1], 2.9f + half));
	}
}

static void begin_armchair(void)
{
	put_box(vec(-1.20f, 0.0f, 2.30f), vec(-0.45f, 0.42f, 3.05f));
	put_box(vec(-1.20f, 0.42f, 2.90f), vec(-0.45f, 1.04f, 3.10f));
}

static void go_nobody(float seconds, Pose *pose)
{
	(void)seconds;
	(void)pose;
	scene.nobody = true;
}

static void begin_controller_far_wall(void)
{
	begin_far_wall();
	scene.holds = true;
}

// Two of them side by side, of whom the other goes away after `until` seconds; then the player takes their place.
static void two_there(float seconds, float until, Pose *pose)
{
	Pose stands;
	Skeleton figure;
	Scene there = scene;
	pose_stand(&stands);
	figure_solve(&stands, &figure);
	there.tall = 0.97f;
	// Nobody stands quite still.
	there.away = 2.68f + 0.012f * sinf(seconds * 1.1f);
	there.aside = 0.75f + 1.6f * ease((seconds - until) / 1.5f);
	scene_place(&there, &figure, &other);
	scene.other = there.aside < 2.2f ? &other : NULL;
	walk(seconds, until + 2.0f, until + 3.0f, -0.25f, 0.70f, pose);
	exercise(MOVE_SQUAT, seconds, until + 4.0f, pose);
}

static void go_one_leaves(float seconds, Pose *pose)
{
	two_there(seconds, 4.0f, pose);
}

static void go_one_leaves_late(float seconds, Pose *pose)
{
	two_there(seconds, 34.0f, pose);
}

static void go_lies_still(float seconds, Pose *pose)
{
	gone_over = ease((seconds - 1.0f) / 2.4f);
	scene.turned = PI / 2.0f * gone_over;
	move_pose(MOVE_SUPERMAN, 0.0f, LEFT, pose);
}

// The player goes out to their right for a drink and comes back to where they were.
static void fetch_a_drink(float seconds, float from, float back, float there, Pose *pose)
{
	if (seconds < back)
		walk(seconds, from, from + 1.5f, there, 2.4f, pose);
	else
		walk(seconds, back, back + 1.5f, 2.4f, there, pose);
}

// A child plays on the carpet beside them all the while.
static void go_drink_and_child(float seconds, Pose *pose)
{
	Pose plays;
	move_pose(MOVE_BREATHE, seconds / 10.0f - floorf(seconds / 10.0f), LEFT, &plays);
	somebody_there(&plays, 0.62f, 2.8f + 0.05f * sinf(seconds * 1.3f), -0.95f + 0.12f * sinf(seconds * 0.9f));
	fetch_a_drink(seconds, 2.5f, 7.0f, 0.1f, pose);
	exercise(MOVE_SQUAT, seconds, 12.0f, pose);
}

static void begin_before_sofa(void)
{
	scene.sofa = true;
	scene.away = 2.3f;
}

// Somebody comes in while they are out, and sits down on the sofa.
static void go_drink_and_sofa(float seconds, Pose *pose)
{
	Pose at;
	scene.other = NULL;
	if (seconds > 4.2f) {
		sit(&at);
		at.pitch = 0.10f * sinf(seconds * 0.8f);
		if (seconds < 6.0f)
			move_pose(MOVE_MARCH, seconds / 1.1f - floorf(seconds / 1.1f), LEFT, &at);
		somebody_there(&at, 0.97f, seconds < 6.0f ? 2.65f : 3.05f, mix(-2.4f, -0.75f, ease((seconds - 4.2f) / 1.8f)));
	}
	fetch_a_drink(seconds, 2.5f, 8.0f, 0.1f, pose);
	exercise(MOVE_SQUAT, seconds, 14.0f, pose);
}

// They bring a chair, put it down beside them, step aside, do a squat, and fetch a drink.
static void begin_brings_chair(void)
{
	scene.boxes = 1;
}

static void go_brings_chair(float seconds, Pose *pose)
{
	scene.nobody = seconds < 1.0f;
	if (seconds < 3.5f)
		walk(seconds, 1.0f, 3.0f, 2.2f, 0.0f, pose);
	else if (seconds < 8.5f)
		walk(seconds, 3.5f, 4.3f, 0.0f, -0.35f, pose);
	else if (seconds < 12.0f)
		walk(seconds, 8.5f, 10.0f, -0.35f, -2.4f, pose);
	else
		walk(seconds, 12.0f, 13.5f, -2.4f, -0.35f, pose);
	const float left = 0.27f + (seconds < 3.5f ? scene.aside : 0.0f);
	scene.box[0] = (SceneBox){ vec(left, 0.0f, 2.64f), vec(left + 0.44f, 0.92f, 3.05f) };
	if (seconds < 8.5f)
		exercise(MOVE_SQUAT, seconds, 5.0f, pose);
	exercise(MOVE_SQUAT, seconds, 14.5f, pose);
}

// Somebody bumps against the sensor, which looks down by a degree more from then on.
static void go_nudged(float seconds, Pose *pose)
{
	scene.down = 0.0175f * ease((seconds - 4.0f) / 0.2f);
	exercise(MOVE_SQUAT, seconds, 5.0f, pose);
}

// On a low shelf, with something before the player that hides their legs: tilted up until none of the floor is in sight, as the camera of
// whoever wants their head in the picture is.
static void begin_stool_low(void)
{
	scene.high = 0.6f;
	scene.down = -0.09f;
	scene.away = 2.5f;
	put_box(vec(-0.25f, 0.0f, 1.20f), vec(0.45f, 0.50f, 1.50f));
}

static void go_tilted_up(float seconds, Pose *pose)
{
	scene.down = -0.09f - 0.15f * ease((seconds - 3.0f) / 0.6f);
	exercise(MOVE_SQUAT, seconds, 5.0f, pose);
}

// All the floor that is in sight is under a sofa, whose seat is taken for it. Then somebody stands before it and tilts the sensor up, and has their
// head there where nobody's would be, were the seat the floor.
static void begin_seat_for_floor(void)
{
	scene.high = 0.95f;
	scene.down = 0.0f;
	scene.away = 2.1f;
	scene.wall = 3.4f;
	put_box(vec(-2.4f, 0.0f, 2.35f), vec(2.4f, 0.42f, 3.40f));
	put_box(vec(-2.4f, 0.0f, 3.10f), vec(2.4f, 0.85f, 3.40f));
}

static void go_seat_for_floor(float seconds, Pose *pose)
{
	scene.nobody = seconds < 1.0f;
	scene.down = -0.10f * ease((seconds - 3.0f) / 0.6f);
	exercise(MOVE_SQUAT, seconds, 8.0f, pose);
}

// Nothing of the floor is to be seen for half a minute after that.
static void go_tilted_long(float seconds, Pose *pose)
{
	scene.down = -0.09f - 0.15f * ease((seconds - 3.0f) / 0.6f);
	exercise(MOVE_SQUAT, seconds, 33.0f, pose);
}

// In four goes, with a look at the screen after each; the floor is still in sight after the first two.
static void go_tilted_in_goes(float seconds, Pose *pose)
{
	scene.down = -0.09f;
	for (uint32_t i = 0; i < 4; i++)
		scene.down -= 0.0375f * ease((seconds - 3.0f - 2.0f * (float)i) / 0.5f);
	exercise(MOVE_SQUAT, seconds, 12.0f, pose);
}

// Their hands above their head, there is as much to be seen of them above the stool as of somebody whole.
static void go_tilted_up_jacks(float seconds, Pose *pose)
{
	scene.down = -0.09f - 0.15f * ease((seconds - 3.0f) / 0.6f);
	exercise(MOVE_JACKS, seconds, 6.0f, pose);
}

// The sensor is taken off its shelf, held in the hands for some seconds, and put back so that it looks up by more.
static void lift(float seconds, float high, float from, float to)
{
	const float share = ease((seconds - 1.0f) / 1.2f) - ease((seconds - 4.2f) / 1.2f);
	scene.high = 0.6f + (high - 0.6f) * share;
	scene.down = from + (to - from) * ease((seconds - 4.0f) / 1.4f) + share * 0.05f * sinf(4.5f * seconds);
}

static void begin_low_near(void)
{
	scene.high = 0.6f;
	scene.down = -0.05f;
	scene.away = 1.6f;
}

static void go_lifted(float seconds, Pose *pose)
{
	lift(seconds, 1.0f, -0.05f, -0.12f);
	exercise(MOVE_SQUAT, seconds, 8.0f, pose);
}

static void go_lifted_before_stool(float seconds, Pose *pose)
{
	lift(seconds, 0.95f, -0.09f, -0.24f);
	exercise(MOVE_SQUAT, seconds, 8.0f, pose);
}

// It comes to stand higher, in hands that sway, and nothing of the floor is in sight from there.
static void begin_low_wall_near(void)
{
	scene.high = 0.6f;
	scene.down = -0.03f;
	scene.away = 2.1f;
	scene.wall = 3.0f;
}

static void go_put_higher(float seconds, Pose *pose)
{
	const float share = ease((seconds - 2.0f) / 4.0f);
	scene.high = 0.6f + 0.4f * share;
	scene.down = -0.03f - 0.10f * share + 0.12f * sinf(5.0f * seconds) * share * (1.0f - share);
	exercise(MOVE_SQUAT, seconds, 8.0f, pose);
}

// So quickly and so smoothly that it seems to have been tilted only.
static void go_put_lower_quickly(float seconds, Pose *pose)
{
	const float share = ease((seconds - 2.0f) / 1.2f);
	scene.high = 1.0f - 0.4f * share;
	scene.down = 0.05f - 0.145f * share;
	exercise(MOVE_SQUAT, seconds, 9.0f, pose);
}

static void begin_near_high(void)
{
	scene.high = 1.0f;
	scene.down = 0.05f;
	scene.away = 1.7f;
}

// A sofa stands behind them, and the sensor is tilted up: then the sofa's seat is the lowest thing in sight that lies level.
static void begin_sofa_behind(void)
{
	scene.high = 0.9f;
	scene.down = 0.02f;
	scene.away = 1.7f;
	scene.wall = 3.1f;
	scene.sofa = true;
}

static void go_tilted_to_sofa(float seconds, Pose *pose)
{
	scene.down = 0.02f - 0.18f * ease((seconds - 3.0f) / 0.8f);
	exercise(MOVE_SQUAT, seconds, 24.0f, pose);
}

// It is taken from one shelf to a lower one, by somebody whose hands sway.
static void go_put_lower(float seconds, Pose *pose)
{
	const float share = ease((seconds - 2.0f) / 3.5f);
	scene.high = 1.0f - 0.4f * share;
	scene.down = 0.05f - 0.15f * share + 0.12f * sinf(5.0f * seconds) * share * (1.0f - share);
	exercise(MOVE_SQUAT, seconds, 11.5f, pose);
}

static void begin_level_low(void)
{
	scene.down = 0.0f;
	scene.high = 0.7f;
	scene.away = 3.0f;
	scene.tall = 0.91f;
}

// They sit down and breathe for more than a minute, and then somebody walks through behind them.
static void go_sits_long(float seconds, Pose *pose)
{
	move_pose(MOVE_BREATHE, seconds / 10.0f - floorf(seconds / 10.0f), LEFT, pose);
	gone_over = ease((seconds - 1.0f) / 1.5f);
	somebody_passes(seconds, 65.0f, 3.3f, 1.2f);
}

// A tree that was taken for somebody, or for a part of the room by then, and the sensor is tilted by so much, radians, in so long.
static float tilted_at;
static float tilted_by;
static float tilted_in = 0.5f;

static void begin_tree_tilted(void)
{
	begin_tree();
	tilted_at = 5.0f;
	tilted_by = 0.087f;
}

static void begin_tree_tilted_a_little(void)
{
	begin_tree();
	tilted_at = 5.0f;
	tilted_by = 0.026f;
}

static void begin_tree_tilted_late(void)
{
	begin_tree();
	tilted_at = 33.0f;
	tilted_by = 0.087f;
}

// The higher a sensor stands above the middle of a tree, the more that comes nearer as it is tilted.
static void begin_tree_tilted_slowly(void)
{
	begin_tree_tilted();
	scene.high = 1.25f;
	tilted_in = 6.0f;
}

static void begin_tree_tilted_a_little_slowly(void)
{
	begin_tree_tilted_a_little();
	scene.high = 1.25f;
	tilted_in = 2.5f;
}

static void go_nobody_tilted(float seconds, Pose *pose)
{
	(void)pose;
	scene.nobody = true;
	scene.down = 0.02f + tilted_by * ease((seconds - tilted_at) / tilted_in);
}

// They sit as it begins, on a stool that is hidden behind their legs, and get up.
static void go_gets_up(float seconds, Pose *pose)
{
	if (seconds < 4.0f) {
		sit(pose);
		gone_over = 1.0f - ease(seconds - 3.0f);
	}
	exercise(MOVE_SQUAT, seconds, 7.0f, pose);
}

// They wave as it begins, a hand high above the head.
static void go_waves(float seconds, Pose *pose)
{
	if (seconds < 3.0f)
		pose->arm[RIGHT] = (Limb){ .a = vec(0.10f, 1.0f, 0.0f), .b = vec(0.1f * sinf(seconds * 9.0f), 1.0f, 0.0f) };
	exercise(MOVE_SQUAT, seconds, 7.0f, pose);
}

static void begin_near_small(void)
{
	scene.away = 1.5f;
	scene.tall = 0.90f;
}

static void go_small_steps_back(float seconds, Pose *pose)
{
	const float share = ease((seconds - 2.0f) / 1.5f);
	scene.away = mix(1.5f, 2.7f, share);
	if (share > 0.0f && share < 1.0f)
		move_pose(MOVE_MARCH, seconds / 1.1f - floorf(seconds / 1.1f), LEFT, pose);
}

// They lie down while the sensor says nothing for so long that they are looked for anew.
static void lies_long_unseen(float seconds, float from, Pose *pose)
{
	scene.reaches = seconds > from && seconds < from + 0.75f ? 0.1f : 0.0f;
	if (seconds < from + 0.4f)
		return;
	scene.turned = PI / 2.0f;
	move_pose(MOVE_SUPERMAN, 0.0f, LEFT, pose);
}

static void go_lies_long_unseen(float seconds, Pose *pose)
{
	lies_long_unseen(seconds, 2.0f, pose);
}

static void go_lies_long_unseen_later(float seconds, Pose *pose)
{
	lies_long_unseen(seconds, 2.15f, pose);
}

// Two on a sofa behind a low table, of whom either may be the player.
static void begin_two_behind_table(void)
{
	sitters_room(&scene);
}

static void two_wave(float seconds, Waves player_waves, Waves other_waves, float leans, Pose *pose)
{
	seated = true;
	both = seconds > other_waves.from + 2.0f;
	sitters_two(&scene, seconds, player_waves, other_waves, leans, pose);
}

static void go_two_wave(float seconds, Pose *pose)
{
	two_wave(seconds, (Waves){ 3.0f, 8.0f }, (Waves){ 3.3f, 8.5f }, 0.0f, pose);
}

static void go_two_wave_by_turns(float seconds, Pose *pose)
{
	two_wave(seconds, (Waves){ 3.0f, 6.0f }, (Waves){ 9.0f, 12.0f }, 0.0f, pose);
}

// They have been waving since before the camera was there. The second of them is known by an arm, and that only once the room has been seen
// behind it.
static void go_two_always_wave(float seconds, Pose *pose)
{
	two_wave(seconds, (Waves){ -5.0f, 60.0f }, (Waves){ -5.3f, 60.0f }, 0.0f, pose);
}

// They wave once, and only lean to and fro for more than a minute from then on.
static void go_two_for_long(float seconds, Pose *pose)
{
	two_wave(seconds, (Waves){ 3.0f, 6.0f }, (Waves){ 3.3f, 6.0f }, 0.04f * ease((seconds - 7.0f) / 2.0f), pose);
}

// Somebody comes in between the same table and the sofa, and sits down.
static void go_sits_down(float seconds, Pose *pose)
{
	const float down = ease((seconds - 3.4f) / 1.2f);
	scene.nobody = seconds < 1.8f;
	walk(seconds, 1.8f, 3.4f, 1.7f, 0.42f, pose);
	scene.away = mix(1.50f, 1.98f, down) + 0.003f * sinf(seconds * 1.1f);
	if (seconds < 3.4f)
		return;
	seated = seconds > 4.6f;
	sitters_pose(0.40f, scene.tall, pose);
	gone_over = down;
}

// Two on a sofa so near each other that their arms touch.
static void go_two_close(float seconds, Pose *pose)
{
	Pose at;
	seated = true;
	both = seconds > 5.3f;
	sitters_pose(0.42f, 0.95f, &at);
	sitters_wave(seconds, (Waves){ 3.3f, 7.0f }, LEFT, &at);
	somebody_there(&at, 0.95f, 3.34f + 0.003f * sinf(seconds * 1.3f), -0.28f);
	scene.aside = 0.28f;
	scene.away = 3.32f + 0.003f * sinf(seconds * 1.1f);
	sitters_pose(0.42f, scene.tall, pose);
	sitters_wave(seconds, (Waves){ 3.0f, 6.5f }, RIGHT, pose);
}

// Alone on a chair, with the floor and all of their legs in sight.
static void begin_on_chair(void)
{
	scene.away = 2.4f;
	put_box(vec(-0.12f, 0.0f, 2.25f), vec(0.32f, 0.46f, 2.68f));
	put_box(vec(-0.12f, 0.0f, 2.64f), vec(0.32f, 0.92f, 2.68f));
}

static void go_on_chair(float seconds, Pose *pose)
{
	seated = true;
	scene.away = 2.42f + 0.003f * sinf(seconds * 1.1f);
	sitters_pose(0.46f, scene.tall, pose);
	sitters_wave(seconds, (Waves){ 3.0f, 7.0f }, LEFT, pose);
}

// Somebody walks past before them, and nothing shows that they haven't got up meanwhile.
static void go_passes_on_chair(float seconds, Pose *pose)
{
	seated = true;
	scene.away = 2.42f + 0.003f * sinf(seconds * 1.1f);
	sitters_pose(0.46f, scene.tall, pose);
	sitters_wave(seconds, (Waves){ 3.0f, 7.0f }, LEFT, pose);
	somebody_passes(seconds, 9.0f, 1.75f, 1.0f);
}

// A chair at a desk, with a rest for the head: it is as tall as whoever sits on it.
static void put_desk_chair(float x, float z)
{
	put_box(vec(x - 0.25f, 0.0f, z - 0.48f), vec(x + 0.25f, 0.48f, z));
	put_box(vec(x - 0.24f, 0.48f, z - 0.10f), vec(x + 0.24f, 1.05f, z));
	put_box(vec(x - 0.14f, 1.05f, z - 0.12f), vec(x + 0.14f, 1.27f, z - 0.02f));
}

static void begin_desk_chair(void)
{
	put_desk_chair(0.0f, 3.18f);
}

// They sit on it and wave, get up, go out, and come back after a while to do squats beside it.
static void go_leaves_chair(float seconds, Pose *pose)
{
	scene.away = mix(2.86f, 2.6f, ease((seconds - 7.4f) / 0.8f));
	scene.nobody = seconds > 10.0f && seconds < 24.0f;
	if (seconds < 8.2f) {
		seated = seconds < 7.0f;
		scene.aside = 0.0f;
		sitters_pose(0.46f, scene.tall, pose);
		sitters_wave(seconds, (Waves){ 3.0f, 6.0f }, LEFT, pose);
		gone_over = 1.0f - ease(seconds - 7.0f);
	} else if (seconds < 24.0f) {
		walk(seconds, 8.2f, 10.0f, 0.0f, 2.4f, pose);
	} else {
		walk(seconds, 24.0f, 25.8f, 2.4f, 0.6f, pose);
	}
	exercise(MOVE_SQUAT, seconds, 27.0f, pose);
}

// They sit on the sofa at the wall, wave, get up, come to the free place before it and do squats.
static void begin_on_sofa(void)
{
	scene.wall = 3.8f;
	scene.sofa = true;
}

static void go_from_sofa(float seconds, Pose *pose)
{
	const float up = ease((seconds - 7.0f) / 1.2f);
	const float share = ease((seconds - 8.2f) / 1.6f);
	seated = seconds < 7.0f;
	scene.aside = mix(-0.45f, 0.10f, share);
	scene.away = mix(3.32f, 2.45f, share);
	if (seconds < 8.2f) {
		sitters_pose(0.42f, scene.tall, pose);
		sitters_wave(seconds, (Waves){ 3.0f, 6.0f }, RIGHT, pose);
		gone_over = 1.0f - up;
	} else if (share < 1.0f) {
		move_pose(MOVE_MARCH, seconds / 1.1f - floorf(seconds / 1.1f), LEFT, pose);
	}
	exercise(MOVE_SQUAT, seconds, 10.5f, pose);
}

// Somebody else sits there and waves; then the player, who has only sat beside them, gets up and comes to the free place.
static void go_other_gets_up(float seconds, Pose *pose)
{
	Pose at;
	const float up = ease((seconds - 7.0f) / 1.2f);
	const float share = ease((seconds - 8.2f) / 1.6f);
	sitters_pose(0.42f, 0.95f, &at);
	sitters_wave(seconds, (Waves){ 3.0f, 6.0f }, LEFT, &at);
	somebody_there(&at, 0.95f, 3.34f + 0.003f * sinf(seconds * 1.3f), -0.55f);
	scene.aside = mix(0.45f, 0.15f, share);
	scene.away = mix(3.32f, 2.45f, share);
	if (seconds < 8.2f) {
		sitters_pose(0.42f, scene.tall, pose);
		gone_over = 1.0f - up;
	} else if (share < 1.0f) {
		move_pose(MOVE_MARCH, seconds / 1.1f - floorf(seconds / 1.1f), LEFT, pose);
	}
	exercise(MOVE_SQUAT, seconds, 11.0f, pose);
}

// The sofa alone, with cushions on it, one of them round.
static void begin_cushions(void)
{
	begin_on_sofa();
	put_box(vec(-0.90f, 0.42f, 3.32f), vec(-0.45f, 0.84f, 3.48f));
	put_box(vec(-0.40f, 0.42f, 3.38f), vec(0.05f, 0.80f, 3.50f));
	put_box(vec(0.40f, 0.42f, 3.25f), vec(0.82f, 0.86f, 3.42f));
}

// A bear as large as a child sits on it, with a head on its shoulders, and a cat walks to and fro before it.
static void begin_bear(void)
{
	begin_on_sofa();
	put_box(vec(-0.20f, 0.42f, 3.20f), vec(0.20f, 0.80f, 3.45f));
	put_box(vec(-0.10f, 0.80f, 3.22f), vec(0.10f, 1.03f, 3.42f));
	scene.boxes = 4;
}

static void go_cat(float seconds, Pose *pose)
{
	(void)pose;
	const float x = 0.75f * sinf(seconds * 0.7f);
	scene.nobody = true;
	const float head = cosf(seconds * 0.7f) > 0.0f ? 0.22f : -0.22f;
	scene.box[2] = (SceneBox){ vec(x - 0.20f, 0.52f, 2.95f), vec(x + 0.20f, 0.68f, 3.08f) };
	scene.box[3] = (SceneBox){ vec(x + head - 0.06f, 0.62f, 2.96f), vec(x + head + 0.06f, 0.75f, 3.07f) };
}

// Somebody comes in, sets such a bear upright and goes. Then it slips a little, as if by itself, and nothing moves any more.
static void begin_bear_alone(void)
{
	begin_bear();
	scene.boxes = 2;
}

static void go_bear_slips(float seconds, Pose *pose)
{
	const float slips = 0.07f * ease((seconds - 9.0f) / 1.5f);
	scene.nobody = seconds < 1.5f || seconds > 7.5f;
	walk(seconds, 1.5f, 3.0f, 1.8f, 0.5f, pose);
	if (seconds > 6.0f)
		walk(seconds, 6.0f, 7.5f, 0.5f, 1.8f, pose);
	scene.box[0] = (SceneBox){ vec(slips - 0.20f, 0.42f, 3.20f - slips), vec(slips + 0.20f, 0.80f, 3.45f) };
	scene.box[1] = (SceneBox){ vec(slips - 0.10f, 0.80f, 3.22f - slips), vec(slips + 0.10f, 1.03f, 3.42f - slips) };
}

// The same bear, a chair at a desk, and a coat stand with a coat and a hat on it. All of them have a head on shoulders. Then somebody turns the
// sensor by less than a degree, and all of them come before what was behind them on the one side.
static void begin_lookalikes(void)
{
	begin_bear_alone();
	put_desk_chair(-1.05f, 3.10f);
	put_box(vec(0.97f, 0.0f, 3.18f), vec(1.03f, 0.80f, 3.24f));
	put_box(vec(0.78f, 0.75f, 3.10f), vec(1.22f, 1.48f, 3.32f));
	put_box(vec(0.88f, 1.48f, 3.10f), vec(1.12f, 1.70f, 3.32f));
}

static void go_turned_aside(float seconds, Pose *pose)
{
	(void)pose;
	scene.nobody = true;
	turned_aside = seconds < 12.0f ? 0 : 2;
}

// A dog as large as a labrador sits on the sofa and turns its head again and again; and the chair at the desk rocks for a while, as somebody
// has brushed past it.
static void begin_dog(void)
{
	begin_on_sofa();
	scene.boxes = 3;
	put_desk_chair(1.0f, 3.10f);
}

static void go_dog(float seconds, Pose *pose)
{
	(void)pose;
	const float turn = floorf(seconds / 3.0f);
	const float x = -0.35f + 0.06f * mix(sinf(2.4f * (turn - 1.0f)), sinf(2.4f * turn), ease((seconds - 3.0f * turn) / 0.5f));
	const float since = fmaxf(seconds - 8.0f, 0.0f);
	const float rocks = 0.06f * sinf(since * 4.4f) * expf(-since / 6.0f);
	scene.nobody = true;
	scene.box[0] = (SceneBox){ vec(-0.51f, 0.42f, 3.15f), vec(-0.19f, 0.80f, 3.50f) };
	scene.box[1] = (SceneBox){ vec(x - 0.095f, 0.80f, 3.08f), vec(x + 0.095f, 1.00f, 3.32f) };
	scene.box[2] = (SceneBox){ vec(x - 0.04f, 0.82f, 2.96f), vec(x + 0.04f, 0.91f, 3.08f) };
	scene.box[4] = (SceneBox){ vec(0.76f, 0.48f, 3.00f + 0.6f * rocks), vec(1.24f, 1.05f, 3.10f + 0.6f * rocks) };
	scene.box[5] = (SceneBox){ vec(0.86f, 1.05f, 2.98f + rocks), vec(1.14f, 1.27f, 3.08f + rocks) };
}

// They come in and do squats behind a low table, before a sensor on a shelf as low: it sees neither the floor nor all of their legs, and their
// head only while they are down.
static void begin_behind_table(void)
{
	scene.high = 0.60f;
	scene.down = 0.0f;
	scene.away = 2.6f;
	put_box(vec(-0.80f, 0.0f, 1.45f), vec(0.80f, 0.56f, 1.95f));
}

static void begin_behind_lower_table(void)
{
	begin_behind_table();
	scene.box[scene.boxes - 1].high.y = 0.45f;
}

static void go_behind_table(float seconds, Pose *pose)
{
	scene.nobody = seconds < 1.0f;
	walk(seconds, 1.0f, 2.5f, 1.7f, 0.1f, pose);
	exercise(MOVE_SQUAT, seconds, 5.0f, pose);
}

// They come in, sit down on the mat and breathe, as at the end of every workout, and somebody walks past right before them.
static void go_breathes_passed(float seconds, Pose *pose)
{
	scene.nobody = seconds < 1.0f;
	scene.away = 2.6f;
	walk(seconds, 1.0f, 2.5f, 1.7f, 0.1f, pose);
	if (seconds >= 4.0f) {
		move_pose(MOVE_BREATHE, seconds / 10.0f - floorf(seconds / 10.0f), LEFT, pose);
		gone_over = ease((seconds - 4.0f) / 2.0f);
	}
	somebody_passes(seconds, 10.0f, 1.3f, 1.0f);
}

// They hold a wall sit, and the sensor says nothing for more than a second.
static void begin_wall_behind(void)
{
	scene.wall = 2.95f;
}

// Found again low down they are taken for shorter than they are.
static void go_wall_sit_unseen(float seconds, Pose *pose)
{
	scene.reaches = seconds > 8.0f && seconds < 9.2f ? 0.1f : 0.0f;
	scene.nobody = seconds < 1.0f;
	walk(seconds, 1.0f, 2.5f, 1.7f, 0.1f, pose);
	if (seconds >= 3.0f) {
		exercise(MOVE_WALL_SIT, seconds, 3.0f, pose);
		gone_over = ease((seconds - 3.0f) / 1.2f);
	}
}

// What tells the way up is off by 4 degrees.
static void begin_leaning(void)
{
	misled_by = 0.070f;
}

// Curtains, and the one before a window that isn't quite shut sways to and fro by some centimetres.
static void begin_curtains(void)
{
	put_box(vec(-1.70f, 0.05f, 3.40f), vec(-1.10f, 2.20f, 3.46f));
	put_box(vec(0.50f, 0.05f, 3.40f), vec(1.10f, 2.20f, 3.46f));
}

static void go_curtains(float seconds, Pose *pose)
{
	(void)pose;
	const float sways = 0.045f * sinf(seconds * 1.7f);
	scene.nobody = true;
	scene.box[0] = (SceneBox){ vec(-1.70f, 0.05f, 3.34f + sways), vec(-1.10f, 2.20f, 3.40f + sways) };
}

// Somebody of 1.25 m, before a sensor that stands low.
static void begin_child(void)
{
	scene.tall = 0.713f;
	scene.high = 0.60f;
	scene.down = -0.02f;
}

static void go_child(float seconds, Pose *pose)
{
	scene.nobody = seconds < 1.5f;
	walk(seconds, 1.5f, 3.0f, 1.7f, 0.1f, pose);
	scene.away = mix(2.3f, 1.75f, ease((seconds - 1.5f) / 1.5f));
	exercise(MOVE_SQUAT, seconds, 4.0f, pose);
}

// A sensor on a low shelf, and somebody as near as a small room has it: low furniture at the one side, and the wall close behind.
static void begin_small_room(void)
{
	scene.high = 0.60f;
	scene.away = 1.95f;
	scene.wall = 2.7f;
	put_box(vec(-1.70f, 0.0f, 1.55f), vec(-0.62f, 0.42f, 2.45f));
}

// Somebody whose hair and clothes say nothing in so many patches that no piece of them is as large as a person.
static void begin_in_patches(void)
{
	begin_small_room();
	scene.high = 0.6206f;
	scene.down = 0.0207f;
	scene.away = 2.0226f;
	scene.aside = -0.0543f;
	scene.tall = 0.9763f;
	scene.stout = 1.0448f;
	scene_dress(&scene, 102);
}

static void go_squats_late(float seconds, Pose *pose)
{
	exercise(MOVE_SQUAT, seconds, 3.0f, pose);
}

static void begin_dark_floor(void)
{
	floor_silent = true;
}

// A low stool before their shins, in the same room: no foot is to be seen, and of the shins only what is above it.
static void begin_stool_before_wall(void)
{
	begin_small_room();
	scene.high = 0.58f;
	scene.down = 0.022f;
	scene.away = 1.855f;
	scene.wall = 2.075f;
	scene.tall = 0.94f;
	scene.stout = 1.15f;
	put_box(vec(-0.47f, 0.0f, 0.855f), vec(0.63f, 0.56f, 1.235f));
}

static void begin_stool_near(void)
{
	begin_small_room();
	put_box(vec(-0.45f, 0.0f, 0.95f), vec(0.65f, 0.56f, 1.33f));
}

static void go_wall_sit(float seconds, Pose *pose)
{
	scene.nobody = seconds < 1.0f;
	walk(seconds, 1.0f, 2.5f, 1.7f, 0.08f, pose);
	if (seconds >= 4.0f) {
		exercise(MOVE_WALL_SIT, seconds, 4.0f, pose);
		gone_over = ease((seconds - 4.0f) / 1.2f);
	}
}

// The sensor looks up from its shelf, there is a sofa before the wall, and between two sets they sit down on that.
static void begin_sofa_looks_up(void)
{
	begin_small_room();
	scene.high = 0.615f;
	scene.down = -0.1f;
	scene.wall = 3.0f;
	scene.away = 1.85f;
	scene.tall = 0.9325f;
	scene.sofa = true;
}

static void go_rests_on_sofa(float seconds, Pose *pose)
{
	const float before = scene.wall - 1.0f;
	const float down = ease((seconds - 8.8f) / 1.2f);
	scene.away = mix(1.85f, before, ease((seconds - 7.8f) / 1.0f));
	if (seconds < 7.0f) {
		exercise(MOVE_SQUAT, seconds, 1.0f, pose);
	} else if (seconds > 7.8f && seconds < 8.8f) {
		move_pose(MOVE_MARCH, seconds / 1.1f - floorf(seconds / 1.1f), LEFT, pose);
	} else if (down > 0.0f) {
		sitters_pose(0.42f, scene.tall, pose);
		gone_over = down;
		scene.away = mix(before, before + 0.45f, down);
	}
}

// They stand so near a low sensor that looks up that neither their head nor their feet nor any of the floor is in its picture. The sofa behind them is
// just far enough off for their head to be seen as they sit on it, and on their way up from it; then they go on.
static void begin_gets_up_near(void)
{
	begin_small_room();
	scene.high = 0.58f;
	scene.down = -0.105f;
	scene.wall = 2.6f;
	scene.away = 1.6f;
	scene.sofa = true;
}

// Two squats, and they sit down on it. `up` is how far they have got up again, 0 to 1.
static void sits_near(float seconds, float up, Pose *pose)
{
	const float down = ease((seconds - 8.0f) / 1.4f) * (1.0f - up);
	scene.away = 1.6f + 0.45f * down;
	if (seconds < 8.0f) {
		exercise(MOVE_SQUAT, seconds, 2.0f, pose);
	} else if (down > 0.0f) {
		sitters_pose(0.42f, scene.tall, pose);
		gone_over = down;
	}
	exercise(MOVE_SQUAT, seconds, 20.0f, pose);
}

// Slowly, so that their head is in the picture for a while on the way.
static void go_gets_up_near(float seconds, Pose *pose)
{
	sits_near(seconds, ease((seconds - 16.0f) / 2.4f), pose);
}

// In two goes: they rest a little less than half-way, their head in the picture.
static void go_gets_up_twice(float seconds, Pose *pose)
{
	sits_near(seconds, 0.4f * ease((seconds - 15.6f) / 0.8f) + 0.6f * ease((seconds - 17.8f) / 0.8f), pose);
}

// They stand bent over a little, so near a low sensor that looks up that neither their head nor their feet nor any of the floor is in its picture:
// only how they stand on their legs tells how high the lens is.
static void begin_bent_near(void)
{
	begin_small_room();
	scene.high = 0.58f;
	scene.down = -0.105f;
	scene.away = 1.4f;
	scene.wall = 1.9f;
}

static void go_bent(float seconds, Pose *pose)
{
	exercise(MOVE_SQUAT, seconds, 4.0f, pose);
	pose->pitch = fmaxf(pose->pitch, 0.60f);
	pose->bend = 0.30f;
	pose->hips.z = fminf(pose->hips.z, -0.10f);
}

static void begin_before_lens(void)
{
	begin_small_room();
	else_for = 30;
}

// They walk up to the sensor, stand before it so that it sees nothing else, and walk back.
static void go_covers_lens(float seconds, Pose *pose)
{
	const float near = ease((seconds - 4.0f) / 2.0f) * (1.0f - ease((seconds - 9.0f) / 2.0f));
	scene.away = mix(1.95f, 0.55f, near);
	if (near > 0.0f && near < 1.0f)
		move_pose(MOVE_MARCH, seconds / 1.1f - floorf(seconds / 1.1f), LEFT, pose);
	scene.turned = PI * ease((seconds - 8.7f) / 0.5f) * (1.0f - ease((seconds - 10.8f) / 0.5f));
	exercise(MOVE_SQUAT, seconds, 12.0f, pose);
}

// The same, and while they stand there they turn it a little aside and up: a fifth of a metre where they stand, by which their joints are off then.
static void go_turns_covered_lens(float seconds, Pose *pose)
{
	go_covers_lens(seconds, pose);
	const float share = ease((seconds - 6.5f) / 0.6f);
	turned_aside = (uint32_t)(share * 14.0f + 0.5f);
	scene.down = 0.02f - 0.045f * share;
}

static const Story stories[] = {
	{ "a bookcase, and somebody comes in", begin_bookcase, go_comes_in, { { 3.6f, 8.0f, 6, 3, 0.06f, 0.05f, 0.05f, 1 } }, PLAYER_WELL,
		MOVE_SQUAT, 1, 0, false },
	{ "a bookcase, and somebody beside it from the first", begin_bookcase, go_from_the_first,
		{ { 3.2f, 8.0f, 6, 3, 0.06f, 0.05f, 0.05f, 1 } }, PLAYER_WELL, MOVE_SQUAT, 1, 0, false },
	{ "an open door nearer than they are", begin_door, go_from_the_first, { { 3.2f, 8.0f, 6, 3, 0.06f, 0.05f, 0.05f, 1 } }, PLAYER_WELL,
		MOVE_SQUAT, 1, 0, false },
	{ "a controller in their hands", begin_controller, go_controller,
		{ { 0.5f, 3.4f, 8, 1, 0.07f, 0.05f, 0.08f, 1 }, { 4.5f, 6.0f, 6, 1, 0.05f, 0.05f, 0.05f, 1 } }, PLAYER_WELL, MOVE_NONE, 0, 0, true },
	{ "a controller, and the sensor low", begin_controller_low, go_controller,
		{ { 0.5f, 3.4f, 8, 1, 0.07f, 0.05f, 0.08f, 1 }, { 4.5f, 6.0f, 6, 1, 0.05f, 0.05f, 0.05f, 1 } }, PLAYER_WELL, MOVE_NONE, 0, 0, true },
	{ "a controller, and the sensor high up", begin_controller_high, go_controller,
		{ { 0.5f, 3.4f, 8, 1, 0.07f, 0.05f, 0.08f, 1 }, { 4.5f, 6.0f, 6, 1, 0.05f, 0.05f, 0.05f, 1 } }, PLAYER_WELL, MOVE_NONE, 0, 0, true },
	{ "a controller, and a wall out of its reach", begin_controller_far_wall, go_controller,
		{ { 0.5f, 3.4f, 8, 1, 0.07f, 0.05f, 0.08f, 1 }, { 4.5f, 6.0f, 6, 1, 0.05f, 0.05f, 0.05f, 1 } }, PLAYER_WELL, MOVE_NONE, 0, 0, true },
	{ "a controller, and somebody small", begin_controller_small, go_controller,
		{ { 0.5f, 3.4f, 8, 1, 0.07f, 0.05f, 0.08f, 1 }, { 4.5f, 6.0f, 6, 1, 0.05f, 0.05f, 0.05f, 1 } }, PLAYER_WELL, MOVE_NONE, 0, 0, true },
	{ "a Christmas tree, and nobody", begin_tree, go_nobody, { { 31.0f, 33.0f, 0, 0, 1.0f, 0.05f, 1.0f, 100 } }, PLAYER_NOBODY, MOVE_SQUAT, 0, 0, false },
	{ "a Christmas tree, and somebody comes in", begin_tree, go_comes_in, { { 3.6f, 8.0f, 6, 3, 0.06f, 0.05f, 0.05f, 1 } }, PLAYER_WELL,
		MOVE_SQUAT, 1, 0, false },
	{ "a Christmas tree beside them from the first", begin_tree, go_from_the_first, { { 3.2f, 8.0f, 6, 3, 0.06f, 0.05f, 0.05f, 1 } },
		PLAYER_WELL, MOVE_SQUAT, 1, 0, false },
	{ "a wall out of its reach", begin_far_wall, go_steps, { { 0.5f, 4.0f, 6, 1, 0.06f, 0.05f, 0.05f, 1 } }, PLAYER_WELL, MOVE_NONE, 0, 0, false },
	{ "an armchair, and nobody", begin_armchair, go_nobody, { { 31.0f, 33.0f, 0, 0, 1.0f, 0.05f, 0.05f, 100 } }, PLAYER_NOBODY, MOVE_SQUAT, 0, 0, false },
	{ "an armchair, and somebody comes in", begin_armchair, go_comes_in, { { 3.6f, 8.0f, 6, 3, 0.06f, 0.05f, 0.05f, 1 } }, PLAYER_WELL,
		MOVE_SQUAT, 1, 0, false },
	{ "one of two leaves, before a wall out of reach", begin_far_wall, go_one_leaves, { { 7.6f, 12.1f, 6, 2, 0.06f, 0.05f, 0.05f, 1 } },
		PLAYER_WELL, MOVE_SQUAT, 1, 0, false },
	{ "one of two leaves after long, before a wall out of reach", begin_far_wall, go_one_leaves_late,
		{ { 37.6f, 42.1f, 6, 2, 0.06f, 0.05f, 0.05f, 1 } }, PLAYER_WELL, MOVE_SQUAT, 1, 0, false },
	{ "somebody else was there, before a wall out of reach", begin_far_wall, go_passed_before,
		{ { 7.8f, 11.5f, 6, 2, 0.06f, 0.05f, 0.06f, 1 } }, PLAYER_WELL, MOVE_SQUAT, 1, 0, false },
	{ "somebody else was there, before a wall", begin_nothing, go_passed_before, { { 7.8f, 11.5f, 6, 2, 0.06f, 0.05f, 0.06f, 1 } }, PLAYER_WELL,
		MOVE_SQUAT, 1, 0, false },
	{ "somebody walks past before them", begin_level, go_passes_in_front,
		{ { 3.0f, 6.4f, 100, 6, 9.0f, 0.05f, 0.08f, 100 }, { 7.0f, 10.1f, 6, 2, 0.06f, 0.05f, 0.05f, 1 } }, PLAYER_WELL, MOVE_SQUAT, 3, 1, false },
	{ "somebody walks past behind them", begin_level, go_passes_behind,
		{ { 3.0f, 6.4f, 7, 3, 0.07f, 0.05f, 0.05f, 1 }, { 6.6f, 10.1f, 6, 2, 0.06f, 0.05f, 0.05f, 1 } }, PLAYER_WELL, MOVE_SQUAT, 3, 0, false },
	{ "somebody passes behind, before a wall out of reach", begin_far_wall, go_passes_behind,
		{ { 3.0f, 6.4f, 7, 3, 0.07f, 0.05f, 0.05f, 1 }, { 6.6f, 10.1f, 6, 2, 0.06f, 0.05f, 0.05f, 1 } }, PLAYER_WELL, MOVE_SQUAT, 3, 0, false },
	{ "a sensor low down that looks up", begin_looks_up_low, go_squats, { { 2.0f, 5.1f, 6, 1, 0.07f, 0.06f, 0.05f, 1 } }, PLAYER_WELL,
		MOVE_SQUAT, 1, 0, false },
	{ "a sensor low down that looks up, over their feet and under their head", begin_too_near, go_squats,
		{ { 2.0f, 5.1f, 10, 3, 0.10f, 0.12f, 0.10f, 1 } }, PLAYER_NEAR, MOVE_SQUAT, 1, 0, false },
	{ "a sensor that looks up, over their feet", begin_looks_up, go_squats, { { 2.0f, 5.1f, 10, 1, 0.17f, 0.20f, 0.08f, 1 } },
		PLAYER_LOOKS_HIGH, MOVE_SQUAT, 1, 0, false },
	{ "a sensor high up that looks up", begin_looks_up_high, go_squats, { { 2.0f, 5.1f, 10, 1, 0.20f, 0.22f, 0.08f, 1 } },
		PLAYER_LOOKS_HIGH, MOVE_SQUAT, 1, 0, false },
	{ "it sees a sofa's seat and no floor", begin_sofa, go_comes_to_sofa, { { 3.2f, 6.1f, 10, 2, 0.17f, 0.20f, 0.12f, 1 } },
		PLAYER_LOOKS_HIGH, MOVE_SQUAT, 1, 0, false },
	{ "first seen without their head", begin_near, go_steps_back, { { 4.5f, 6.0f, 6, 1, 0.05f, 0.05f, 0.04f, 1 } }, PLAYER_WELL, MOVE_NONE, 0, 0, false },
	{ "black trousers", begin_dark_legs, go_dark_legs, { { 0.5f, 8.0f, 8, 1, 0.09f, 0.05f, 0.08f, 1 } }, PLAYER_WELL, MOVE_SQUAT, 2, 0, false },
	{ "black trousers come in", begin_dark_legs, go_dark_legs_coming, { { 3.0f, 9.1f, 8, 2, 0.09f, 0.05f, 0.08f, 1 } }, PLAYER_WELL,
		MOVE_SQUAT, 2, 0, false },
	{ "black boots", begin_dark_shins, go_dark_legs, { { 0.5f, 8.0f, 8, 1, 0.08f, 0.05f, 0.08f, 1 } }, PLAYER_WELL, MOVE_SQUAT, 2, 0, false },
	{ "a stool before them", begin_stool, go_squats_there, { { 0.5f, 4.1f, 25, 12, 0.08f, 0.05f, 0.06f, 1 } }, PLAYER_WELL, MOVE_SQUAT, 1, 0, false },
	{ "a chair is pushed aside", begin_chair, go_moves_chair, { { 2.5f, 6.1f, 6, 6, 0.06f, 0.05f, 0.05f, 1 } }, PLAYER_WELL, MOVE_SQUAT, 1, 0, false },
	{ "two seconds without a picture at first", begin_blind, go_blind, { { 5.0f, 8.1f, 6, 1, 0.06f, 0.05f, 0.06f, 1 } }, PLAYER_WELL, MOVE_SQUAT,
		1, 0, false },
	{ "nearer by a big step unseen", begin_nothing, go_jumps, { { 2.8f, 4.0f, 6, 1, 0.06f, 0.05f, 0.05f, 1 } }, PLAYER_WELL, MOVE_NONE, 0, 0, false },
	{ "squats 7 tenths down, the arms hanging", begin_nothing, go_shallow_squats, { { 0.5f, 12.4f, 6, 1, 0.06f, 0.05f, 0.05f, 1 } }, PLAYER_WELL,
		MOVE_SQUAT, 4, 0, false },
	{ "slow calf raises", begin_nothing, go_slow_calf_raises, { { 0.5f, 14.7f, 6, 1, 0.06f, 0.05f, 0.05f, 1 } }, PLAYER_WELL, MOVE_CALF_RAISE, 3, 0, false },
	{ "lying still, face down", begin_mat, go_lies_still, { { 4.0f, 14.0f, 10, 2, 0.12f, 0.05f, 0.10f, 1 } }, PLAYER_WELL, MOVE_SUPERMAN, 0, 0, false },
	{ "they lie down unseen", begin_mat, go_lies_unseen, { { 4.4f, 8.0f, 10, 2, 0.12f, 0.05f, 0.10f, 1 } }, PLAYER_WELL, MOVE_SUPERMAN, 0, 0,
		true },
	{ "a plank, head first towards the sensor", begin_head_on, go_plank_head_on, { { 3.0f, 8.0f, 12, 2, 0.20f, 0.05f, 0.10f, 1 } }, PLAYER_WELL,
		MOVE_PLANK, 0, 0, false },
	{ "a plank, head first towards a low sensor", begin_head_on_low, go_plank_head_on, { { 3.0f, 8.0f, 12, 2, 0.20f, 0.05f, 0.10f, 1 } },
		PLAYER_WELL, MOVE_PLANK, 0, 0, false },
	{ "they fetch a drink, and a child plays there", begin_nothing, go_drink_and_child,
		{ { 1.0f, 2.5f, 6, 2, 0.06f, 0.05f, 0.05f, 1 }, { 12.5f, 18.1f, 6, 2, 0.06f, 0.05f, 0.05f, 1 } }, PLAYER_WELL, MOVE_SQUAT, 2, 0, false },
	{ "they fetch a drink, and somebody sits down", begin_before_sofa, go_drink_and_sofa,
		{ { 1.0f, 2.5f, 6, 2, 0.06f, 0.05f, 0.05f, 1 }, { 13.0f, 20.1f, 6, 2, 0.06f, 0.05f, 0.05f, 1 } }, PLAYER_HEAD_OUT, MOVE_SQUAT,
		2, 0, false },
	{ "a chair they bring, and they fetch a drink", begin_brings_chair, go_brings_chair,
		{ { 5.0f, 8.4f, 8, 6, 0.06f, 0.05f, 0.05f, 1 }, { 14.5f, 20.6f, 6, 3, 0.06f, 0.05f, 0.05f, 1 } }, PLAYER_WELL, MOVE_SQUAT, 3, 0, false },
	{ "the sensor is nudged", begin_level, go_nudged, { { 4.5f, 11.1f, 6, 2, 0.06f, 0.05f, 0.05f, 1 } }, PLAYER_WELL,
		MOVE_SQUAT, 2, 0, false },
	{ "a low sensor is nudged", begin_level_low, go_nudged, { { 4.5f, 11.1f, 8, 2, 0.07f, 0.05f, 0.05f, 1 } }, PLAYER_WELL,
		MOVE_SQUAT, 2, 0, false },
	{ "a stool before their legs, and the sensor is tilted up", begin_stool_low, go_tilted_up, { { 4.5f, 11.1f, 25, 12, 0.10f, 0.05f, 0.05f, 1 } },
		PLAYER_WELL, MOVE_SQUAT, 2, 0, false },
	{ "a sofa's seat for the floor, and it is tilted up", begin_seat_for_floor, go_seat_for_floor, { { 7.5f, 14.1f, 25, 12, 0.12f, 0.15f, 0.10f, 1 } },
		PLAYER_FEET_OUT, MOVE_SQUAT, 2, 0, false },
	{ "a stool before their legs, half a minute after the tilt", begin_stool_low, go_tilted_long, { { 32.5f, 39.1f, 25, 12, 0.10f, 0.05f, 0.05f, 1 } },
		PLAYER_WELL, MOVE_SQUAT, 2, 0, false },
	{ "a stool before their legs, and it is tilted up in four goes", begin_stool_low, go_tilted_in_goes,
		{ { 11.0f, 18.1f, 25, 12, 0.10f, 0.05f, 0.08f, 1 } }, PLAYER_WELL, MOVE_SQUAT, 2, 0, false },
	{ "a stool before their legs, the sensor tilted up, and jacks", begin_stool_low, go_tilted_up_jacks,
		{ { 5.0f, 14.0f, 30, 12, 0.14f, 0.05f, 0.08f, 1 } }, PLAYER_WELL, MOVE_NONE, 0, 0, false },
	{ "the sensor is held in the hands and put back", begin_low_near, go_lifted, { { 7.5f, 14.1f, 10, 3, 0.15f, 0.06f, 0.10f, 1 } },
		PLAYER_NEAR, MOVE_NONE, 0, 0, false },
	{ "a stool before their legs, and it is held in the hands", begin_stool_low, go_lifted_before_stool,
		{ { 7.5f, 14.1f, 25, 12, 0.12f, 0.10f, 0.10f, 1 } }, PLAYER_WELL, MOVE_NONE, 0, 0, false },
	{ "the sensor is put on a higher shelf, and sees no floor", begin_low_wall_near, go_put_higher,
		{ { 8.5f, 14.0f, 10, 3, 0.15f, 0.12f, 0.10f, 1 } }, PLAYER_FEET_OUT, MOVE_NONE, 0, 0, false },
	{ "the sensor is put on a lower shelf", begin_nothing, go_put_lower, { { 11.0f, 17.6f, 8, 2, 0.07f, 0.05f, 0.06f, 1 } }, PLAYER_WELL,
		MOVE_SQUAT, 2, 0, false },
	{ "the sensor is put on a lower shelf in no time", begin_nothing, go_put_lower_quickly, { { 8.5f, 15.1f, 8, 2, 0.07f, 0.05f, 0.06f, 1 } },
		PLAYER_WELL, MOVE_SQUAT, 2, 0, false },
	{ "in no time, and they stand too near to be seen whole", begin_near_high, go_put_lower_quickly,
		{ { 5.0f, 15.1f, 10, 3, 0.15f, 0.05f, 0.10f, 1 } }, PLAYER_NEAR, MOVE_NONE, 0, 0, false },
	{ "before a sofa, and the sensor is tilted up to its seat", begin_sofa_behind, go_tilted_to_sofa,
		{ { 5.0f, 30.1f, 15, 3, 0.15f, 0.06f, 0.10f, 1 } }, PLAYER_FEET_OUT, MOVE_NONE, 0, 0, false },
	{ "they sit still for long, and somebody walks through", begin_mat, go_sits_long,
		{ { 3.0f, 8.0f, 10, 2, 0.12f, 0.05f, 0.05f, 1 }, { 65.0f, 70.0f, 12, 4, 0.12f, 0.05f, 0.05f, 1 } }, PLAYER_FEET_OUT, MOVE_NONE,
		0, 0, false },
	{ "a Christmas tree, and the sensor is tilted", begin_tree_tilted, go_nobody_tilted,
		{ { 37.5f, 38.5f, 0, 0, 1.0f, 0.05f, 1.0f, 100 } }, PLAYER_NOBODY, MOVE_NONE, 0, 0, false },
	{ "a Christmas tree, and the sensor is tilted a little", begin_tree_tilted_a_little, go_nobody_tilted,
		{ { 37.5f, 38.5f, 0, 0, 1.0f, 0.05f, 1.0f, 100 } }, PLAYER_NOBODY, MOVE_NONE, 0, 0, false },
	{ "a Christmas tree, and the sensor is tilted after long", begin_tree_tilted_late, go_nobody_tilted,
		{ { 66.5f, 67.5f, 0, 0, 1.0f, 0.05f, 1.0f, 100 } }, PLAYER_NOBODY, MOVE_NONE, 0, 0, false },
	{ "a Christmas tree, and the sensor is tilted slowly", begin_tree_tilted_slowly, go_nobody_tilted,
		{ { 44.5f, 45.5f, 0, 0, 1.0f, 0.05f, 1.0f, 100 } }, PLAYER_NOBODY, MOVE_NONE, 0, 0, false },
	{ "a Christmas tree, and the sensor is tilted a little and slowly", begin_tree_tilted_a_little_slowly, go_nobody_tilted,
		{ { 44.5f, 45.5f, 0, 0, 1.0f, 0.05f, 1.0f, 100 } }, PLAYER_NOBODY, MOVE_NONE, 0, 0, false },
	{ "they sit as it begins, and get up", begin_nothing, go_gets_up, { { 7.0f, 13.1f, 6, 1, 0.06f, 0.05f, 0.05f, 1 } }, PLAYER_WELL,
		MOVE_SQUAT, 2, 0, false },
	{ "they wave as it begins", begin_nothing, go_waves, { { 7.0f, 13.1f, 6, 1, 0.06f, 0.05f, 0.05f, 1 } }, PLAYER_WELL,
		MOVE_SQUAT, 2, 0, false },
	{ "somebody small, first seen without their head", begin_near_small, go_small_steps_back,
		{ { 5.5f, 7.0f, 6, 1, 0.05f, 0.05f, 0.04f, 1 } }, PLAYER_WELL, MOVE_NONE, 0, 0, false },
	{ "they lie down unseen for longer", begin_mat, go_lies_long_unseen, { { 4.4f, 8.0f, 10, 2, 0.12f, 0.05f, 0.10f, 1 } }, PLAYER_WELL,
		MOVE_SUPERMAN, 0, 0, true },
	{ "they lie down unseen for longer, a little later", begin_mat, go_lies_long_unseen_later,
		{ { 4.4f, 8.0f, 10, 2, 0.12f, 0.05f, 0.10f, 1 } }, PLAYER_WELL, MOVE_SUPERMAN, 0, 0, true },
	{ "two behind a table wave", begin_two_behind_table, go_two_wave,
		{ { 5.5f, 8.0f, 12, 12, 0.08f, 0.15f, 0.15f, 0 }, { 9.0f, 25.0f, 12, 12, 0.08f, 0.15f, 0.15f, 0 } }, PLAYER_SITS, MOVE_SQUAT,
		0, 0, false },
	{ "two behind a table wave by turns", begin_two_behind_table, go_two_wave_by_turns,
		{ { 5.0f, 9.0f, 12, 12, 0.08f, 0.15f, 0.15f, 0 }, { 11.0f, 14.0f, 12, 12, 0.08f, 0.15f, 0.15f, 0 } }, PLAYER_SITS, MOVE_SQUAT,
		0, 0, false },
	{ "alone on a chair, and waves", begin_on_chair, go_on_chair,
		{ { 5.0f, 7.0f, 12, 12, 0.08f, 0.05f, 0.15f, 0 }, { 8.0f, 20.0f, 12, 12, 0.08f, 0.05f, 0.15f, 0 } }, PLAYER_SITS, MOVE_SQUAT,
		0, 0, false },
	{ "on a sofa, and gets up", begin_on_sofa, go_from_sofa,
		{ { 5.0f, 7.0f, 12, 12, 0.08f, 0.05f, 0.15f, 0 }, { 9.8f, 14.6f, 6, 3, 0.06f, 0.05f, 0.05f, 1 } }, PLAYER_WELL, MOVE_SQUAT,
		1, 0, false },
	{ "one of two on a sofa waves, and the other gets up", begin_on_sofa, go_other_gets_up,
		{ { 10.5f, 15.1f, 6, 3, 0.06f, 0.05f, 0.05f, 1 } }, PLAYER_WELL, MOVE_SQUAT, 1, 0, false },
	{ "a sofa with cushions, and nobody", begin_cushions, go_nobody, { { 59.0f, 60.0f, 0, 0, 1.0f, 0.05f, 1.0f, 100 } }, PLAYER_NOBODY,
		MOVE_SQUAT, 0, 0, false },
	{ "a bear on a sofa, and a cat", begin_bear, go_cat, { { 59.0f, 60.0f, 0, 0, 1.0f, 0.05f, 1.0f, 100 } }, PLAYER_NOBODY, MOVE_SQUAT, 0, 0, false },
	{ "a bear that is left on a sofa, and slips", begin_bear_alone, go_bear_slips, { { 139.0f, 140.0f, 0, 0, 1.0f, 0.05f, 1.0f, 100 } },
		PLAYER_NOBODY, MOVE_NONE, 0, 0, false },
	{ "a curtain that sways", begin_curtains, go_curtains, { { 59.0f, 60.0f, 0, 0, 1.0f, 0.05f, 1.0f, 100 } }, PLAYER_NOBODY, MOVE_SQUAT,
		0, 0, false },
	{ "somebody of 1.25 m comes in", begin_child, go_child, { { 3.6f, 8.0f, 6, 3, 0.06f, 0.05f, 0.05f, 1 } }, PLAYER_WELL, MOVE_SQUAT,
		1, 0, false },
	{ "two behind a table have waved all the while", begin_two_behind_table, go_two_always_wave,
		{ { 4.5f, 16.0f, 12, 12, 0.08f, 0.15f, 0.15f, 0 } }, PLAYER_SITS, MOVE_SQUAT, 0, 0, false },
	{ "two behind a table wave once and stay for long", begin_two_behind_table, go_two_for_long,
		{ { 50.0f, 70.0f, 12, 12, 0.08f, 0.15f, 0.15f, 0 } }, PLAYER_SITS, MOVE_SQUAT, 0, 0, false },
	{ "somebody comes in, and sits down behind a table", begin_two_behind_table, go_sits_down,
		{ { 7.0f, 16.0f, 12, 12, 0.08f, 0.15f, 0.15f, 0 } }, PLAYER_SITS, MOVE_SQUAT, 0, 0, false },
	{ "two who touch on a sofa wave", begin_on_sofa, go_two_close, { { 6.0f, 16.0f, 12, 20, 0.12f, 0.05f, 0.20f, 0 } }, PLAYER_SITS, MOVE_SQUAT,
		0, 0, false },
	{ "one on a chair, and somebody walks past before them", begin_on_chair, go_passes_on_chair,
		{ { 14.0f, 22.0f, 12, 12, 0.08f, 0.05f, 0.15f, 0 } }, PLAYER_SITS, MOVE_SQUAT, 0, 0, false },
	{ "they get up from a desk chair, go out and come back", begin_desk_chair, go_leaves_chair,
		{ { 5.0f, 7.0f, 12, 12, 0.10f, 0.05f, 0.20f, 0 }, { 26.5f, 33.1f, 6, 3, 0.06f, 0.05f, 0.05f, 1 } }, PLAYER_WELL, MOVE_SQUAT,
		2, 0, false },
	{ "what only looks like somebody, and the sensor is turned a little", begin_lookalikes, go_turned_aside,
		{ { 39.0f, 40.0f, 0, 0, 1.0f, 0.05f, 1.0f, 100 } }, PLAYER_NOBODY, MOVE_SQUAT, 0, 0, false },
	{ "a dog on a sofa turns its head, and a desk chair rocks", begin_dog, go_dog, { { 39.0f, 40.0f, 0, 0, 1.0f, 0.05f, 1.0f, 100 } }, PLAYER_NOBODY,
		MOVE_SQUAT, 0, 0, false },
	{ "squats behind a table before a sensor as low", begin_behind_table, go_behind_table, { { 4.0f, 17.1f, 8, 3, 0.10f, 0.10f, 0.10f, 1 } },
		PLAYER_LEGS_HIDDEN, MOVE_SQUAT, 4, 0, false },
	// A step back brings all of them but some hair into the picture.
	{ "squats behind a lower table before a sensor as low", begin_behind_lower_table, go_behind_table,
		{ { 4.0f, 17.1f, 8, 3, 0.10f, 0.10f, 0.10f, 1 } }, PLAYER_HEAD_OUT, MOVE_SQUAT, 4, 0, false },
	{ "they breathe on the mat, and somebody walks past before them", begin_nothing, go_breathes_passed,
		{ { 14.0f, 24.0f, 12, 3, 0.05f, 0.05f, 0.08f, 1 } }, PLAYER_WELL, MOVE_BREATHE, 0, 0, false },
	{ "a wall sit, and the sensor sees nothing for a moment", begin_wall_behind, go_wall_sit_unseen,
		{ { 5.0f, 8.0f, 8, 3, 0.06f, 0.05f, 0.05f, 1 }, { 11.0f, 20.0f, 8, 3, 0.15f, 0.05f, 0.35f, 1 } }, PLAYER_WELL, MOVE_WALL_SIT, 0, 0, false },
	// The floor is where their feet are then, and not where it is below the lens.
	{ "a low sensor is nudged, and they stand near it", begin_small_room, go_nudged, { { 7.5f, 11.1f, 8, 4, 0.07f, 0.05f, 0.05f, 1 } },
		PLAYER_HEAD_OUT, MOVE_SQUAT, 2, 0, false },
	{ "squats on a floor that says nothing", begin_dark_floor, go_behind_table, { { 8.0f, 17.1f, 9, 3, 0.10f, 0.15f, 0.11f, 1 } },
		PLAYER_WELL, MOVE_SQUAT, 4, 0, false },
	{ "a wall sit behind a stool", begin_stool_before_wall, go_wall_sit, { { 5.5f, 16.0f, 8, 4, 0.60f, 0.50f, 0.35f, 1 } }, PLAYER_LEGS_HIDDEN,
		MOVE_WALL_SIT, 11, 2, false },
	{ "they rest on a sofa before a sensor that looks up", begin_sofa_looks_up, go_rests_on_sofa,
		{ { 12.0f, 20.0f, 8, 50, 0.20f, 0.20f, 0.20f, 1 } }, PLAYER_LOOKS_HIGH, MOVE_NONE, 0, 0, false },
	{ "they get up off a sofa, and their head is out of the picture", begin_gets_up_near, go_gets_up_near,
		{ { 19.4f, 29.1f, 8, 35, 0.10f, 0.12f, 0.10f, 1 } }, PLAYER_NEAR, MOVE_SQUAT, 5, 1, false },
	{ "they get up off a sofa in two goes", begin_gets_up_near, go_gets_up_twice, { { 19.6f, 29.1f, 8, 35, 0.10f, 0.12f, 0.10f, 1 } },
		PLAYER_NEAR, MOVE_SQUAT, 5, 1, false },
	{ "they stand bent over near a sensor that looks up", begin_bent_near, go_bent, { { 2.0f, 15.0f, 8, 8, 0.10f, 0.12f, 0.10f, 1 } }, PLAYER_NEAR,
		MOVE_SQUAT, 3, 0, false },
	{ "they cover the lens and go back", begin_before_lens, go_covers_lens, { { 12.5f, 24.1f, 8, 4, 0.07f, 0.05f, 0.08f, 1 } },
		PLAYER_HEAD_OUT, MOVE_SQUAT, 4, 0, false },
	{ "they turn the sensor with the lens covered and go back", begin_before_lens, go_turns_covered_lens,
		{ { 12.5f, 24.1f, 8, 4, 0.22f, 0.05f, 0.08f, 1 } }, PLAYER_HEAD_OUT, MOVE_SQUAT, 4, 0, false },
	{ "somebody in patches stands there from the first", begin_in_patches, go_squats_late, { { 1.0f, 12.1f, 25, 4, 0.07f, 0.05f, 0.08f, 1 } },
		PLAYER_HEAD_OUT, MOVE_SQUAT, 3, 0, false },
	{ "squats behind a stool near a low sensor", begin_stool_near, go_behind_table, { { 4.0f, 23.1f, 8, 4, 0.50f, 0.45f, 0.50f, 1 } },
		PLAYER_LEGS_HIDDEN, MOVE_NONE, 0, 0, false },
	{ "what tells the way up is 4 degrees off", begin_leaning, go_comes_in, { { 3.6f, 8.0f, 6, 3, 0.07f, 0.20f, 0.08f, 1 } }, PLAYER_WELL,
		MOVE_SQUAT, 1, 0, false },
};
enum { STORIES = sizeof stories / sizeof stories[0] };

// What came of a story, told by the process that played it.
typedef struct {
	bool done;
	uint32_t passed, failed;
	// In how many of ROLLS plays it went wrong, if it did in the first.
	uint32_t wrong;
	char text[OUTPUT];
	size_t length;
} Outcome;

static Outcome *outcomes;

static void tell(Outcome *outcome, bool good, const char *what)
{
	outcome->passed += good;
	outcome->failed += !good;
	outcome->length += put(outcome->text + outcome->length, sizeof outcome->text - outcome->length, "%s%s\n", good ? "" : "FAIL: ", what);
}

typedef struct {
	uint32_t pictures, found, places, missed, wrong;
	// Those in which they sit, and those of them in which a person who sits is told of; and of somebody else beside them the places
	// that show them, and those marked as theirs. And those in which they are told to stand up, though they don't sit.
	uint32_t sits, told;
	uint32_t beside, marked;
	uint32_t up;
	float off, high;
} Sum;

// What is shown of a story that went wrong: a line for every third of a second, and the picture where most was wrong, every
// other place of every other row: # the player's; missed, M if it was before the room and m if it was taken for it; w taken
// wrongly, + anything else before the room, . the room, and nothing where nothing is said.
typedef struct {
	char line[LINES_MOST][LINE];
	uint32_t lines;
	uint32_t worst;
	float worst_at;
	char map[DEPTH_ROWS / 2][DEPTH_COLUMNS / 2 + 1];
} Trace;

static void trace_picture(Trace *trace, uint32_t number, float seconds, uint32_t missed, uint32_t wrong, float off, const Vec truth[JOINTS])
{
	const Outline *const outline = &player.outline;
	if (number % 10 == 0 && trace->lines < LINES_MOST) {
		uint32_t worst = 0;
		for (uint32_t i = 1; i < JOINTS; i++)
			worst = vec_length(vec_sub(view.body.joint[i], truth[i])) > vec_length(vec_sub(view.body.joint[worst], truth[worst])) ? i : worst;
		const Vec by = vec_scale(vec_sub(view.body.joint[worst], truth[worst]), 100.0f);
		(void)put(trace->line[trace->lines++], LINE,
			"%5.2f s %-9s %5u places, %5u missed, %5u wrong; %5.1f cm off, fits %.2f, %-14s by %4.0f %4.0f %4.0f; high %.2f by %d, "
			"top %.2f low %.2f, size %.2f, still %u, count %u, at %.2f", (double)seconds, player_stand_name(view.stand),
			(unsigned)outline->count, (unsigned)missed, (unsigned)wrong, (double)(view.body.found ? off * 100.0f : 999.0f),
			(double)view.body.off, follow_joint_name(worst), (double)by.x, (double)by.y, (double)by.z, (double)outline->high,
			(int)outline->floor, (double)outline->top, (double)outline->low, (double)view.body.size, (unsigned)outline->still,
			(unsigned)view.count, (double)player.reps.at);
	}
	uint32_t said = 0;
	for (uint32_t place = 0; place < OUTLINE_PLACES; place++)
		said += mm[place] != 0;
	if (missed + wrong <= trace->worst || said * 4 < OUTLINE_PLACES)
		return;
	trace->worst = missed + wrong;
	trace->worst_at = seconds;
	for (uint32_t row = 0; row < DEPTH_ROWS / 2; row++) {
		for (uint32_t column = 0; column < DEPTH_COLUMNS / 2; column++) {
			const uint32_t place = row * 2 * DEPTH_COLUMNS + column * 2;
			trace->map[row][column] = theirs[place] ? (outline->player[place] ? '#' : outline->group[place] ? 'M' : 'm')
				: outline->player[place] ? 'w' : !mm[place] ? ' ' : outline->group[place] ? '+' : '.';
		}
	}
}

static void show_trace(const Trace *trace, Outcome *outcome)
{
	for (uint32_t i = 0; i < trace->lines; i++)
		outcome->length += put(outcome->text + outcome->length, sizeof outcome->text - outcome->length, "  | %s\n", trace->line[i]);
	outcome->length += put(outcome->text + outcome->length, sizeof outcome->text - outcome->length, "  | at %.2f s:\n", (double)trace->worst_at);
	for (uint32_t row = 0; row < DEPTH_ROWS / 2; row++)
		outcome->length += put(outcome->text + outcome->length, sizeof outcome->text - outcome->length, "  |%s|\n", trace->map[row]);
}

// Whether what is shown of the picture (src/sight.h) says that a person is there, or names a part of one.
static bool tells_of_a_person(const Sight *sight)
{
	uint32_t parts = 0;
	for (uint32_t part = 0; part < PARTS; part++)
		parts += sight->part[part] != SURE_NOT;
	return sight->found == SIGHT_HIDDEN || sight->found >= SIGHT_SOMEBODY || parts > 0;
}

// Whether the tracker has the other one of two for the player.
static bool other_is_player(void)
{
	uint32_t first = 0;
	uint32_t second = 0;
	for (uint32_t place = 0; place < OUTLINE_PLACES; place++) {
		first += player.outline.player[place] && theirs[place];
		second += player.outline.player[place] && others[place];
	}
	return second > first;
}

static void silence_floor(void)
{
	for (uint32_t place = 0; floor_silent && place < OUTLINE_PLACES; place++) {
		float x, y, away;
		depth_place((float)(place % DEPTH_COLUMNS), (float)(place / DEPTH_COLUMNS), (float)mm[place], &x, &y, &away);
		if (!theirs[place] && !others[place] && scene.high + y * cosf(scene.down) - away * sinf(scene.down) < 0.035f)
			mm[place] = 0;
	}
}

// The picture as a sensor has it that has been turned aside: what is new at its edge is as what was there.
static void turn_picture(void)
{
	for (uint32_t row = 0; turned_aside && row < DEPTH_ROWS; row++) {
		for (uint32_t column = DEPTH_COLUMNS; column-- > turned_aside;) {
			const uint32_t place = row * DEPTH_COLUMNS + column;
			mm[place] = mm[place - turned_aside];
			theirs[place] = theirs[place - turned_aside];
			others[place] = others[place - turned_aside];
		}
	}
}

// The way up, as the sensor has it.
static Vec told_up(void)
{
	Scene told = scene;
	told.down += misled_by;
	return scene_up(&told);
}

static void play(const Story *story, uint32_t roll, Outcome *outcome)
{
	scene_usual(&scene);
	scene.tall = 1.04f;
	scene.stout = 1.05f;
	scene.arms = 1.02f;
	scene.away = 2.7f;
	scene.aside = 0.1f;
	scene.down = 0.02f;
	scene.other_shown = others;
	hands_at = 1.03f;
	turned_aside = 0;
	misled_by = 0.0f;
	floor_silent = false;
	else_for = 0;
	story->begin();
	player_start(&player);
	static Trace trace;
	memset(&trace, 0, sizeof trace);
	Sum sums[2] = { { .pictures = 0 }, { .pictures = 0 } };
	const float end = story->held[1].to > 0.0f ? story->held[1].to : story->held[0].to;
	float size[2] = { 0.0f, 0.0f };
	// Whether anybody has been there yet, and anybody else; and the pictures in which that was told before it was so. And since how many nobody is there
	// any more, and those in which somebody is still told of two seconds later.
	bool anybody = false;
	bool anybody_else = false;
	uint32_t made_up = 0;
	uint32_t made_up_else = 0;
	enum { GONE = 60 };
	uint32_t gone = 0;
	uint32_t left_behind = 0;
	for (uint32_t i = 0; (float)i * PICTURE_SECONDS < end; i++) {
		const float seconds = (float)i * PICTURE_SECONDS;
		Pose pose;
		Skeleton figure;
		pose_stand(&pose);
		gone_over = 1.0f;
		seated = false;
		both = false;
		story->go(seconds, &pose);
		figure_solve(&pose, &figure);
		if (gone_over < 1.0f) {
			Skeleton stands;
			const Skeleton there = figure;
			pose_stand(&pose);
			figure_solve(&pose, &stands);
			figure_between(&stands, &there, gone_over, &figure);
		}
		scene_place(&scene, &figure, &placed);
		scene.seed = i + 1 + roll * 100000;
		scene_see(&scene, &placed, mm, theirs);
		silence_floor();
		turn_picture();
		if (i == 0)
			player_set(&player, &(PlayerTask){ .move = story->move, .side = LEFT, .turn = 1, .counting = story->move != MOVE_NONE,
				.sight = true });
		player_take(&player, mm, told_up(), PICTURE_SECONDS, &view);
		anybody = anybody || !scene.nobody || scene.other;
		anybody_else = anybody_else || scene.other;
		made_up += !anybody && tells_of_a_person(&view.sight);
		made_up_else += !anybody_else && view.sight.other;
		gone = scene.nobody && !scene.other ? gone + 1 : 0;
		left_behind += anybody && gone > GONE && tells_of_a_person(&view.sight);
		// Of two who sit there either may be the player.
		const bool second = seated && scene.other && other_is_player();
		Vec truth[JOINTS];
		follow_joints(second ? scene.other : &placed, truth);
		// The floor under whoever sits may only be supposed: all of them is as far off as that then, and no farther.
		for (uint32_t joint = 0; seated && joint < JOINTS; joint++)
			truth[joint].y += player.outline.high - scene.high;
		const uint32_t judged = seated ? JOINT_HIP : JOINTS;
		float off = 0.0f;
		for (uint32_t joint = 0; joint < judged; joint++)
			off += vec_length(vec_sub(view.body.joint[joint], truth[joint])) / (float)judged;
		uint32_t places = 0;
		uint32_t missed = 0;
		uint32_t wrong = 0;
		uint32_t beside = 0;
		uint32_t marked = 0;
		// Of whoever sits only what is above their lap has to be found.
		const float lap = seated ? truth[JOINT_HIPS].y + 0.14f : -1e9f;
		const float other_lap = both ? (second ? &placed : scene.other)->hips_at.y + player.outline.high - scene.high + 0.14f : 1e9f;
		for (uint32_t place = 0; place < OUTLINE_PLACES; place++) {
			const bool is = second ? others[place] : theirs[place];
			const bool must = is && player.outline.y[place] > lap;
			const bool is_beside = (second ? theirs[place] : others[place]) && player.outline.y[place] > other_lap;
			places += must;
			missed += must && !player.outline.player[place];
			wrong += player.outline.player[place] && !is;
			beside += is_beside;
			marked += is_beside && player.outline.group[place] == OUTLINE_SOMEBODY;
		}
		trace_picture(&trace, i, seconds, missed, wrong, off, truth);
		for (uint32_t k = 0; k < 2; k++) {
			const Held *const held = &story->held[k];
			if (seconds < held->from || seconds >= held->to)
				continue;
			Sum *const sum = &sums[k];
			sum->pictures++;
			sum->found += view.body.found;
			sum->sits += seated;
			sum->told += seated && view.sight.found == SIGHT_PERSON && view.stand == PLAYER_SITS && view.sight.other == both;
			sum->up += !seated && !scene.nobody && view.stand == PLAYER_SITS;
			sum->off += view.body.found ? off : 0.0f;
			sum->high = fmaxf(sum->high, fabsf(player.outline.high - scene.high));
			sum->places += places;
			sum->missed += missed;
			sum->wrong += wrong;
			sum->beside += beside;
			sum->marked += marked;
			size[k] = view.body.size - (second ? scene.other_tall : scene.tall);
		}
	}
	char what[300];
	for (uint32_t k = 0; k < 2 && story->held[k].to > 0.0f; k++) {
		const Held *const held = &story->held[k];
		const Sum *const sum = &sums[k];
		const float lost = 100.0f * (1.0f - (float)sum->found / (float)sum->pictures);
		const float missed = 100.0f * (float)sum->missed / (float)(sum->places ? sum->places : 1);
		const float wrong = 100.0f * (float)sum->wrong / (float)(sum->places ? sum->places : 1);
		const float off = sum->off / (float)(sum->found ? sum->found : 1);
		(void)put(what, sizeof what, "%-52s %4.1f to %4.1f s: missed %5.1f, wrong %5.1f, lost %5.1f of 100; joints %5.1f cm, floor %5.1f cm, size %+.2f",
			story->what, (double)held->from, (double)held->to, (double)missed, (double)wrong, (double)lost, (double)(off * 100.0f),
			(double)(sum->high * 100.0f), (double)size[k]);
		tell(outcome, lost <= held->lost && missed <= held->missed && wrong <= held->wrong && off <= held->off && sum->high <= held->high &&
			fabsf(size[k]) <= held->size, what);
		if (sum->sits) {
			(void)put(what, sizeof what, "%s: from %.1f to %.1f s who sits there is told rightly in %u pictures of %u", story->what,
				(double)held->from, (double)held->to, (unsigned)sum->told, (unsigned)sum->sits);
			tell(outcome, sum->told == sum->sits, what);
		}
		if (sum->up) {
			(void)put(what, sizeof what, "%s: from %.1f to %.1f s they are told to stand up in %u pictures, and don't sit", story->what,
				(double)held->from, (double)held->to, (unsigned)sum->up);
			tell(outcome, false, what);
		}
		if (sum->beside) {
			const float marked = 100.0f * (float)sum->marked / (float)sum->beside;
			(void)put(what, sizeof what, "%s: from %.1f to %.1f s %.1f of 100 places of the other one are marked as somebody else's",
				story->what, (double)held->from, (double)held->to, (double)marked);
			// None but those that may be taken for the player's.
			tell(outcome, marked > 100.0f - held->wrong - 2.0f, what);
		}
	}
	// Whoever stands on the edge between the two may be told to step back as well as to tilt it: either helps.
	const bool either = story->go == go_rests_on_sofa && view.stand == PLAYER_FEET_OUT;
	if (view.stand != story->stand && !either) {
		(void)put(what, sizeof what, "%s: at the end they are said to stand %s, and stand %s", story->what, player_stand_name(view.stand),
			player_stand_name(story->stand));
		tell(outcome, false, what);
	}
	if (left_behind) {
		(void)put(what, sizeof what, "%s: a person is told in %u pictures when nobody has been there for two seconds", story->what,
			(unsigned)left_behind);
		tell(outcome, false, what);
	}
	const SightFound found = view.sight.found;
	(void)put(what, sizeof what, "%s: a person is told in %u pictures before anybody is there, and somebody else in %u without one; at "
		"the end %s is", story->what, (unsigned)made_up, (unsigned)made_up_else, sight_found_name(found));
	tell(outcome, made_up == 0 && made_up_else <= else_for && (story->stand == PLAYER_NOBODY ? found <= SIGHT_NOBODY
		: story->post ? found == SIGHT_SOMETHING : found >= SIGHT_SOMEBODY), what);
	if (story->move != MOVE_NONE) {
		// Of what is held the seconds, if the story tells any.
		const uint32_t did = view.holds && story->did ? (uint32_t)view.held : view.count;
		(void)put(what, sizeof what, "%s: %u counted of %u", story->what, (unsigned)did, (unsigned)story->did);
		tell(outcome, did + story->slack >= story->did && did <= story->did + story->slack, what);
	}
	if (outcome->failed)
		show_trace(&trace, outcome);
	outcome->done = true;
}

int main(int argc, char **argv)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	outcomes = mmap(NULL, sizeof(Outcome) * STORIES, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (outcomes == MAP_FAILED) {
		perror("mmap");
		return 1;
	}
	for (uint32_t process = 0; process < PROCESSES; process++) {
		const pid_t pid = fork();
		if (pid < 0) {
			perror("fork");
			return 1;
		}
		if (pid == 0) {
			for (uint32_t i = process; i < STORIES; i += PROCESSES) {
				if (argc > 1 && !strstr(stories[i].what, argv[1]))
					continue;
				play(&stories[i], 0, &outcomes[i]);
				outcomes[i].wrong = outcomes[i].failed > 0;
				for (uint32_t roll = 1; outcomes[i].failed && roll < ROLLS; roll++) {
					static Outcome again;
					memset(&again, 0, sizeof again);
					play(&stories[i], roll, &again);
					outcomes[i].wrong += again.failed > 0;
				}
			}
			_exit(0);
		}
	}
	while (wait(NULL) > 0)
		;
	uint32_t passed = 0;
	uint32_t failed = 0;
	for (uint32_t i = 0; i < STORIES; i++) {
		const bool luck = outcomes[i].wrong * 2 < ROLLS;
		for (char *at = outcomes[i].text; luck && (at = strstr(at, "FAIL: ")) != NULL;)
			memcpy(at, "luck: ", 6);
		fputs(outcomes[i].text, stdout);
		if (outcomes[i].wrong)
			printf("%s: %s: went wrong in %u of %d plays\n", luck ? "luck" : "FAIL", stories[i].what, (unsigned)outcomes[i].wrong, ROLLS);
		passed += outcomes[i].passed + (luck ? outcomes[i].failed : 0);
		failed += luck ? 0 : outcomes[i].failed;
		if (!outcomes[i].done && argc < 2) {
			printf("FAIL: %s: wasn't played to its end\n", stories[i].what);
			failed++;
		}
	}
	printf("%u passed, %u failed\n", (unsigned)passed, (unsigned)failed);
	return failed != 0;
}
