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

static const float PICTURE_SECONDS = 1.0f / 30.0f;
static const float PI = 3.14159265f;

enum { PROCESSES = 4, OUTPUT = 40000, LINES_MOST = 130, LINE = 200 };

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
	// Repetitions they have done by then of the exercise the coach shows, if any.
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
static Skeleton placed;
static Skeleton other;
static Player player;
static PlayerView view;
static uint16_t mm[OUTLINE_PLACES];
static bool theirs[OUTLINE_PLACES];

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
	partly(MOVE_SQUAT, seconds, 2.8f, 0.55f, true, pose);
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
		{ { 7.8f, 11.5f, 6, 2, 0.06f, 0.05f, 0.05f, 1 } }, PLAYER_WELL, MOVE_SQUAT, 1, 0, false },
	{ "somebody else was there, before a wall", begin_nothing, go_passed_before, { { 7.8f, 11.5f, 6, 2, 0.06f, 0.05f, 0.05f, 1 } }, PLAYER_WELL,
		MOVE_SQUAT, 1, 0, false },
	{ "somebody walks past before them", begin_level, go_passes_in_front,
		{ { 3.0f, 6.4f, 100, 6, 9.0f, 0.05f, 0.08f, 100 }, { 7.0f, 10.1f, 6, 2, 0.06f, 0.05f, 0.05f, 1 } }, PLAYER_WELL, MOVE_SQUAT, 3, 1, false },
	{ "somebody walks past behind them", begin_level, go_passes_behind,
		{ { 3.0f, 6.4f, 7, 3, 0.07f, 0.05f, 0.05f, 1 }, { 6.6f, 10.1f, 6, 2, 0.06f, 0.05f, 0.05f, 1 } }, PLAYER_WELL, MOVE_SQUAT, 3, 0, false },
	{ "somebody passes behind, before a wall out of reach", begin_far_wall, go_passes_behind,
		{ { 3.0f, 6.4f, 7, 3, 0.07f, 0.05f, 0.05f, 1 }, { 6.6f, 10.1f, 6, 2, 0.06f, 0.05f, 0.05f, 1 } }, PLAYER_WELL, MOVE_SQUAT, 3, 0, false },
	{ "a sensor low down that looks up", begin_looks_up_low, go_squats, { { 2.0f, 5.1f, 6, 1, 0.07f, 0.06f, 0.05f, 1 } }, PLAYER_WELL,
		MOVE_SQUAT, 1, 0, false },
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
	{ "a stool before them", begin_stool, go_squats_there, { { 0.5f, 4.1f, 25, 12, 0.08f, 0.05f, 0.05f, 1 } }, PLAYER_WELL, MOVE_SQUAT, 1, 0, false },
	{ "a chair is pushed aside", begin_chair, go_moves_chair, { { 2.5f, 6.1f, 6, 6, 0.06f, 0.05f, 0.05f, 1 } }, PLAYER_WELL, MOVE_SQUAT, 1, 0, false },
	{ "two seconds without a picture at first", begin_blind, go_blind, { { 5.0f, 8.1f, 6, 1, 0.06f, 0.05f, 0.06f, 1 } }, PLAYER_WELL, MOVE_SQUAT,
		1, 0, false },
	{ "nearer by a big step unseen", begin_nothing, go_jumps, { { 2.8f, 4.0f, 6, 1, 0.06f, 0.05f, 0.05f, 1 } }, PLAYER_WELL, MOVE_NONE, 0, 0, false },
	{ "squats half-way down, the arms hanging", begin_nothing, go_shallow_squats, { { 0.5f, 12.4f, 6, 1, 0.06f, 0.05f, 0.05f, 1 } }, PLAYER_WELL,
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
	{ "a stool before their legs, half a minute after the tilt", begin_stool_low, go_tilted_long, { { 32.5f, 39.1f, 25, 12, 0.10f, 0.05f, 0.05f, 1 } },
		PLAYER_WELL, MOVE_SQUAT, 2, 0, false },
	{ "a stool before their legs, and it is tilted up in four goes", begin_stool_low, go_tilted_in_goes,
		{ { 11.0f, 18.1f, 25, 12, 0.10f, 0.05f, 0.05f, 1 } }, PLAYER_WELL, MOVE_SQUAT, 2, 0, false },
	{ "a stool before their legs, the sensor tilted up, and jacks", begin_stool_low, go_tilted_up_jacks,
		{ { 5.0f, 14.0f, 30, 12, 0.14f, 0.05f, 0.08f, 1 } }, PLAYER_WELL, MOVE_NONE, 0, 0, false },
	{ "the sensor is held in the hands and put back", begin_low_near, go_lifted, { { 7.5f, 14.1f, 10, 3, 0.15f, 0.06f, 0.10f, 1 } },
		PLAYER_NEAR, MOVE_NONE, 0, 0, false },
	{ "a stool before their legs, and it is held in the hands", begin_stool_low, go_lifted_before_stool,
		{ { 7.5f, 14.1f, 25, 12, 0.12f, 0.10f, 0.08f, 1 } }, PLAYER_WELL, MOVE_NONE, 0, 0, false },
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
};
enum { STORIES = sizeof stories / sizeof stories[0] };

