// Tests the counting of repetitions, src/reps.c, on GitHub's machine with joints that are known, for what a camera makes of
// them is tests/body_test.c's business: every exercise that has repetitions, done as people do them. Few go as far down as
// the coach, or hold their arms the same way; some take a rest at the bottom, begin there, or use the other leg. And done
// wrong, against each exercise's list of what is looked for (src/form.c): then nothing may be counted, and what is said has
// to be about what was wrong. So with the poses that are held, whose time mustn't go on.

#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "../src/figure.h"
#include "../src/follow.h"
#include "../src/form.h"
#include "../src/moves.h"
#include "../src/put.h"
#include "../src/reps.h"

static const float PI = 3.14159265f;
static const float PICTURE_SECONDS = 1.0f / 30.0f;

static unsigned passed;
static unsigned failed;
static uint32_t seed = 1;

static void check(bool good, const char *what)
{
	passed += good;
	failed += !good;
	if (!good)
		printf("FAIL: %s\n", what);
}

// -1 to 1, evenly.
static float even(void)
{
	seed = seed * 1664525u + 1013904223u;
	return (float)(seed >> 8) / 8388608.0f - 1.0f;
}

typedef enum { ARMS_AS_COACH, ARMS_HANG, ARMS_OUT, ARMS_ON_HIPS } Arms;

typedef struct {
	const char *what;
	// How far they go against the coach, and how many times as fast; and how long they stay where they are farthest, seconds.
	float depth, tempo, stay;
	Arms arms;
	bool other_side;
} Way;

static void solve_at(MoveId move, float t, int side, Skeleton *skeleton)
{
	Pose pose;
	move_pose(move, t, side, &pose);
	figure_solve(&pose, skeleton);
}

// Whether an exercise goes from one side to the other, and not out and back.
static bool swaps(MoveId move)
{
	return move_get(move)->reps == 2;
}

// Where in its round the coach is farthest from where it began.
static float farthest(MoveId move)
{
	Skeleton from;
	solve_at(move, 0.0f, LEFT, &from);
	Vec first[JOINTS];
	follow_joints(&from, first);
	float most = -1.0f;
	float at = 0.0f;
	for (uint32_t i = 0; i < 48; i++) {
		Skeleton now;
		Vec joint[JOINTS];
		solve_at(move, (float)i / 48.0f, LEFT, &now);
		follow_joints(&now, joint);
		float sum = 0.0f;
		for (uint32_t k = 0; k < JOINTS; k++)
			sum += vec_length(vec_sub(joint[k], first[k]));
		if (sum > most) {
			most = sum;
			at = (float)i / 48.0f;
		}
	}
	return at;
}

static void hold_arms(Arms arms, Vec joint[JOINTS])
{
	for (uint32_t side = LEFT; arms != ARMS_AS_COACH && side <= RIGHT; side++) {
		const float out = side == RIGHT ? 1.0f : -1.0f;
		const Vec shoulder = joint[JOINT_SHOULDER + side];
		const Vec elbow = arms == ARMS_HANG ? vec(0.03f * out, -0.28f, 0.0f) : arms == ARMS_OUT ? vec(0.0f, -0.02f, 0.28f)
			: vec(0.24f * out, -0.15f, -0.05f);
		const Vec hand = arms == ARMS_HANG ? vec(0.05f * out, -0.60f, 0.04f) : arms == ARMS_OUT ? vec(0.0f, -0.04f, 0.60f)
			: vec(0.02f * out, -0.40f, 0.05f);
		joint[JOINT_ELBOW + side] = vec_add(shoulder, elbow);
		joint[JOINT_HAND + side] = vec_add(shoulder, hand);
	}
}

static Body body;
// How far along the player was said to be, at the least and the most, and how unlike the coach.
static float least;
static float most;
static float unlike;
// What they were told last; and how many were counted of which the log would say that something hadn't come far enough.
static const char *said;
static uint32_t told_short;
// How many tries weren't one.
static uint32_t misses;

// Which legs can't be seen; and how many times as far off as usual the joints are.
static bool leg_hidden[2];
static float swims = 1.0f;

// The joints as the tracker has them, a centimetre or so off and swimming a little. A leg that can't be seen hangs from the hip to where its
// foot is.
static void take(Reps *reps, const Vec joint[JOINTS])
{
	static Vec off[JOINTS];
	body.found = true;
	body.size = 1.0f;
	for (uint32_t i = 0; i < JOINTS; i++) {
		off[i] = vec_scale(vec_add(off[i], vec(0.004f * even(), 0.004f * even(), 0.004f * even())), 0.94f);
		body.joint[i] = vec_add(joint[i], vec_scale(off[i], swims));
		body.seen[i] = 1.0f;
	}
	for (uint32_t side = LEFT; side <= RIGHT; side++) {
		if (!leg_hidden[side])
			continue;
		body.joint[JOINT_KNEE + side] = vec_mix(body.joint[JOINT_HIP + side], body.joint[JOINT_ANKLE + side], 0.5f);
		body.seen[JOINT_KNEE + side] = 0.05f;
		body.seen[JOINT_ANKLE + side] = 0.05f;
		body.seen[JOINT_TOE + side] = 0.05f;
	}
	const bool one_more = reps_take(reps, &body, PICTURE_SECONDS);
	uint32_t wants;
	const Want *const list = form_wants(reps->move, &wants);
	for (uint32_t i = 0; i < wants; i++)
		told_short += one_more && list[i].kind == WANT_GOES && reps->told[i] < 100.0f * list[i].much - 0.01f;
	said = reps_say(reps) ? reps_say(reps) : said;
	least = fminf(least, reps->at);
	most = fmaxf(most, reps->at);
	unlike = fmaxf(unlike, reps->unlike);
	misses = reps->misses;
}

// Somebody new, whose joints swim in a way of their own that no other test has a part in.
static void begin(Reps *reps, MoveId move, uint32_t number)
{
	reps_start(reps, move, LEFT);
	seed = 1000003u * number + 7919u * (uint32_t)move + 1u;
	least = 9.0f;
	most = -9.0f;
	unlike = 0.0f;
	said = NULL;
	told_short = 0;
	misses = 0;
	leg_hidden[LEFT] = false;
	leg_hidden[RIGHT] = false;
}

// How many of `rounds` rounds are counted, as repetitions.
static uint32_t play(MoveId move, const Way *way, uint32_t rounds, float *reach)
{
	static Reps reps;
	const Move *const coach = move_get(move);
	const int side = way->other_side ? RIGHT : LEFT;
	begin(&reps, move, (uint32_t)(way->depth * 100.0f + way->tempo * 1000.0f) + (uint32_t)way->arms);
	const float far = farthest(move);
	Skeleton rest;
	solve_at(move, 0.0f, side, &rest);
	float t = 0.0f;
	float stayed = 0.0f;
	// A second to get there, then the rounds, and a second after them.
	for (float left = 1.0f; left > 0.0f; left -= PICTURE_SECONDS) {
		Skeleton now;
		Vec joint[JOINTS];
		solve_at(move, t, side, &now);
		follow_joints(&now, joint);
		hold_arms(way->arms, joint);
		take(&reps, joint);
	}
	while (t < (float)rounds + 0.001f) {
		const float before = t - floorf(t);
		const float step = PICTURE_SECONDS * way->tempo / coach->seconds;
		if (before < far && before + step >= far && stayed < way->stay) {
			stayed += PICTURE_SECONDS;
		} else {
			t += step;
			stayed = before + step >= far ? stayed : 0.0f;
		}
		Skeleton now;
		Skeleton other = rest;
		solve_at(move, t, side, &now);
		if (swaps(move))
			solve_at(move, t + 0.5f, side, &other);
		Vec from[JOINTS];
		Vec joint[JOINTS];
		follow_joints(&other, from);
		follow_joints(&now, joint);
		for (uint32_t i = 0; i < JOINTS; i++)
			joint[i] = vec_mix(from[i], joint[i], swaps(move) ? 0.5f + way->depth / 2.0f : way->depth);
		hold_arms(way->arms, joint);
		take(&reps, joint);
	}
	if (reach)
		*reach = reps.reach;
	return reps.count;
}

// Whether half as far as the coach is no repetition: of strength that goes out and back, whatever its list says; but of calf raises,
// whose whole way is a hand's breadth, it is one.
static bool strict(MoveId move)
{
	return move_get(move)->kind == KIND_STRENGTH && !swaps(move) && move != MOVE_CALF_RAISE;
}

static void test_ways(void)
{
	enum { ROUNDS = 10 };
	static const Way ways[] = {
		{ "as the coach", 1.0f, 1.0f, 0.0f, ARMS_AS_COACH, false },
		{ "7 tenths as far", 0.7f, 1.0f, 0.0f, ARMS_AS_COACH, false },
		{ "half as far", 0.5f, 1.0f, 0.0f, ARMS_AS_COACH, false },
		{ "half as fast", 1.0f, 0.5f, 0.0f, ARMS_AS_COACH, false },
		{ "twice as fast", 1.0f, 2.0f, 0.0f, ARMS_AS_COACH, false },
		{ "staying there 2 s", 0.9f, 1.0f, 2.0f, ARMS_AS_COACH, false },
		{ "arms hanging", 0.9f, 1.0f, 0.0f, ARMS_HANG, false },
		{ "arms out in front", 0.9f, 1.0f, 0.0f, ARMS_OUT, false },
		{ "hands on the hips", 0.8f, 1.0f, 0.0f, ARMS_ON_HIPS, false },
		{ "with the other leg", 0.9f, 1.0f, 0.0f, ARMS_AS_COACH, true },
	};
	enum { WAYS = sizeof ways / sizeof ways[0] };
	printf("counted of what was done:\n");
	for (uint32_t i = 0; i < WAYS; i++)
		printf("%c %s\n", (char)('a' + i), ways[i].what);
	printf("%-14s", "");
	for (uint32_t i = 0; i < WAYS; i++)
		printf("%5c", (char)('a' + i));
	printf("\n");
	for (int id = MOVE_NONE + 1; id < MOVES; id++) {
		const MoveId move = (MoveId)id;
		const Move *const coach = move_get(move);
		if (!coach->reps)
			continue;
		printf("%-14s", move_key(move));
		const uint32_t done = ROUNDS * coach->reps;
		uint32_t counted[WAYS];
		uint32_t shorts = 0;
		uint32_t missed[WAYS];
		char how[WAYS][80];
		for (uint32_t i = 0; i < WAYS; i++) {
			const bool sensible = (ways[i].arms == ARMS_AS_COACH || (!coach->mat && move != MOVE_BOXING)) &&
				(!ways[i].other_side || coach->sided);
			counted[i] = sensible ? play(move, &ways[i], ROUNDS, NULL) : done;
			shorts += sensible ? told_short : 0;
			missed[i] = sensible ? misses : 0;
			(void)put(how[i], sizeof how[i], "%u told as none, %.2f to %.2f of the way, unlike %.2f", (unsigned)missed[i], (double)least,
				(double)most, (double)unlike);
			printf(sensible ? "%5u" : "    -", (unsigned)counted[i]);
		}
		printf("  of %u\n", (unsigned)done);
		char log[160];
		(void)put(log, sizeof log, "%s: the log has %u counted that came less far than is asked for", coach->name, (unsigned)shorts);
		check(shorts == 0, log);
		for (uint32_t i = 0; i < WAYS; i++) {
			char what[160];
			(void)put(what, sizeof what, "%s, %s: %u counted of %u, %s", coach->name, ways[i].what, (unsigned)counted[i], (unsigned)done,
				how[i]);
			// The first or the last of an exercise that swaps sides may be cut short by how it begins and ends.
			const uint32_t slack = swaps(move) ? 1 : 0;
			const bool wrong = (ways[i].depth == 0.5f && strict(move)) ||
				(move == MOVE_JACKS && (ways[i].arms == ARMS_HANG || ways[i].arms == ARMS_ON_HIPS));
			check(wrong ? counted[i] == 0 : counted[i] + slack >= done && counted[i] <= done + slack && missed[i] == 0, what);
		}
	}
}

// Whoever begins at the bottom has done one when they are up again, not when they are down.
static void test_beginning(void)
{
	for (int id = MOVE_NONE + 1; id < MOVES; id++) {
		const MoveId move = (MoveId)id;
		const Move *const coach = move_get(move);
		if (coach->reps != 1)
			continue;
		static Reps reps;
		const float far = farthest(move);
		reps_start(&reps, move, LEFT);
		uint32_t before = 0;
		uint32_t early = 0;
		for (float t = far; t < 4.999f; t += PICTURE_SECONDS / coach->seconds) {
			Skeleton now;
			Vec joint[JOINTS];
			solve_at(move, t, LEFT, &now);
			follow_joints(&now, joint);
			take(&reps, joint);
			early += reps.count > before && t - floorf(t) < far;
			before = reps.count;
		}
		char what[160];
		(void)put(what, sizeof what, "%s, begun at the far end: %u counted of 4, %u of them on the way out", coach->name, (unsigned)reps.count,
			(unsigned)early);
		check(reps.count == 4 && early == 0, what);
	}
}

// Done wrong ---------------------------------------------------------------------------------------------------------

// The coach's pose with something wrong in it, `far` of the way out.
typedef void Spoil(float far, Pose *pose);

static void bows(float far, Pose *pose)
{
	pose->hips = vec(0.0f, 0.945f - 0.02f * far, -0.17f * far);
	pose->pitch = 0.85f * far;
	pose->bend = 0.45f * far;
}

static void bows_with_soft_knees(float far, Pose *pose)
{
	bows(far, pose);
	pose->hips.y -= 0.07f * far;
}

static void leans_far_over(float far, Pose *pose)
{
	pose->pitch += 0.80f * far;
}

static void lies_on_thighs(float far, Pose *pose)
{
	pose->pitch += 1.10f * far;
}

static void stays_up(float far, Pose *pose)
{
	(void)far;
	pose->hips = vec(0.0f, 0.92f, -0.05f * far);
	for (int side = LEFT; side <= RIGHT; side++)
		pose->leg[side].a.z *= 0.65f;
}

static void steps_nowhere(float far, Pose *pose)
{
	(void)far;
	for (int side = LEFT; side <= RIGHT; side++)
		pose->leg[side].a.z *= 0.2f;
}

static void hips_in_the_air(float far, Pose *pose)
{
	(void)far;
	pose->hips.y += 0.27f;
	pose->pitch += 0.55f;
}

static void leans_aside(float far, Pose *pose)
{
	pose->roll += (pose->hips.x > 0.0f ? 1.0f : -1.0f) * 0.55f * far;
}

static void arms_stay_down(float far, Pose *pose)
{
	(void)far;
	for (int side = LEFT; side <= RIGHT; side++)
		pose->arm[side] = (Limb){ .a = vec(side == LEFT ? -0.1f : 0.1f, -1.0f, 0.0f), .b = vec(0.0f, -1.0f, 0.1f) };
}

static void feet_stay_together(float far, Pose *pose)
{
	(void)far;
	for (int side = LEFT; side <= RIGHT; side++)
		pose->leg[side].a.x = side == LEFT ? -0.08f : 0.08f;
}

static void hands_stay(float far, Pose *pose)
{
	Pose rest;
	(void)far;
	move_pose(MOVE_BIRD_DOG, 0.0f, LEFT, &rest);
	memcpy(pose->arm, rest.arm, sizeof pose->arm);
}

static void arms_stay_up(float far, Pose *pose)
{
	Pose rest;
	(void)far;
	move_pose(MOVE_DEAD_BUG, 0.0f, LEFT, &rest);
	memcpy(pose->arm, rest.arm, sizeof pose->arm);
}

static void legs_stay(float far, Pose *pose)
{
	Pose rest;
	(void)far;
	move_pose(MOVE_BIRD_DOG, 0.0f, LEFT, &rest);
	memcpy(pose->leg, rest.leg, sizeof pose->leg);
}

typedef struct {
	MoveId move;
	const char *what;
	Spoil *spoil;
	const char *say;
} Wrong;

static const Wrong wrongs[] = {
	{ MOVE_SQUAT, "bows", bows, "Bend your knees, not your back" },
	{ MOVE_SQUAT, "bows with soft knees", bows_with_soft_knees, "Bend your knees, not your back" },
	{ MOVE_SQUAT, "lies down on the thighs", lies_on_thighs, "Keep your chest up" },
	{ MOVE_LUNGE, "leans far over", leans_far_over, "Keep your back upright" },
	{ MOVE_LUNGE, "only steps back", stays_up, "Lower your back knee more" },
	{ MOVE_LUNGE, "only bends the knees", steps_nowhere, "Step farther back" },
	{ MOVE_PUSH_UP, "has the hips in the air", hips_in_the_air, "Keep your body in one line" },
	{ MOVE_SIDE_LEG, "leans to the other side", leans_aside, "Stand tall, don't lean" },
	{ MOVE_JACKS, "leaves the arms down", arms_stay_down, "Arms up, too" },
	{ MOVE_JACKS, "leaves the feet together", feet_stay_together, "Feet wider apart" },
	{ MOVE_BIRD_DOG, "leaves the hands on the floor", hands_stay, "Reach your arm out more" },
	{ MOVE_BIRD_DOG, "leaves the knees on the floor", legs_stay, "Stretch your leg out more" },
	{ MOVE_DEAD_BUG, "leaves the arms up", arms_stay_up, "Reach your arm back more" },
};

// How far out the coach is at that time of the round, 0 to 1, by how far their joints have gone.
static float out_at(MoveId move, float t)
{
	Skeleton rest;
	Skeleton far;
	Skeleton now;
	Vec from[JOINTS];
	Vec to[JOINTS];
	Vec joint[JOINTS];
	solve_at(move, 0.0f, LEFT, &rest);
	solve_at(move, farthest(move), LEFT, &far);
	solve_at(move, t, LEFT, &now);
	follow_joints(&rest, from);
	follow_joints(&far, to);
	follow_joints(&now, joint);
	float all = 0.0f;
	float gone = 0.0f;
	for (uint32_t i = 0; i < JOINTS; i++) {
		all += vec_length(vec_sub(to[i], from[i]));
		gone += vec_length(vec_sub(joint[i], from[i]));
	}
	return fminf(gone / all, 1.0f);
}

static void test_wrong(void)
{
	enum { ROUNDS = 5 };
	printf("\ndone wrong five times: counted, and what is said\n");
	for (uint32_t i = 0; i < sizeof wrongs / sizeof wrongs[0]; i++) {
		const Wrong *const wrong = &wrongs[i];
		const Move *const coach = move_get(wrong->move);
		static Reps reps;
		begin(&reps, wrong->move, i);
		for (float t = -0.3f; t < (float)ROUNDS + 0.3f; t += PICTURE_SECONDS / coach->seconds) {
			const float now = t < 0.0f || t > (float)ROUNDS ? 0.0f : t - floorf(t);
			Pose pose;
			Skeleton made;
			Vec joint[JOINTS];
			move_pose(wrong->move, now, LEFT, &pose);
			wrong->spoil(out_at(wrong->move, now), &pose);
			figure_solve(&pose, &made);
			follow_joints(&made, joint);
			take(&reps, joint);
		}
		char what[240];
		(void)put(what, sizeof what, "%s, who %s: %u counted, %u tries that weren't one, \"%s\"; %.2f to %.2f of the way, unlike %.2f",
			coach->name, wrong->what, (unsigned)reps.count, (unsigned)reps.misses, said ? said : "", (double)least, (double)most,
			(double)unlike);
		printf("%s\n", what);
		check(reps.count == 0 && said && strcmp(said, wrong->say) == 0 && reps.misses + 1 >= ROUNDS && reps.misses <= ROUNDS * coach->reps,
			what);
	}
}

// Whether the words are those for something that hasn't gone far enough, in an exercise's list.
static bool is_short(MoveId move, const char *words)
{
	uint32_t count;
	const Want *const wants = form_wants(move, &count);
	for (uint32_t i = 0; i < count; i++) {
		if (words && wants[i].kind == WANT_GOES && strcmp(words, wants[i].say) == 0)
			return true;
	}
	return false;
}