// What came of a story, told by the process that played it.
typedef struct {
	bool done;
	uint32_t passed, failed;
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

static void play(const Story *story, Outcome *outcome)
{
	scene_usual(&scene);
	scene.tall = 1.04f;
	scene.stout = 1.05f;
	scene.arms = 1.02f;
	scene.away = 2.7f;
	scene.aside = 0.1f;
	scene.down = 0.02f;
	hands_at = 1.03f;
	story->begin();
	player_start(&player);
	static Trace trace;
	memset(&trace, 0, sizeof trace);
	Sum sums[2] = { { .pictures = 0 }, { .pictures = 0 } };
	const float end = story->held[1].to > 0.0f ? story->held[1].to : story->held[0].to;
	float size[2] = { 0.0f, 0.0f };
	// Whether anybody has been there yet, and anybody else; and the pictures in which that was told before it was so.
	bool anybody = false;
	bool anybody_else = false;
	uint32_t made_up = 0;
	uint32_t made_up_else = 0;
	for (uint32_t i = 0; (float)i * PICTURE_SECONDS < end; i++) {
		const float seconds = (float)i * PICTURE_SECONDS;
		Pose pose;
		Skeleton figure;
		pose_stand(&pose);
		gone_over = 1.0f;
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
		scene.seed = i + 1;
		scene_see(&scene, &placed, mm, theirs);
		if (i == 0)
			player_set(&player, &(PlayerTask){ .move = story->move, .side = LEFT, .turn = 1, .counting = story->move != MOVE_NONE,
				.sight = true });
		player_take(&player, mm, scene_up(&scene), PICTURE_SECONDS, &view);
		anybody = anybody || !scene.nobody || scene.other;
		anybody_else = anybody_else || scene.other;
		made_up += !anybody && tells_of_a_person(&view.sight);
		made_up_else += !anybody_else && view.sight.other;
		Vec truth[JOINTS];
		follow_joints(&placed, truth);
		float off = 0.0f;
		for (uint32_t joint = 0; joint < JOINTS; joint++)
			off += vec_length(vec_sub(view.body.joint[joint], truth[joint])) / JOINTS;
		uint32_t places = 0;
		uint32_t missed = 0;
		uint32_t wrong = 0;
		for (uint32_t place = 0; place < OUTLINE_PLACES; place++) {
			places += theirs[place];
			missed += theirs[place] && !player.outline.player[place];
			wrong += player.outline.player[place] && !theirs[place];
		}
		trace_picture(&trace, i, seconds, missed, wrong, off, truth);
		for (uint32_t k = 0; k < 2; k++) {
			const Held *const held = &story->held[k];
			if (seconds < held->from || seconds >= held->to)
				continue;
			Sum *const sum = &sums[k];
			sum->pictures++;
			sum->found += view.body.found;
			sum->off += view.body.found ? off : 0.0f;
			sum->high = fmaxf(sum->high, fabsf(player.outline.high - scene.high));
			sum->places += places;
			sum->missed += missed;
			sum->wrong += wrong;
			size[k] = view.body.size;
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
		const float size_off = size[k] - scene.tall;
		(void)put(what, sizeof what, "%-52s %4.1f to %4.1f s: missed %5.1f, wrong %5.1f, lost %5.1f of 100; joints %5.1f cm, floor %5.1f cm, size %+.2f",
			story->what, (double)held->from, (double)held->to, (double)missed, (double)wrong, (double)lost, (double)(off * 100.0f),
			(double)(sum->high * 100.0f), (double)size_off);
		tell(outcome, lost <= held->lost && missed <= held->missed && wrong <= held->wrong && off <= held->off && sum->high <= held->high &&
			fabsf(size_off) <= held->size, what);
	}
	if (view.stand != story->stand) {
		(void)put(what, sizeof what, "%s: at the end they are said to stand %s, and stand %s", story->what, player_stand_name(view.stand),
			player_stand_name(story->stand));
		tell(outcome, false, what);
	}
	const SightFound found = view.sight.found;
	(void)put(what, sizeof what, "%s: a person is told in %u pictures before anybody is there, and somebody else in %u without one; at "
		"the end %s is", story->what, (unsigned)made_up, (unsigned)made_up_else, sight_found_name(found));
	tell(outcome, made_up == 0 && made_up_else == 0 && (story->stand == PLAYER_NOBODY ? found <= SIGHT_NOBODY
		: story->post ? found == SIGHT_SOMETHING : found >= SIGHT_SOMEBODY), what);
	if (story->move != MOVE_NONE) {
		(void)put(what, sizeof what, "%s: %u counted of %u", story->what, (unsigned)view.count, (unsigned)story->did);
		tell(outcome, view.count + story->slack >= story->did && view.count <= story->did + story->slack, what);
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
				if (argc < 2 || strstr(stories[i].what, argv[1]))
					play(&stories[i], &outcomes[i]);
			}
			_exit(0);
		}
	}
	while (wait(NULL) > 0)
		;
	uint32_t passed = 0;
	uint32_t failed = 0;
	for (uint32_t i = 0; i < STORIES; i++) {
		fputs(outcomes[i].text, stdout);
		passed += outcomes[i].passed;
		failed += outcomes[i].failed;
		if (!outcomes[i].done && argc < 2) {
			printf("FAIL: %s: wasn't played to its end\n", stories[i].what);
			failed++;
		}
	}
	printf("%u passed, %u failed\n", (unsigned)passed, (unsigned)failed);
	return failed != 0;
}