// Whoever goes only a little of the way.
static void test_short(void)
{
	enum { ROUNDS = 6 };
	printf("\ndone six times, but only a little of the way: counted, and what is said\n");
	for (int id = MOVE_NONE + 1; id < MOVES; id++) {
		const MoveId move = (MoveId)id;
		const Move *const coach = move_get(move);
		uint32_t count;
		const Want *const wants = form_wants(move, &count);
		if (!coach->reps || !count)
			continue;
		// Less than the least that is asked of anything in it.
		float depth = 1.0f;
		for (uint32_t i = 0; i < count; i++)
			depth = wants[i].kind == WANT_GOES ? fminf(depth, wants[i].much * (strict(move) || move == MOVE_LUNGE ? 0.80f : 0.65f)) : depth;
		static Reps reps;
		Skeleton rest;
		begin(&reps, move, 0);
		solve_at(move, move == MOVE_SKATERS ? 0.25f : 0.0f, LEFT, &rest);
		for (float t = -0.3f; t < (float)ROUNDS + 0.3f; t += PICTURE_SECONDS / coach->seconds) {
			Skeleton now;
			Vec from[JOINTS];
			Vec joint[JOINTS];
			solve_at(move, t < 0.0f || t > (float)ROUNDS ? 0.0f : t, LEFT, &now);
			follow_joints(&rest, from);
			follow_joints(&now, joint);
			for (uint32_t i = 0; i < JOINTS; i++)
				joint[i] = vec_mix(from[i], joint[i], depth);
			take(&reps, joint);
		}
		char what[240];
		(void)put(what, sizeof what, "%s, %.2f as far: %u counted, %u tries that weren't one, \"%s\"; %.2f to %.2f of the way", coach->name,
			(double)depth, (unsigned)reps.count, (unsigned)reps.misses, said ? said : "", (double)least, (double)most);
		printf("%s\n", what);
		// So little of a calf raise is no more than the joints swim; and of a climber's, whose one knee is out where the other comes in,
		// only half of it shows.
		check(reps.count == 0 && (is_short(move, said) || move == MOVE_CALF_RAISE || move == MOVE_CLIMBERS), what);
	}
}

// The least share of the coach's way that a list asks for, or 0 if it has only limits.
static float asked_least(const Form *form)
{
	float least = 0.0f;
	for (uint32_t i = 0; i < form->count; i++) {
		if (form->wants[i].kind == WANT_GOES && (least == 0.0f || form->wants[i].much < least))
			least = form->wants[i].much;
	}
	return least;
}

// Held as the coach holds it, or only kept up as they do, all of the time counts but for the first moments; and none for whoever only
// stands or lies there; and hardly any for whoever goes half as far from there as is asked for: of a neck that is what the joints swim by.
static void test_holds(void)
{
	const float seconds = 30.0f;
	printf("\nheld of 30 s as the coach does, and by whoever only stands or lies there, or goes half as far as is asked for\n");
	for (int id = MOVE_NONE + 1; id < MOVES; id++) {
		const MoveId move = (MoveId)id;
		const Move *const coach = move_get(move);
		static Reps reps;
		begin(&reps, move, 0);
		if (!reps.holds)
			continue;
		for (float now = 0.0f; now < seconds; now += PICTURE_SECONDS) {
			Skeleton made;
			Vec joint[JOINTS];
			solve_at(move, now / coach->seconds, LEFT, &made);
			follow_joints(&made, joint);
			take(&reps, joint);
		}
		const float held = reps.held;
		const char *const said_then = said;
		const float asked = asked_least(&reps.form);
		float idly[2];
		const char *said_idly[2];
		for (uint32_t k = 0; k < 2; k++) {
			begin(&reps, move, 1);
			for (float now = 0.0f; now < seconds; now += PICTURE_SECONDS) {
				Pose pose;
				Skeleton rest;
				Skeleton there;
				Vec from[JOINTS];
				Vec joint[JOINTS];
				pose_stand(&pose);
				if (move == MOVE_COBRA)
					move_pose(MOVE_COBRA, 0.0f, LEFT, &pose);
				else if (coach->mat)
					move_pose(MOVE_SUPERMAN, 0.0f, LEFT, &pose);
				figure_solve(&pose, &rest);
				solve_at(move, now / coach->seconds, LEFT, &there);
				follow_joints(&rest, from);
				follow_joints(&there, joint);
				for (uint32_t i = 0; i < JOINTS; i++)
					joint[i] = vec_mix(from[i], joint[i], k ? 0.5f * asked : 0.0f);
				take(&reps, joint);
			}
			idly[k] = reps.held;
			said_idly[k] = said;
		}
		char what[240];
		(void)put(what, sizeof what, "%s: %.1f s, \"%s\"; %.1f s, \"%s\"; and %.1f s, \"%s\"", coach->name, (double)held,
			said_then ? said_then : "", (double)idly[0], said_idly[0] ? said_idly[0] : "", (double)idly[1], said_idly[1] ? said_idly[1] : "");
		printf("%s\n", what);
		check(held > seconds - 1.0f - 0.45f * coach->seconds && idly[0] == 0.0f && said_idly[0], what);
		check(idly[1] < 0.1f * seconds && said_idly[1], what);
		if (!coach->mat)
			continue;
		// Nor for whoever hasn't gone down to the mat at all.
		begin(&reps, move, 2);
		for (float now = 0.0f; now < seconds; now += PICTURE_SECONDS) {
			Pose pose;
			Skeleton made;
			Vec joint[JOINTS];
			pose_stand(&pose);
			figure_solve(&pose, &made);
			follow_joints(&made, joint);
			take(&reps, joint);
		}
		(void)put(what, sizeof what, "%s, by whoever stands there: %.1f s, \"%s\"", coach->name, (double)reps.held, said ? said : "");
		printf("%s\n", what);
		check(reps.held == 0.0f && said, what);
	}
}

// Whoever only comes by the pose for a moment now and then doesn't hold it, if the coach stays there for longer.
static void moments_after(float before)
{
	const float seconds = 40.0f;
	for (int id = MOVE_NONE + 1; id < MOVES; id++) {
		const MoveId move = (MoveId)id;
		static Reps reps;
		begin(&reps, move, 0);
		uint32_t goes = WANTS_MAX;
		for (uint32_t k = 0; k < reps.form.count && goes == WANTS_MAX; k++)
			goes = reps.form.wants[k].kind == WANT_GOES ? k : WANTS_MAX;
		if (!reps.holds || goes == WANTS_MAX)
			continue;
		const float stays = reps.stays[goes];
		// Where the coach has gone farthest.
		float farthest = 0.0f;
		float most = 0.0f;
		for (float t = 0.0f; t < 1.0f; t += 0.02f) {
			Skeleton made;
			Vec joint[JOINTS];
			solve_at(move, t, LEFT, &made);
			follow_joints(&made, joint);
			const float gone = fabsf(form_sign(reps.form.wants[goes].sign, joint, 1.0f) - reps.form.rest[goes]);
			farthest = gone > most ? t : farthest;
			most = fmaxf(gone, most);
		}
		float held = 0.0f;
		for (float now = -before; now < seconds; now += PICTURE_SECONDS) {
			Pose pose;
			Skeleton made;
			Vec from[JOINTS];
			Vec joint[JOINTS];
			pose_stand(&pose);
			figure_solve(&pose, &made);
			follow_joints(&made, from);
			solve_at(move, farthest, LEFT, &made);
			follow_joints(&made, joint);
			const float since = now < 0.0f ? 0.3f : fmodf(now + 2.0f, 8.0f);
			const float share = since < 0.2f ? since / 0.2f : since < 0.4f ? 1.0f : since < 0.6f ? (0.6f - since) / 0.2f : 0.0f;
			held = now < 0.0f ? reps.held : held;
			for (uint32_t i = 0; i < JOINTS; i++)
				joint[i] = vec_mix(from[i], joint[i], share);
			take(&reps, joint);
		}
		char what[240];
		(void)put(what, sizeof what, "%s, for a moment of every eight seconds, after %.0f s of it: held for %.1f s of %.0f; it counts once it has been for %.1f s, and for %.1f s after",
			move_get(move)->name, (double)before, (double)(reps.held - held), (double)seconds, (double)stays, (double)reps.pause[goes]);
		printf("%s\n", what);
		check(stays == 0.0f || (before > 0.0f ? reps.held - held < reps.pause[goes] + 0.6f : reps.held == 0.0f), what);
		check(before == 0.0f || held > 0.8f * before, what);
	}
}

static void test_moments(void)
{
	moments_after(0.0f);
	moments_after(12.0f);
}

// Whoever steps from one foot to the other doesn't rise onto their toes, whatever the tracker says of their heels meanwhile.
static void test_steps(void)
{
	for (uint32_t steps = 0; steps < 2; steps++) {
		static Reps reps;
		begin(&reps, MOVE_CALF_RAISE, 0);
		const float once = move_get(MOVE_CALF_RAISE)->seconds;
		for (float now = 0.0f; now < 5.0f * once; now += PICTURE_SECONDS) {
			Skeleton made;
			Vec joint[JOINTS];
			solve_at(MOVE_CALF_RAISE, now / once, LEFT, &made);
			follow_joints(&made, joint);
			for (uint32_t i = 0; steps && i < JOINTS; i++)
				joint[i].x += 0.2f * sinf(now * 3.14f);
			take(&reps, joint);
		}
		char what[120];
		(void)put(what, sizeof what, "five rounds of calf raises%s: %u counted", steps ? " by whoever steps from side to side" : "", (unsigned)reps.count);
		printf("%s\n", what);
		check(steps ? reps.count <= 1 : reps.count >= 4, what);
	}
}

// Somebody's shoulders are found to turn less far than they do, in wide clothes about half as far. Whoever turns as the coach does has next
// to all of the time of it; whoever stands there and sways a little has none.
static void test_little_twists(void)
{
	static const float shares[] = { 1.0f, 0.7f, 0.5f, 0.12f };
	const float seconds = 30.0f;
	for (uint32_t i = 0; i < 4; i++) {
		static Reps reps;
		begin(&reps, MOVE_TWIST, i);
		for (float now = 0.0f; now < seconds; now += PICTURE_SECONDS) {
			Skeleton made;
			Vec joint[JOINTS];
			solve_at(MOVE_TWIST, now / move_get(MOVE_TWIST)->seconds, LEFT, &made);
			follow_joints(&made, joint);
			const Vec chest = joint[JOINT_CHEST];
			const Vec line = vec_sub(joint[JOINT_SHOULDER + RIGHT], joint[JOINT_SHOULDER + LEFT]);
			const float back = (1.0f - shares[i]) * atan2f(line.z, line.x);
			// The shoulders, the elbows and the hands.
			for (uint32_t k = JOINT_SHOULDER; k < JOINT_HIP; k++) {
				const Vec from = vec_sub(joint[k], chest);
				joint[k] = vec_add(chest, vec(from.x * cosf(back) + from.z * sinf(back), from.y, from.z * cosf(back) - from.x * sinf(back)));
			}
			take(&reps, joint);
		}
		char what[160];
		(void)put(what, sizeof what, "twists found to go %.2f as far: held for %.1f s of %.0f, \"%s\"", (double)shares[i], (double)reps.held,
			(double)seconds, said ? said : "");
		printf("%s\n", what);
		check(shares[i] >= 0.5f ? reps.held > 0.85f * seconds && (shares[i] < 0.7f || !said) : reps.held == 0.0f && said, what);
	}
}

// Whom the tracker has folded up is told from all that the coach does; and while they are, nothing is counted, held or said.
static void test_broken(void)
{
	float most_bent = 0.0f;
	uint32_t broken = 0;
	for (int id = MOVE_NONE + 1; id < MOVES; id++) {
		for (float t = 0.0f; t < 1.0f; t += 0.02f) {
			Skeleton now;
			Vec joint[JOINTS];
			solve_at((MoveId)id, t, LEFT, &now);
			follow_joints(&now, joint);
			broken += form_broken(joint);
			const Vec trunk = vec_unit(vec_sub(joint[JOINT_CHEST], joint[JOINT_HIPS]), vec(0.0f, 1.0f, 0.0f));
			const Vec neck = vec_unit(vec_sub(joint[JOINT_HEAD], joint[JOINT_CHEST]), vec(0.0f, 1.0f, 0.0f));
			most_bent = fmaxf(most_bent, acosf(fminf(fmaxf(vec_dot(trunk, neck), -1.0f), 1.0f)) * 57.29578f);
		}
	}
	printf("the coach's neck bends by %.0f degrees at most\n", (double)most_bent);
	check(broken == 0, "nothing that the coach does is taken for somebody folded up");
	static Reps reps;
	begin(&reps, MOVE_SQUAT, 9);
	const Move *const coach = move_get(MOVE_SQUAT);
	for (float t = 0.0f; t < 10.0f; t += PICTURE_SECONDS / coach->seconds) {
		Skeleton now;
		Vec joint[JOINTS];
		solve_at(MOVE_SQUAT, t - floorf(t), LEFT, &now);
		follow_joints(&now, joint);
		// The hips up beside the chest, and before it.
		joint[JOINT_HIPS] = vec_add(joint[JOINT_CHEST], vec(0.0f, 0.05f, 0.25f));
		take(&reps, joint);
	}
	check(reps.count == 0 && reps.misses == 0 && !said, "nothing is counted or said of somebody folded up");
}

typedef enum { STANDS, WALKS, SCRATCHES, STRETCHES, BENDS, IDLES } Idle;

static void idle_at(Idle idle, float seconds, Vec joint[JOINTS]);

// Squats of somebody who stands behind a table, or one of whose knees goes behind it at the bottom: the hips tell. So do those of whoever only
// dips or bows there.
static void test_hidden_legs(void)
{
	enum { ROUNDS = 6, HOWS = 5 };
	static const char *const hows[HOWS] = { "both legs are hidden", "the left leg is hidden", "both are at the bottom", "the right one is at the bottom",
		"both are but for the bottom" };
	static const struct {
		const char *what;
		float depth;
		uint32_t counts;
		const char *say;
	} dones[] = { { "squats", 1.0f, ROUNDS, NULL }, { "squats 0.8 as deep", 0.8f, ROUNDS, NULL }, { "dips", 0.42f, 0, "Go a little lower" },
		{ "bows", -1.0f, 0, NULL } };
	printf("\nsquats of somebody whose legs are out of sight\n");
	const Move *const coach = move_get(MOVE_SQUAT);
	for (uint32_t i = 0; i < HOWS * (sizeof dones / sizeof dones[0]); i++) {
		const uint32_t how = i % HOWS;
		static Reps reps;
		begin(&reps, MOVE_SQUAT, i);
		Skeleton rest;
		solve_at(MOVE_SQUAT, 0.0f, LEFT, &rest);
		for (float t = -0.3f; t < (float)ROUNDS + 0.3f; t += PICTURE_SECONDS / coach->seconds) {
			const float now = t < 0.0f || t > (float)ROUNDS ? 0.0f : t - floorf(t);
			const float out = out_at(MOVE_SQUAT, now);
			Vec from[JOINTS];
			Vec joint[JOINTS];
			follow_joints(&rest, from);
			if (dones[i / HOWS].depth > 0.0f) {
				Skeleton made;
				solve_at(MOVE_SQUAT, now, LEFT, &made);
				follow_joints(&made, joint);
				for (uint32_t k = 0; k < JOINTS; k++)
					joint[k] = vec_mix(from[k], joint[k], dones[i / HOWS].depth);
			} else {
				idle_at(BENDS, 4.0f * now, joint);
			}
			leg_hidden[LEFT] = how < 2 || (how == 2 && out > 0.5f) || (how == 4 && out < 0.5f);
			leg_hidden[RIGHT] = how == 0 || (how == 2 && out > 0.5f) || (how == 3 && out > 0.5f) || (how == 4 && out < 0.5f);
			take(&reps, joint);
		}
		char what[240];
		(void)put(what, sizeof what, "%s, while %s: %u counted of %u, %u tries that weren't one, \"%s\"", dones[i / HOWS].what, hows[how],
			(unsigned)reps.count, (unsigned)dones[i / HOWS].counts, (unsigned)reps.misses, said ? said : "");
		printf("%s\n", what);
		const char *const say = dones[i / HOWS].say;
		check(reps.count == dones[i / HOWS].counts && (dones[i / HOWS].counts ? !said : say ? said && strcmp(said, say) == 0 : true), what);
	}
	// Deep down and upright, the one leg out of sight and the other found farther and farther out to the side: less and less like the coach,
	// and a squat all the same. The last is about as unlike as may be.
	for (uint32_t i = 0; i < 6; i++) {
		static Reps reps;
		begin(&reps, MOVE_SQUAT, 40 + i);
		const float out = 0.08f * (float)i;
		const uint32_t least = i < 5 ? ROUNDS : ROUNDS - 1;
		float unlike_there = 0.0f;
		for (float t = -0.3f; t < (float)ROUNDS + 0.3f; t += PICTURE_SECONDS / coach->seconds) {
			const float now = t < 0.0f || t > (float)ROUNDS ? 0.0f : t - floorf(t);
			const float share = out_at(MOVE_SQUAT, now);
			Pose up;
			Pose down;
			Skeleton from;
			Skeleton to;
			Skeleton made;
			Vec joint[JOINTS];
			pose_stand(&up);
			move_pose(MOVE_SQUAT, farthest(MOVE_SQUAT), LEFT, &down);
			down.pitch = 0.16f;
			down.bend = 0.08f;
			down.hips.y = 0.45f;
			figure_solve(&up, &from);
			figure_solve(&down, &to);
			figure_between(&from, &to, share, &made);
			follow_joints(&made, joint);
			joint[JOINT_KNEE + RIGHT].x += out * share;
			joint[JOINT_ANKLE + RIGHT].x += 1.5f * out * share;
			leg_hidden[LEFT] = share > 0.4f;
			take(&reps, joint);
			unlike_there = share > 0.95f ? fmaxf(unlike_there, reps.unlike) : unlike_there;
		}
		char what[240];
		(void)put(what, sizeof what,
			"deep and upright, one leg hidden, the other %.2f m out to the side: %u counted of %u, %u tries that weren't one, \"%s\"; unlike %.2f",
			(double)out, (unsigned)reps.count, (unsigned)ROUNDS, (unsigned)reps.misses, said ? said : "", (double)unlike_there);
		printf("%s\n", what);
		check(reps.count >= least && reps.count <= ROUNDS && !said, what);
	}
	leg_hidden[LEFT] = false;
	leg_hidden[RIGHT] = false;
}

// Somebody whose feet stand still: how high their hips are and how far back, metres, how far they lean, degrees, how far apart each of their
// feet is from the middle, and how far up they hold their arms from hanging, radians.
typedef struct {
	float hips, back, lean, feet, raise;
} Seat;

static void seat_at(const Seat *seat, Skeleton *skeleton)
{
	Pose pose;
	pose_stand(&pose);
	pose.hips = vec(0.0f, seat->hips, -seat->back);
	pose.pitch = seat->lean * PI / 180.0f;
	const float arms = seat->raise + pose.pitch;
	for (int i = LEFT; i <= RIGHT; i++) {
		const float out = i == RIGHT ? 1.0f : -1.0f;
		pose.leg[i] = (Limb){ .planted = true, .a = vec(out * seat->feet, 0.085f, 0.0f), .b = vec(0.2f * out, 0.0f, 1.0f) };
		pose.arm[i] = (Limb){ .a = vec(0.12f * out, -cosf(arms), sinf(arms)), .b = vec(0.04f * out, -cosf(arms), sinf(arms) + 0.12f) };
	}
	figure_solve(&pose, skeleton);
}

static float ease(float t)
{
	t = fminf(fmaxf(t, 0.0f), 1.0f);
	return t * t * (3.0f - 2.0f * t);
}

static const char *const hidden_names[] = { "with both legs in sight", "one leg hidden", "both legs hidden" };

// Whoever sits before the sensor and leans forward and back does no squats, whether their legs can be seen or not: their hips stay where
// they are.
static void test_leaning(void)
{
	static const float hips[] = { 0.48f, 0.58f };
	static const float leans[] = { -20.0f, 0.0f, 10.0f };
	static const float farther[] = { 20.0f, 30.0f, 40.0f, 50.0f };
	enum { TIMES = 5, WAYS = 2 * 3 * 4 * 3 };
	printf("\nforward and back on a seat: counted as squats\n");
	for (uint32_t i = 0; i < WAYS; i++) {
		const Seat back = { hips[i % 2], 0.42f, leans[i / 2 % 3], 0.12f, 0.5f };
		const Seat forward = { back.hips, back.back, back.lean + farther[i / 6 % 4], back.feet, 0.9f };
		const uint32_t hidden = i / 24;
		static Reps reps;
		begin(&reps, MOVE_SQUAT, i);
		Skeleton from;
		Skeleton to;
		seat_at(&back, &from);
		seat_at(&forward, &to);
		for (float t = -2.0f; t < 3.5f * TIMES; t += PICTURE_SECONDS) {
			const float now = t < 0.0f ? 0.0f : fmodf(t, 3.5f);
			Skeleton made;
			Vec joint[JOINTS];
			figure_between(&from, &to, ease(now / 0.6f) - ease((now - 1.1f) / 0.6f), &made);
			follow_joints(&made, joint);
			leg_hidden[LEFT] = hidden > 0;
			leg_hidden[RIGHT] = hidden > 1;
			take(&reps, joint);
		}
		char what[200];
		(void)put(what, sizeof what, "the hips %.2f m high, from %.0f degrees to %.0f, %s: %u counted", (double)back.hips, (double)back.lean,
			(double)forward.lean, hidden_names[hidden], (unsigned)reps.count);
		if (reps.count)
			printf("%s\n", what);
		check(reps.count == 0, what);
	}
}

// Whoever goes down once, waits there and goes up and down a little before they get up has done one squat.
static void test_bouncing(void)
{
	enum { BOUNCES = 5, WAYS = 2 * 3 * 3 };
	static const float deeps[] = { 1.0f, 1.15f };
	static const float bounces[] = { 0.0f, 0.08f, 0.12f };
	const float every = 1.6f;
	printf("\none squat, with some bounces at the bottom: counted\n");
	for (uint32_t i = 0; i < WAYS; i++) {
		const float deep = deeps[i % 2];
		const float bounce = bounces[i / 2 % 3];
		const uint32_t hidden = i / 6;
		static Reps reps;
		begin(&reps, MOVE_SQUAT, i);
		for (float t = -1.5f; t < 6.0f + BOUNCES * every; t += PICTURE_SECONDS) {
			const float up = 4.0f + BOUNCES * every;
			const float down = ease(t) - ease(t - up);
			const bool there = t > 3.0f && t < 3.0f + BOUNCES * every;
			const Seat now = { 0.945f - 0.435f * deep * down + (there ? bounce * (0.5f - 0.5f * cosf(2.0f * PI * (t - 3.0f) / every)) : 0.0f),
				0.2f * deep * down, 20.0f * down, 0.165f, 0.1f + 0.3f * down };
			Skeleton made;
			Vec joint[JOINTS];
			seat_at(&now, &made);
			follow_joints(&made, joint);
			leg_hidden[LEFT] = hidden > 0 && down > 0.5f;
			leg_hidden[RIGHT] = hidden > 1 && down > 0.5f;
			take(&reps, joint);
		}
		char what[200];
		(void)put(what, sizeof what, "%.2f as deep, bounced by %.2f m, %s: %u counted", (double)deep, (double)bounce, hidden_names[hidden],
			(unsigned)reps.count);
		printf("%s\n", what);
		check(reps.count == 1, what);
	}
}

// One squat, held for a while, one leg out of sight and the other found so far out to the side that it looks unlike the coach's: it counts
// once, and nothing is said. And whoever goes up and down there by half the way before they get up has done one.
static void one_at(float deep, float held, float bounce, float every, uint32_t bounces, float aside, float t, Vec joint[JOINTS], float *down)
{
	const float up = 1.0f + held + every * (float)bounces;
	*down = ease(t) - ease(t - up);
	const bool there = t > 1.0f + held && t < up;
	const Seat now = { 0.945f - 0.435f * deep * *down + (there ? bounce * (0.5f - 0.5f * cosf(2.0f * PI * (t - 1.0f - held) / every)) : 0.0f),
		0.2f * deep * *down, 18.0f * *down, 0.165f, 0.1f + 0.3f * *down };
	Skeleton made;
	seat_at(&now, &made);
	follow_joints(&made, joint);
	joint[JOINT_KNEE + RIGHT].x += (0.10f + aside) * *down;
	joint[JOINT_ANKLE + RIGHT].x += 1.5f * aside * *down;
}

static void test_held_squats(void)
{
	static const float asides[] = { 0.24f, 0.30f, 0.33f, 0.36f, 0.38f };
	static const float helds[] = { 0.0f, 1.0f, 2.0f, 3.0f, 4.0f };
	enum { PEOPLE = 8 };
	printf("\none squat, held, one leg hidden and the other out to the side: counted, and told that it wasn't one, of %u\n", (unsigned)PEOPLE);
	for (uint32_t i = 0; i < 25; i++) {
		uint32_t once = 0;
		uint32_t twice = 0;
		uint32_t told = 0;
		float unlike_there = 0.0f;
		for (uint32_t person = 0; person < PEOPLE; person++) {
			static Reps reps;
			begin(&reps, MOVE_SQUAT, 100 * i + person);
			const float deep = 0.9f + 0.1f * (float)(person % 4);
			for (float t = -1.5f; t < 3.5f + helds[i % 5]; t += PICTURE_SECONDS) {
				Vec joint[JOINTS];
				float down;
				one_at(deep, helds[i % 5], 0.0f, 1.0f, 0, asides[i / 5], t, joint, &down);
				leg_hidden[LEFT] = down >= 0.5f;
				take(&reps, joint);
				unlike_there = down > 0.95f ? fmaxf(unlike_there, reps.unlike) : unlike_there;
			}
			once += reps.count == 1;
			twice += reps.count > 1;
			told += reps.misses;
		}
		char what[200];
		(void)put(what, sizeof what, "%.2f m to the side, held for %.0f s: %u, %u told, %u twice; unlike up to %.2f", (double)asides[i / 5],
			(double)helds[i % 5], (unsigned)once, (unsigned)told, (unsigned)twice, (double)unlike_there);
		printf("%s\n", what);
		check(once + 1 >= PEOPLE && twice == 0 && told == 0, what);
	}
}

static void test_long_bounces(void)
{
	static const float asides[] = { 0.0f, 0.30f, 0.34f, 0.38f };
	static const float bounces[] = { 0.09f, 0.12f, 0.15f, 0.18f };
	static const float everys[] = { 1.0f, 1.6f, 2.4f };
	static const float helds[] = { 0.2f, 0.8f, 1.5f, 2.2f };
	printf("\none squat with bounces at the bottom, one leg hidden and the other out to the side: none, one, more of\n");
	for (uint32_t i = 0; i < 16; i++) {
		uint32_t counts[3] = { 0, 0, 0 };
		for (uint32_t k = 0; k < 3 * 4 * 2 * 2; k++) {
			static Reps reps;
			begin(&reps, MOVE_SQUAT, 1000 + 100 * i + k);
			const float every = everys[k % 3];
			const float held = helds[k / 3 % 4];
			const uint32_t times = k / 12 % 2 ? 3 : 1;
			for (float t = -1.5f; t < 3.5f + held + every * (float)times; t += PICTURE_SECONDS) {
				Vec joint[JOINTS];
				float down;
				one_at(k / 24 ? 1.2f : 1.0f, held, bounces[i % 4], every, times, asides[i / 4], t, joint, &down);
				leg_hidden[LEFT] = down >= 0.5f;
				take(&reps, joint);
			}
			counts[reps.count < 2 ? reps.count : 2]++;
		}
		char what[200];
		(void)put(what, sizeof what, "%.2f m to the side, bounced by %.2f m: %u, %u, %u", (double)asides[i / 4], (double)bounces[i % 4],
			(unsigned)counts[0], (unsigned)counts[1], (unsigned)counts[2]);
		printf("%s\n", what);
		check(counts[2] == 0, what);
	}
}

// With a sofa right behind somebody whose knees are no higher than its seat, a leg is found sunk into that: the knee near the floor and the foot
// behind them, as of whoever kneels. If the net says where that knee is, they do squats; if it doesn't know either, they may be kneeling.
static void test_sunk_leg(void)
{
	const float each = move_get(MOVE_SQUAT)->seconds;
	for (uint32_t told = 0; told < 2; told++) {
		static Reps reps;
		begin(&reps, MOVE_SQUAT, told + 1);
		for (float t = -1.5f; t < 5.0f * each + 1.0f; t += PICTURE_SECONDS) {
			Skeleton figure;
			Vec joint[JOINTS];
			solve_at(MOVE_SQUAT, t < 0.0f || t > 5.0f * each ? 0.0f : fmodf(t / each, 1.0f), LEFT, &figure);
			follow_joints(&figure, joint);
			const float sunk = fminf(fmaxf((0.85f - joint[JOINT_HIPS].y) / 0.20f, 0.0f), 1.0f);
			for (uint32_t side = LEFT; side <= RIGHT; side++)
				body.knee[side] = told ? joint[JOINT_KNEE + side].y : 0.0f;
			joint[JOINT_KNEE + LEFT].y += (0.15f - joint[JOINT_KNEE + LEFT].y) * sunk;
			joint[JOINT_ANKLE + LEFT].z -= 0.35f * sunk;
			joint[JOINT_TOE + LEFT].z -= 0.35f * sunk;
			take(&reps, joint);
		}
		char what[160];
		(void)put(what, sizeof what, "a leg sunk into a sofa, the net %s: %u squats counted of 5", told ? "says where the knee is" : "doesn't know the knee",
			(unsigned)reps.count);
		printf("%s\n", what);
		check(reps.count == (told ? 5 : 0), what);
	}
	body.knee[LEFT] = body.knee[RIGHT] = 0.0f;
}

// Whoever goes down on one knee and ties a shoe does no squats either; nor if the thigh they kneel by, which points at the sensor or hides behind
// the other, is found more level than it is.
static void test_ties_shoe(void)
{
	static const float quick[] = { 0.8f, 1.2f };
	static const float levels[] = { 0.0f, 40.0f, 65.0f };
	for (uint32_t i = 0; i < 6; i++) {
		const float level = levels[i / 2] * PI / 180.0f;
		static Reps reps;
		begin(&reps, MOVE_SQUAT, i);
		Pose pose;
		Skeleton from;
		Skeleton to;
		pose_stand(&pose);
		figure_solve(&pose, &from);
		pose.hips = vec(0.0f, 0.50f, -0.05f);
		pose.pitch = PI / 4.0f;
		pose.leg[LEFT] = (Limb){ .planted = true, .a = vec(-0.12f, 0.085f, 0.35f), .b = vec(0.0f, 0.4f, 1.0f) };
		pose.leg[RIGHT] = (Limb){ .planted = true, .a = vec(0.12f, 0.08f, -0.42f), .b = vec(0.0f, -1.0f, 0.4f) };
		for (int side = LEFT; side <= RIGHT; side++)
			pose.arm[side].a = pose.arm[side].b = vec(side == RIGHT ? 0.12f : -0.12f, -0.88f, 0.48f);
		figure_solve(&pose, &to);
		for (float t = -1.5f; t < 3.0f * (2.0f * quick[i % 2] + 2.5f); t += PICTURE_SECONDS) {
			const float now = t < 0.0f ? 0.0f : fmodf(t, 2.0f * quick[i % 2] + 2.5f);
			const float down = ease(now / quick[i % 2]) - ease((now - quick[i % 2] - 1.0f) / quick[i % 2]);
			Skeleton made;
			Vec joint[JOINTS];
			figure_between(&from, &to, down, &made);
			follow_joints(&made, joint);
			if (level > 0.0f) {
				const Vec hip = joint[JOINT_HIP + RIGHT];
				const float thigh = vec_length(vec_sub(joint[JOINT_KNEE + RIGHT], hip));
				const Vec found = vec(hip.x, hip.y - thigh * cosf(level), hip.z + thigh * sinf(level));
				joint[JOINT_KNEE + RIGHT] = vec_mix(joint[JOINT_KNEE + RIGHT], found, down);
			}
			take(&reps, joint);
		}
		char what[160];
		(void)put(what, sizeof what, "a shoe tied on one knee, down in %.1f s, that thigh found level by %.0f degrees: %u squats counted of 3 times",
			(double)quick[i % 2], (double)levels[i / 2], (unsigned)reps.count);
		printf("%s\n", what);
		check(reps.count == 0, what);
	}
}

// Whoever sits down on the floor and gets up again does no squats, however slowly and whatever is seen of their legs.
static void test_sits_on_floor(void)
{
	enum { TIMES = 3 };
	for (uint32_t i = 0; i < 6; i++) {
		const float quick = i % 2 ? 1.2f : 0.8f;
		const float stays = i % 2 ? 2.0f : 0.5f;
		static Reps reps;
		begin(&reps, MOVE_SQUAT, i);
		Pose pose;
		Skeleton from;
		Skeleton to;
		pose_stand(&pose);
		figure_solve(&pose, &from);
		pose.hips = vec(0.0f, 0.12f, -0.35f);
		pose.pitch = -7.0f * PI / 180.0f;
		pose.bend = -3.0f * PI / 180.0f;
		for (int side = LEFT; side <= RIGHT; side++) {
			const float out = side == RIGHT ? 1.0f : -1.0f;
			pose.leg[side] = (Limb){ .planted = true, .a = vec(0.12f * out, 0.085f, 0.25f), .b = vec(0.2f * out, 1.0f, 0.3f) };
			pose.arm[side] = (Limb){ .a = vec(0.12f * out, -1.0f, -0.07f), .b = vec(0.04f * out, -1.0f, 0.05f) };
		}
		figure_solve(&pose, &to);
		const float each = 2.0f * quick + stays + 1.3f;
		for (float t = -1.5f; t < TIMES * each; t += PICTURE_SECONDS) {
			const float now = t < 0.0f ? 0.0f : fmodf(t, each);
			const float down = ease(now / quick) - ease((now - quick - stays) / quick);
			Skeleton made;
			Vec joint[JOINTS];
			figure_between(&from, &to, down, &made);
			follow_joints(&made, joint);
			leg_hidden[LEFT] = i / 2 > 0 && down > 0.5f;
			leg_hidden[RIGHT] = i / 2 > 1 && down > 0.5f;
			take(&reps, joint);
		}
		char what[200];
		(void)put(what, sizeof what, "down on the floor and up again in %.1f s, %s: %u squats counted of %u times, \"%s\"", (double)quick,
			hidden_names[i / 2], (unsigned)reps.count, (unsigned)TIMES, said ? said : "");
		printf("%s\n", what);
		check(reps.count == 0, what);
	}
}

// Whoever has as much of a thing as is asked for, and of the rest so little that none counts, is told so even if they have far more of
// it: the heels of whoever hardly kicks come up far, but the knee stays where it was.
static void test_little_kicks(void)
{
	enum { ROUNDS = 12 };
	static const float depths[] = { 0.33f, 0.36f };
	const Move *const coach = move_get(MOVE_BUTT_KICKS);
	for (uint32_t i = 0; i < 2; i++) {
		static Reps reps;
		Skeleton rest;
		begin(&reps, MOVE_BUTT_KICKS, i);
		solve_at(MOVE_BUTT_KICKS, 0.0f, LEFT, &rest);
		for (float t = -0.5f; t < (float)ROUNDS; t += PICTURE_SECONDS / coach->seconds) {
			Skeleton now;
			Skeleton made;
			Vec joint[JOINTS];
			solve_at(MOVE_BUTT_KICKS, t < 0.0f ? 0.0f : t - floorf(t), LEFT, &now);
			figure_between(&rest, &now, depths[i], &made);
			follow_joints(&made, joint);
			take(&reps, joint);
		}
		char what[200];
		(void)put(what, sizeof what, "%s, %.2f as far: %u counted of %u, %u tries that weren't one, \"%s\"", coach->name, (double)depths[i],
			(unsigned)reps.count, (unsigned)(ROUNDS * coach->reps), (unsigned)reps.misses, said ? said : "");
		printf("%s\n", what);
		check(reps.count < ROUNDS / 2 && reps.misses > ROUNDS / 2 && said, what);
	}
}

// Each list, and how the coach comes by it: the sign at rest, and at the end that it is told for.
static void print_lists(void)
{
	printf("what is looked for: the coach at rest, at the near end and at the far one\n");
	for (int id = MOVE_NONE + 1; id < MOVES; id++) {
		static Reps reps;
		reps_start(&reps, (MoveId)id, LEFT);
		if (!reps.form.count)
			printf("%-14s nothing\n", move_key((MoveId)id));
		for (uint32_t i = 0; i < reps.form.count; i++) {
			const Want *const want = &reps.form.wants[i];
			printf("%-14s %-11s %7.2f %7.2f %7.2f, %s %.2f, \"%s\"\n", i ? "" : move_key((MoveId)id), form_sign_name(want->sign),
				(double)reps.form.rest[i], (double)reps.form.there[0][i], (double)reps.form.there[1][i],
				want->kind == WANT_GOES ? "goes" : want->kind == WANT_NOT_ABOVE ? "not above by" : want->kind == WANT_NOT_BELOW ? "not below by"
				: "within", (double)want->much, want->say);
		}
	}
}

// Somebody who does none of it.
static void idle_at(Idle idle, float seconds, Vec joint[JOINTS])
{
	Pose pose;
	Skeleton skeleton;
	pose_stand(&pose);
	if (idle == WALKS) {
		// A step of 0.6 m each half second, the arms swinging against the legs.
		const float turn = seconds * 2.0f * PI;
		pose.hips.y -= 0.025f + 0.02f * cosf(2.0f * turn);
		for (int i = LEFT; i <= RIGHT; i++) {
			const float s = i == LEFT ? sinf(turn) : -sinf(turn);
			const float up = i == LEFT ? fmaxf(cosf(turn), 0.0f) : fmaxf(-cosf(turn), 0.0f);
			const Vec hip = figure_hip(&pose, i);
			pose.leg[i] = (Limb){ .planted = true, .a = vec(hip.x, 0.085f + 0.10f * up, hip.z + 0.30f * s), .b = vec(0.0f, 0.1f, 1.0f) };
			pose.arm[i] = (Limb){ .a = vec(0.0f, -1.0f, -0.35f * s), .b = vec(0.0f, -1.0f, 0.25f - 0.35f * s) };
		}
		// To one side of the room and back, a metre a second.
		const float path = fmodf(seconds, 5.0f);
		pose.hips.x += path < 2.5f ? path - 1.25f : 3.75f - path;
		for (int i = LEFT; i <= RIGHT; i++)
			pose.leg[i].a.x += path < 2.5f ? path - 1.25f : 3.75f - path;
	}
	if (idle == SCRATCHES || idle == STRETCHES || idle == BENDS) {
		// Up and down again every four seconds.
		const float share = 0.5f - 0.5f * cosf(seconds * 0.5f * PI);
		Pose up = pose;
		up.arm[RIGHT] = (Limb){ .planted = true, .a = vec(0.15f, 1.66f, 0.06f), .b = vec(1.0f, -0.2f, 0.3f) };
		if (idle == STRETCHES) {
			up.arm[LEFT] = (Limb){ .a = vec(-0.15f, 1.0f, 0.0f), .b = vec(0.0f, 1.0f, 0.0f) };
			up.arm[RIGHT] = (Limb){ .a = vec(0.15f, 1.0f, 0.0f), .b = vec(0.0f, 1.0f, 0.0f) };
		}
		if (idle == BENDS) {
			// For a glass on the floor.
			up = pose;
			up.hips = vec(0.0f, 0.90f, -0.20f);
			up.pitch = 0.7f;
			up.bend = 0.7f;
			up.arm[RIGHT] = (Limb){ .a = vec(0.0f, -1.0f, 0.2f), .b = vec(0.0f, -1.0f, 0.2f) };
		}
		Skeleton down;
		Skeleton raised;
		figure_solve(&pose, &down);
		figure_solve(&up, &raised);
		figure_between(&down, &raised, share, &skeleton);
	} else {
		figure_solve(&pose, &skeleton);
	}
	follow_joints(&skeleton, joint);
}

// The coach goes on all through the pause before, and whoever keeps up with her is somewhere on the way as the counting begins. What
// they do is right: each one that they begin from then on counts, and nothing is said.
static void test_under_way(void)
{
	enum { STARTS = 24, ROUNDS = 5 };
	for (int id = MOVE_NONE + 1; id < MOVES; id++) {
		const MoveId move = (MoveId)id;
		const Move *const coach = move_get(move);
		if (!coach->reps || coach->mat)
			continue;
		static Reps reps;
		uint32_t fewest = 1000;
		uint32_t told = 0;
		for (uint32_t from = 0; from < STARTS; from++) {
			begin(&reps, move, from);
			for (float t = (float)from / STARTS; t < ROUNDS + 0.2f; t += PICTURE_SECONDS / coach->seconds) {
				Skeleton now;
				Vec joint[JOINTS];
				solve_at(move, t - floorf(t), LEFT, &now);
				follow_joints(&now, joint);
				const uint32_t before = reps.misses;
				take(&reps, joint);
				if (reps.misses > before)
					printf("%s, begun at %.2f: at %.2f, try %u, \"%s\": %.0f %.0f %.0f %.0f\n", coach->name,
						(double)from / STARTS, (double)t, (unsigned)reps.tries, reps_say(&reps), (double)reps.told[0],
						(double)reps.told[1], (double)reps.told[2], (double)reps.told[3]);
			}
			fewest = reps.count < fewest ? reps.count : fewest;
			told += reps.misses;
		}
		char what[160];
		(void)put(what, sizeof what, "%s, under way as it begins: at least %u counted of %u, %u tries said not to be one", coach->name,
			(unsigned)fewest, (unsigned)((ROUNDS - 1) * coach->reps), (unsigned)told);
		check(fewest + (coach->reps > 1) >= (ROUNDS - 1) * coach->reps && told == 0, what);
	}
}

static void test_idling(void)
{
	static const char *const names[IDLES] = { "stands", "walks about", "scratches their head", "stretches their arms up",
		"bends down" };
	printf("\ncounted in 20 s, and told that it wasn't one, of somebody who\n");
	printf("%-14s%8s%8s%10s%10s%10s\n", "", "stands", "walks", "scratches", "stretches", "bends");
	for (int id = MOVE_NONE + 1; id < MOVES; id++) {
		const MoveId move = (MoveId)id;
		const Move *const coach = move_get(move);
		if (!coach->reps || coach->mat)
			continue;
		uint32_t counted[IDLES];
		uint32_t told[IDLES];
		char how[IDLES][100];
		printf("%-14s", move_key(move));
		for (int idle = 0; idle < IDLES; idle++) {
			static Reps reps;
			begin(&reps, move, (uint32_t)idle);
			for (float seconds = 0.0f; seconds < 20.0f; seconds += PICTURE_SECONDS) {
				Vec joint[JOINTS];
				idle_at((Idle)idle, seconds, joint);
				take(&reps, joint);
			}
			counted[idle] = reps.count;
			told[idle] = reps.misses;
			printf(idle < SCRATCHES ? "%4u %3u" : "%6u %3u", (unsigned)reps.count, (unsigned)reps.misses);
			(void)put(how[idle], sizeof how[idle], "%.2f to %.2f of the way, unlike %.2f, \"%s\"", (double)least, (double)most, (double)unlike,
				said ? said : "");
		}
		static Reps of_move;
		reps_start(&of_move, move, LEFT);
		printf("   %.2f m by the arms, %.2f m by the rest, %.2f m to either side%s\n", (double)of_move.arms_way, (double)of_move.rest_way,
			(double)of_move.roams, of_move.heels ? ", by the heels" : "");
		for (int idle = 0; idle < IDLES; idle++) {
			char what[240];
			(void)put(what, sizeof what, "%s: %u counted and %u missed of somebody who %s, %s", coach->name, (unsigned)counted[idle],
				(unsigned)told[idle], names[idle], how[idle]);
			// The arms are all there is to boxing, and a skater goes from side to side; and whoever sets off for the kitchen takes a
			// step or two before it shows.
			const bool alike = (idle >= SCRATCHES && move == MOVE_BOXING) || (idle == WALKS && move == MOVE_SKATERS);
			check(alike || counted[idle] <= (idle == WALKS ? 3 : 1), what);
			// Whoever only stands there hears nothing; but for a skater, who never does.
			check(idle != STANDS || told[idle] == 0 || move == MOVE_SKATERS, what);
		}
	}
}

// Those who do one side of an exercise and then the same again, not the other.
static void test_one_side_only(void)
{
	static const MoveId moves[] = { MOVE_LUNGE, MOVE_MARCH, MOVE_HIGH_KNEES, MOVE_BIRD_DOG, MOVE_DEAD_BUG };
	for (uint32_t i = 0; i < sizeof moves / sizeof moves[0]; i++) {
		const Move *const coach = move_get(moves[i]);
		static Reps reps;
		begin(&reps, moves[i], 0);
		Skeleton rest;
		solve_at(moves[i], 0.0f, LEFT, &rest);
		const float far = farthest(moves[i]);
		for (float seconds = 0.0f; seconds < 5.0f * coach->seconds; seconds += PICTURE_SECONDS) {
			Skeleton now;
			Skeleton made;
			Vec joint[JOINTS];
			solve_at(moves[i], far, LEFT, &now);
			figure_between(&rest, &now, 0.5f - 0.5f * cosf(seconds / coach->seconds * 2.0f * PI), &made);
			follow_joints(&made, joint);
			take(&reps, joint);
		}
		char what[160];
		(void)put(what, sizeof what, "%s, the same side five times: %u counted", coach->name, (unsigned)reps.count);
		printf("%s\n", what);
		check(reps.count >= 4 && reps.count <= 6, what);
	}
}

// Somebody in a lunge: the one foot so far back and the hips down by so much, shares of the coach's; the trunk leaning by `lean` radians, and the
// hips by `share` of the step behind the foot in front.
static void lunge_at(int back, float step, float down, float lean, float share, Vec joint[JOINTS])
{
	Pose pose;
	Skeleton figure;
	move_pose(MOVE_LUNGE, 0.0f, LEFT, &pose);
	pose.hips = vec(0.0f, 0.948f - 0.385f * down, -share * 0.80f * step);
	pose.pitch = lean;
	for (int side = LEFT; side <= RIGHT; side++) {
		const float behind = side == back ? step : 0.0f;
		const float out = side == LEFT ? -1.0f : 1.0f;
		pose.leg[side] = (Limb){ .planted = true, .a = vec(0.10f * out, 0.085f + 0.10f * behind, -0.80f * behind),
			.b = vec((side == back ? 0.05f : 0.10f) * out, -1.1f * behind, 1.0f) };
		pose.foot[side].pitch = 0.95f * behind;
	}
	figure_solve(&pose, &figure);
	follow_joints(&figure, joint);
}

// Up to 1 and back, and a moment's rest at either end.
static float out_and_back(float t)
{
	const float way = fminf((t < 0.5f ? t : 1.0f - t) / 0.38f, 1.0f);
	return 0.5f - 0.5f * cosf(PI * way);
}

// Ten lunges as people do them: they lean forward, with their weight over both feet; and swap legs each time, or after five, or leave the feet where
// they are for five and only go down and up between them. All of it counts, however far they lean up to where they are told of it; but only
// bouncing a little there doesn't, and whoever bobs down there by a hand's breadth, just far enough down, does one and not ten. The joints are three
// times as far off here as elsewhere, as they are of people in wide clothes, but for the bobs: by that one in ten of the bounces may look like a lunge.
static void test_lunges(void)
{
	typedef enum { SWAPS_LEGS, FIVE_AND_FIVE, FEET_STAY, BOUNCES, BOBS, STYLES } Style;
	static const char *const styles[STYLES] = { "the legs swapped each time", "five to either side", "the feet staying apart",
		"bouncing between the feet", "bobbing down there" };
	static const float leans[] = { 0.10f, 0.25f, 0.40f, 0.55f };
	for (uint32_t i = 0; i < STYLES * 4 * 2 * 2; i++) {
		static Reps reps;
		const Style style = (Style)(i / 16);
		const float lean = leans[i / 4 % 4];
		const float share = i & 1 ? 0.50f : 0.34f;
		const float each = i & 2 ? 1.8f : 2.6f;
		const bool stays = style >= FEET_STAY;
		const uint32_t together = style == BOBS ? 10 : 5;
		// Nobody stands as tall with their feet apart.
		const float up = style == BOBS ? 0.36f : stays ? 0.24f : 0.0f;
		const float down = style == BOBS ? 0.56f : style == BOUNCES ? 0.33f : 0.85f;
		swims = style == BOBS ? 1.0f : 3.0f;
		Vec joint[JOINTS];
		begin(&reps, MOVE_LUNGE, i + 1);
		for (float t = -1.5f; t < 10.0f * each + 1.0f; t += PICTURE_SECONDS) {
			const uint32_t number = t < 0.0f ? 0 : (uint32_t)(t / each);
			const bool moving = t >= 0.0f && number < 10;
			const float gone = moving ? t / each - (float)number : 0.0f;
			const float way = out_and_back(gone);
			const float step = !moving ? 0.0f : !stays || number % together == (gone < 0.5f ? 0 : together - 1) ? way : 1.0f;
			const int back = style == SWAPS_LEGS ? (number & 1 ? RIGHT : LEFT) : number < together ? LEFT : RIGHT;
			lunge_at(back, 0.85f * step, up * step + (down - up) * way, 0.05f + (lean - 0.05f) * way, share, joint);
			take(&reps, joint);
		}
		char what[200];
		(void)put(what, sizeof what, "lunges, %s, leaning by %.0f degrees, the hips %.2f back, %.1f s each: %u of 10 counted, \"%s\", unlike %.2f", styles[style],
			(double)(lean * 57.3f), (double)share, (double)each, (unsigned)reps.count, said ? said : "", (double)unlike);
		printf("%s\n", what);
		check(style >= BOUNCES ? reps.count <= 1 : reps.count == 10 && !said, what);
	}
	swims = 1.0f;
}

// The foot behind is often hidden by the leg in front of it, and in every seventh picture here, or in two of nine, it is found beside that. They do
// lunges all the same.
static void test_foot_elsewhere(void)
{
	for (uint32_t i = 0; i < 2; i++) {
		static Reps reps;
		const float each = 2.6f;
		uint32_t picture = 0;
		begin(&reps, MOVE_LUNGE, i + 1);
		for (float t = -1.5f; t < 10.0f * each + 1.0f; t += PICTURE_SECONDS) {
			const uint32_t number = t < 0.0f ? 0 : (uint32_t)(t / each);
			const float way = t >= 0.0f && number < 10 ? out_and_back(t / each - (float)number) : 0.0f;
			const int back = number & 1 ? RIGHT : LEFT;
			Vec joint[JOINTS];
			lunge_at(back, 0.85f * way, 0.85f * way, 0.10f + 0.30f * way, 0.34f, joint);
			picture++;
			if (i ? picture % 9 < 2 : picture % 7 == 0) {
				joint[JOINT_ANKLE + back].z = joint[JOINT_ANKLE + 1 - back].z;
				joint[JOINT_TOE + back].z = joint[JOINT_TOE + 1 - back].z;
			}
			take(&reps, joint);
		}
		char what[160];
		(void)put(what, sizeof what, "lunges whose foot behind is found elsewhere in %s: %u of 10 counted, \"%s\"", i ? "two pictures of nine" : "every seventh picture",
			(unsigned)reps.count, said ? said : "");
		printf("%s\n", what);
		check(reps.count == 10 && !said, what);
	}
}

// What the tracker gets wrong for a moment is no repetition: the left leg taken for the right one, or a player who seems to be
// somewhere else altogether.
static void test_glitches(void)
{
	printf("\ncounted of what was done while the tracker goes wrong now and then\n");
	for (int id = MOVE_NONE + 1; id < MOVES; id++) {
		const MoveId move = (MoveId)id;
		const Move *const coach = move_get(move);
		if (!coach->reps)
			continue;
		enum { ROUNDS = 10, PEOPLE = 16 };
		// Whoever punches twice a second is at one end for no longer than a tenth of one.
		const uint32_t wrong_for = !swaps(move) ? 3 : coach->seconds > 2.0f ? 5 : 2;
		const uint32_t done = ROUNDS * coach->reps;
		uint32_t fewest = UINT32_MAX;
		uint32_t greatest = 0;
		uint32_t good = 0;
		printf("%-14s", move_key(move));
		for (uint32_t person = 0; person < PEOPLE; person++) {
			static Reps reps;
			begin(&reps, move, person);
			uint32_t number = person * 3;
			for (float t = 0.0f; t < (float)ROUNDS + 0.001f; t += PICTURE_SECONDS / coach->seconds) {
				const bool wrong = number++ % 47 < wrong_for;
				Skeleton now;
				Vec joint[JOINTS];
				solve_at(move, wrong ? t + 0.5f : t, LEFT, &now);
				follow_joints(&now, joint);
				take(&reps, joint);
			}
			fewest = reps.count < fewest ? reps.count : fewest;
			greatest = reps.count > greatest ? reps.count : greatest;
			good += reps.count + 1 >= done && reps.count <= done + 1;
			printf(" %u", (unsigned)reps.count);
		}
		printf(" of %u\n", (unsigned)done);
		char what[160];
		(void)put(what, sizeof what, "%s, the tracker going wrong now and then: %u to %u counted of %u, %u of %u about right", coach->name,
			(unsigned)fewest, (unsigned)greatest, (unsigned)done, (unsigned)good, (unsigned)PEOPLE);
		check(fewest + 3 >= done && greatest <= done + 3 && good * 4 >= PEOPLE * 3, what);
	}
}

// Whoever lies flat with the legs stretched out for a second and then curls up half as far as the coach.
static void test_stretched_out(void)
{
	static Reps reps;
	const Move *const coach = move_get(MOVE_CRUNCH);
	reps_start(&reps, MOVE_CRUNCH, LEFT);
	least = 9.0f;
	most = -9.0f;
	unlike = 0.0f;
	const float far = farthest(MOVE_CRUNCH);
	Skeleton rest;
	Skeleton up;
	Vec from[JOINTS];
	Vec to[JOINTS];
	solve_at(MOVE_CRUNCH, 0.0f, LEFT, &rest);
	solve_at(MOVE_CRUNCH, far, LEFT, &up);
	follow_joints(&rest, from);
	follow_joints(&up, to);
	for (float seconds = 0.0f; seconds < 3.0f + 10.0f * coach->seconds; seconds += PICTURE_SECONDS) {
		Vec joint[JOINTS];
		// The knees are drawn up from the second second to the third.
		const float drawn = fminf(fmaxf(seconds - 1.0f, 0.0f), 1.0f);
		const float curled = seconds < 3.0f ? 0.0f : 0.25f - 0.25f * cosf((seconds - 3.0f) / coach->seconds * 2.0f * PI);
		for (uint32_t i = 0; i < JOINTS; i++)
			joint[i] = vec_mix(from[i], to[i], curled);
		for (uint32_t side = LEFT; side <= RIGHT; side++) {
			const Vec hip = joint[JOINT_HIP + side];
			const Vec head = joint[JOINT_HEAD];
			// Away from the head along the floor.
			const Vec away = vec_unit(vec(hip.x - head.x, 0.0f, hip.z - head.z), vec(0.0f, 0.0f, 1.0f));
			const Vec knee = vec(hip.x + 0.40f * away.x, 0.12f, hip.z + 0.40f * away.z);
			const Vec ankle = vec(hip.x + 0.80f * away.x, 0.08f, hip.z + 0.80f * away.z);
			joint[JOINT_KNEE + side] = vec_mix(knee, joint[JOINT_KNEE + side], drawn);
			joint[JOINT_ANKLE + side] = vec_mix(ankle, joint[JOINT_ANKLE + side], drawn);
		}
		take(&reps, joint);
	}
	char what[160];
	(void)put(what, sizeof what, "%s half as far after lying stretched out: %u counted of 10, %.2f to %.2f of the way, unlike %.2f",
		coach->name, (unsigned)reps.count, (double)least, (double)most, (double)unlike);
	printf("%s\n", what);
	check(reps.count >= 9 && reps.count <= 11, what);
}

// Whoever punches with the arms alone, the chest turning with them a little or not at all.
static void test_square_chest(void)
{
	for (uint32_t i = 0; i < 3; i++) {
		static Reps reps;
		const Move *const coach = move_get(MOVE_BOXING);
		const float share = 0.25f * (float)i;
		reps_start(&reps, MOVE_BOXING, LEFT);
		least = 9.0f;
		most = -9.0f;
		unlike = 0.0f;
		for (float t = 0.0f; t < 10.001f; t += PICTURE_SECONDS / coach->seconds) {
			Pose pose;
			Skeleton now;
			Vec joint[JOINTS];
			move_pose(MOVE_BOXING, t, LEFT, &pose);
			pose.twist *= share;
			figure_solve(&pose, &now);
			follow_joints(&now, joint);
			take(&reps, joint);
		}
		char what[160];
		(void)put(what, sizeof what, "%s, the chest turning %.2f as far: %u counted of 20, %.2f to %.2f of the way, unlike %.2f",
			coach->name, (double)share, (unsigned)reps.count, (double)least, (double)most, (double)unlike);
		printf("%s\n", what);
		check(reps.count >= 19 && reps.count <= 21, what);
	}
}

// How far somebody went is told, so that the coach can say so.
static void test_reach(void)
{
	static const MoveId moves[] = { MOVE_SQUAT, MOVE_PUSH_UP, MOVE_SIDE_LEG, MOVE_JACKS };
	for (uint32_t i = 0; i < sizeof moves / sizeof moves[0]; i++) {
		for (uint32_t k = 0; k < 2; k++) {
			const Way way = { "", k ? 1.0f : 0.70f, 1.0f, 0.0f, ARMS_AS_COACH, false };
			float reach = 0.0f;
			(void)play(moves[i], &way, 4, &reach);
			char what[160];
			(void)put(what, sizeof what, "%s, %.2f as far: said to be %.2f", move_get(moves[i])->name, (double)way.depth, (double)reach);
			printf("%s\n", what);
			check(k ? reach > 0.85f && reach < 1.2f : reach > 0.50f && reach < 0.90f, what);
		}
	}
}

int main(void)
{
	print_lists();
	test_ways();
	test_wrong();
	test_short();
	test_holds();
	test_moments();
	test_steps();
	test_beginning();
	test_under_way();
	test_broken();
	test_hidden_legs();
	test_leaning();
	test_bouncing();
	test_held_squats();
	test_long_bounces();
	test_ties_shoe();
	test_sunk_leg();
	test_sits_on_floor();
	test_little_kicks();
	test_little_twists();
	test_idling();
	test_one_side_only();
	test_lunges();
	test_foot_elsewhere();
	test_stretched_out();
	test_square_chest();
	test_glitches();
	test_reach();
	printf("%u passed, %u failed\n", passed, failed);
	return failed != 0;
}
