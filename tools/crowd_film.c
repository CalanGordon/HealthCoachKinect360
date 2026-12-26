// Films of drawn people: somebody in their clothes, before a sensor that stands somewhere, in a room with furniture beside, behind and
// before them, does one thing after another, and src/outline.c finds them in it as it does on the console, with all that it gets wrong.

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "../src/follow.h"
#include "../src/glance.h"
#include "crowd.h"

static const float DEGREE = 3.14159265f / 180.0f;

// Where somebody can sit: the middle of its front edge, and how deep and high it is, metres.
typedef struct {
	bool there;
	float x, z, deep, high;
} Seat;

typedef struct CrowdFilm {
	Dice dice;
	Scene scene;
	uint32_t who;
	float size;
	// Where they are as a rule, metres to the sensor's right and away from it, and how high what they stand on is.
	float x, z, lift;
	Seat seat;
	Skeleton other;
	// How far the sensor's own way up is off, for the whole film.
	Vec leans;
	// For how many pictures nobody is there yet, and for how many more they come in, from which side.
	uint32_t empty, comes;
	float side;
	// What they do, for how many pictures more; where they are in it, and how far they get from one picture to the next. The same for the
	// way they face, and for where they stand.
	CrowdAct act;
	uint32_t goes_on;
	float phase, pace;
	float turned, turns;
	float at_x, at_z;
	uint32_t in_vain;
	Outline outline;
} CrowdFilm;

// Who it is ---------------------------------------------------------------------------------------------------------------

// How tall they are upright, against somebody of 1.75 m.
static float size_of(const Scene *scene)
{
	Pose pose;
	Skeleton standing;
	Skeleton placed;
	pose_stand(&pose);
	figure_solve(&pose, &standing);
	scene_place(scene, &standing, &placed);
	return (placed.skull.y + 0.118f * (1.0f + scene->build.head) * scene->tall) / 1.75f;
}

static void make_person(Dice *dice, uint32_t who, Scene *scene)
{
	scene_usual(scene);
	const bool child = dice_chance(dice, 0.2f);
	const float tall = child ? dice_between(dice, 1.00f, 1.50f) : dice_about(dice, 1.42f, 1.98f);
	scene->tall = tall / 1.75f;
	scene->trunk = dice_about(dice, 0.90f, 1.10f);
	scene->arms = dice_about(dice, 0.90f, 1.10f);
	scene->legs = dice_about(dice, 0.88f, 1.12f) * (1.0f - 0.13f * fmaxf(fminf((1.55f - tall) / 0.55f, 1.0f), 0.0f));
	scene->stout = dice_between(dice, 0.80f, 1.0f) * (dice_chance(dice, 0.35f) ? dice_between(dice, 1.0f, 1.5f) : 1.1f);
	scene_dress(scene, who);
	scene->holds = dice_chance(dice, 0.03f);
	// As tall as was meant, whatever became of the head and the legs.
	scene->tall *= tall / 1.75f / size_of(scene);
}

// Where it is -------------------------------------------------------------------------------------------------------------

static void add_box(Scene *scene, float x, float wide, float low, float high, float z, float deep)
{
	if (scene->boxes < SCENE_BOXES)
		scene->box[scene->boxes++] = (SceneBox){ vec(x - 0.5f * wide, low, z), vec(x + 0.5f * wide, high, z + deep) };
}

// A sofa, an armchair or a chair, behind them or aside.
static void add_seat(Dice *dice, CrowdFilm *film)
{
	Scene *const scene = &film->scene;
	const uint32_t which = dice_one_of(dice, 10);
	const float wide = which < 5 ? dice_between(dice, 1.4f, 2.4f) : which < 7 ? dice_between(dice, 0.75f, 1.0f)
		: dice_between(dice, 0.40f, 0.50f);
	Seat *const seat = &film->seat;
	seat->there = true;
	seat->deep = which < 7 ? dice_between(dice, 0.80f, 1.00f) : dice_between(dice, 0.40f, 0.50f);
	seat->high = which < 7 ? dice_between(dice, 0.36f, 0.48f) : dice_between(dice, 0.42f, 0.48f);
	seat->x = film->x + dice_between(dice, -0.9f, 0.9f);
	const bool behind = fabsf(seat->x - film->x) < 0.5f * wide + 0.35f;
	seat->z = film->z + (behind ? dice_between(dice, 0.22f, 1.1f) : dice_between(dice, -0.4f, 1.0f));
	if (which >= 7) {
		add_box(scene, seat->x, wide, seat->high - 0.04f, seat->high, seat->z, seat->deep);
		add_box(scene, seat->x, wide, seat->high, dice_between(dice, 0.80f, 1.02f), seat->z + seat->deep - 0.04f, 0.04f);
		return;
	}
	const float back = dice_between(dice, 0.15f, 0.25f);
	const float arm = dice_between(dice, 0.12f, 0.22f);
	const float arm_high = seat->high + dice_between(dice, 0.10f, 0.25f);
	add_box(scene, seat->x, wide, 0.0f, seat->high, seat->z, seat->deep);
	add_box(scene, seat->x, wide, 0.0f, dice_between(dice, 0.70f, 1.00f), seat->z + seat->deep - back, back);
	add_box(scene, seat->x - 0.5f * (wide + arm), arm, 0.0f, arm_high, seat->z, seat->deep);
	add_box(scene, seat->x + 0.5f * (wide + arm), arm, 0.0f, arm_high, seat->z, seat->deep);
}

// What else stands about: some of it touches them now and then, which is what the finder stumbles over.
static void furnish(Dice *dice, CrowdFilm *film)
{
	Scene *const scene = &film->scene;
	const float x = film->x;
	const float z = film->z;
	scene->wall = z + dice_between(dice, 0.45f, 3.0f);
	if (dice_chance(dice, 0.55f))
		add_seat(dice, film);
	if (film->seat.there)
		scene->wall = fmaxf(scene->wall, film->seat.z + film->seat.deep + 0.02f);
	const float side = dice_chance(dice, 0.5f) ? 1.0f : -1.0f;
	if (dice_chance(dice, 0.25f))
		add_box(scene, x + side * dice_between(dice, 0.8f, 2.0f), 0.10f, 0.0f, 2.4f, 0.6f, scene->wall);
	for (uint32_t i = 0; i < 2; i++) {
		// Beside them, as far off as they are: a table, a shelf, a lamp.
		if (dice_chance(dice, 0.35f)) {
			const float wide = dice_between(dice, 0.10f, 0.80f);
			const float beside = (i ? -side : side) * (dice_between(dice, 0.28f, 0.95f) + 0.5f * wide);
			add_box(scene, x + beside, wide, 0.0f, dice_between(dice, 0.35f, 1.3f), z + dice_between(dice, -0.45f, 0.35f),
				dice_between(dice, 0.15f, 0.60f));
		}
	}
	// On the floor: a toy, a bag, a weight; and a mat or a rug under them.
	if (dice_chance(dice, 0.30f))
		add_box(scene, x + dice_between(dice, -0.6f, 0.6f), dice_between(dice, 0.08f, 0.45f), 0.0f, dice_between(dice, 0.05f, 0.30f),
			z + dice_between(dice, -0.5f, 0.5f), dice_between(dice, 0.08f, 0.40f));
	if (dice_chance(dice, 0.30f)) {
		film->lift = dice_between(dice, 0.008f, 0.075f);
		const float wide = dice_between(dice, 0.6f, 2.2f);
		add_box(scene, x + dice_between(dice, -0.2f, 0.2f), wide, 0.0f, film->lift, z - 0.5f * dice_between(dice, 0.7f, 1.8f),
			dice_between(dice, 0.7f, 1.8f));
	}
	// Before them: a low table, or a stool. And the edge of what the sensor stands on.
	if (dice_chance(dice, 0.15f) && z > 1.5f)
		add_box(scene, x + dice_between(dice, -0.6f, 0.6f), dice_between(dice, 0.35f, 1.2f), 0.0f, dice_between(dice, 0.25f, 0.50f),
			dice_between(dice, 0.45f, 0.70f) * z, dice_between(dice, 0.30f, 0.50f));
	if (dice_chance(dice, 0.12f))
		add_box(scene, dice_between(dice, -0.4f, 0.4f), dice_between(dice, 0.6f, 2.0f), 0.0f,
			scene->high - dice_between(dice, 0.05f, 0.14f), 0.05f, dice_between(dice, 0.15f, 0.40f));
	for (uint32_t i = 0; i < 2; i++) {
		// Farther back: a shelf, a door, a plant.
		if (dice_chance(dice, 0.45f)) {
			const float from = z + dice_between(dice, 0.35f, 1.5f);
			add_box(scene, x + dice_between(dice, -1.6f, 1.6f), dice_between(dice, 0.25f, 1.2f), 0.0f, dice_between(dice, 0.5f, 2.1f), from,
				dice_between(dice, 0.05f, 0.45f));
		}
	}
	for (uint32_t i = 0; i < scene->boxes; i++)
		scene->box[i].high.z = fmaxf(fminf(scene->box[i].high.z, scene->wall), scene->box[i].low.z + 0.01f);
}

// From the room to the sensor's own directions, by the scene itself.
static Vec to_lens(const Scene *scene, Vec at)
{
	const Vec up = scene_up(scene);
	const Vec ahead = vec(0.0f, -up.z, up.y);
	return vec_along(vec_along(vec(at.x, 0.0f, 0.0f), up, at.y - scene->high), ahead, -at.z);
}

static bool in_picture(const Scene *scene, Vec at, float *column, float *row)
{
	const Vec lens = to_lens(scene, at);
	return depth_seen(lens.x, lens.y, lens.z, column, row) && *column > -0.5f && *row > -0.5f && *column < DEPTH_COLUMNS - 0.5f &&
		*row < DEPTH_ROWS - 0.5f;
}

static uint32_t joints_seen(const Scene *scene, const Vec joint[JOINTS])
{
	uint32_t seen = 0;
	for (uint32_t i = 0; i < JOINTS; i++) {
		float column;
		float row;
		seen += in_picture(scene, joint[i], &column, &row);
	}
	return seen;
}

// Puts the sensor somewhere and them before it, so that enough of them is in its picture when they stand.
static void place_sensor(Dice *dice, CrowdFilm *film)
{
	Scene *const scene = &film->scene;
	// Four in ten are near one that stands low, as in a small room. Half of those look up, so that the feet are out of the picture, and half are
	// level, so that the head is.
	const bool near_and_low = dice_chance(dice, 0.42f);
	const bool level = dice_chance(dice, 0.5f);
	const bool whole = !near_and_low && dice_chance(dice, 0.65f);
	Pose pose;
	Skeleton figure;
	Skeleton placed;
	pose_stand(&pose);
	figure_solve(&pose, &figure);
	for (uint32_t i = 0; i < 60; i++) {
		if (near_and_low) {
			scene->high = dice_between(dice, 0.45f, 0.75f);
			scene->down = (level ? dice_between(dice, -1.0f, 3.5f) : -dice_between(dice, 3.0f, 8.0f)) * DEGREE;
			film->z = level ? dice_between(dice, 1.25f, 2.1f) : dice_between(dice, 1.1f, 2.2f);
		} else {
			scene->high = dice_between(dice, 0.3f, 1.6f);
			film->z = dice_chance(dice, 0.7f) ? dice_between(dice, 1.2f, 3.0f) : dice_between(dice, 1.0f, 4.2f);
			// Aimed at somebody who stands there, more or less.
			const float aim = atan2f(scene->high - dice_between(dice, 0.5f, 1.1f), film->z + 0.6f);
			scene->down = fmaxf(fminf(aim + 5.0f * DEGREE * dice_bell(dice), 25.0f * DEGREE), -12.0f * DEGREE);
		}
		film->x = film->z * dice_about(dice, -0.40f, 0.40f);
		scene->aside = film->x;
		scene->away = film->z;
		scene_place(scene, &figure, &placed);
		Vec joint[JOINTS];
		follow_joints(&placed, joint);
		const uint32_t seen = joints_seen(scene, joint);
		if (seen >= (whole ? JOINTS - 1u : 9u) && (whole || near_and_low || seen < JOINTS || i > 8))
			return;
	}
}

// Somebody else who is there: beside or behind them, and doing next to nothing.
static void add_other(Dice *dice, CrowdFilm *film)
{
	CrowdAct act;
	Skeleton figure;
	do
		crowd_act_any(dice, false, &act);
	while (act.what != DOES_STAND && act.what != DOES_KNEEL);
	crowd_act_at(&act, 0.0f, &figure);
	Scene beside = film->scene;
	beside.build = (SceneBuild){ .head = 0.0f };
	beside.tall = dice_between(dice, 0.6f, 1.1f);
	beside.aside = film->x + (dice_chance(dice, 0.5f) ? 1.0f : -1.0f) * dice_between(dice, 0.5f, 1.3f);
	beside.away = film->z + dice_between(dice, -0.2f, 1.0f);
	beside.turned = dice_between(dice, -3.0f, 3.0f);
	scene_place(&beside, &figure, &film->other);
	film->scene.other = &film->other;
	film->scene.other_tall = beside.tall;
}

static void begin(CrowdFilm *film, uint32_t seed, uint32_t number)
{
	memset(film, 0, sizeof *film);
	film->dice = dice_for(seed, number);
	Dice *const dice = &film->dice;
	film->who = dice_roll(dice);
	make_person(dice, film->who, &film->scene);
	film->size = size_of(&film->scene);
	place_sensor(dice, film);
	furnish(dice, film);
	if (dice_chance(dice, 0.05f))
		add_other(dice, film);
	film->leans = vec(0.012f * dice_bell(dice), 0.0f, 0.012f * dice_bell(dice));
	film->side = dice_chance(dice, 0.5f) ? 1.0f : -1.0f;
	film->at_x = film->x;
	film->at_z = film->z;
}

// What they do ------------------------------------------------------------------------------------------------------------

// Which way they face, radians to their right: about 55 in 100 within 35 degrees of the sensor, and on a mat across it as a rule.
static float any_turn(Dice *dice, bool lies)
{
	const float side = dice_chance(dice, 0.5f) ? 1.0f : -1.0f;
	if (lies && dice_chance(dice, 0.6f))
		return side * dice_between(dice, 45.0f, 135.0f) * DEGREE;
	return dice_chance(dice, 0.52f) ? side * dice_about(dice, -35.0f, 35.0f) * DEGREE : dice_between(dice, -180.0f, 180.0f) * DEGREE;
}

static void begin_act(CrowdFilm *film)
{
	Dice *const dice = &film->dice;
	crowd_act_any(dice, film->seat.there, &film->act);
	film->goes_on = 3 + dice_one_of(dice, 6);
	film->phase = dice_even(dice);
	film->pace = dice_between(dice, 0.04f, 0.17f);
	const bool lies = film->act.what < MOVES && move_get((MoveId)film->act.what)->mat;
	film->turned = any_turn(dice, lies);
	// Now and then they turn on the spot.
	film->turns = dice_chance(dice, 0.15f) ? dice_between(dice, -30.0f, 30.0f) * DEGREE : 1.5f * DEGREE * dice_bell(dice);
	film->at_x = film->x + 0.12f * dice_bell(dice);
	film->at_z = film->z + 0.12f * dice_bell(dice);
	if (film->act.what == DOES_SIT) {
		film->at_x = film->seat.x + 0.1f * dice_bell(dice);
		film->at_z = film->seat.z + dice_between(dice, 0.25f, 0.55f) * film->seat.deep;
		film->turned = 14.0f * DEGREE * dice_bell(dice);
		film->turns = 0.0f;
		film->act.seat = (film->seat.high - 0.03f) / film->scene.tall;
	}
}

// Whoever comes in walks to their place.
static void come_in(CrowdFilm *film, uint32_t whole)
{
	Dice *const dice = &film->dice;
	if (film->comes == whole) {
		do
			crowd_act_any(dice, false, &film->act);
		while (film->act.what != DOES_WALK);
		film->goes_on = whole;
		film->pace = dice_between(dice, 0.10f, 0.20f);
		film->turned = -film->side * dice_between(dice, 60.0f, 95.0f) * DEGREE;
		film->turns = 0.0f;
		film->at_z = film->z;
	}
	film->at_x = film->x + film->side * 0.22f * (float)film->comes;
}

static void lift(Skeleton *placed, float by)
{
	Vec *const singles[] = { &placed->hips_at, &placed->waist, &placed->chest_at, &placed->neck, &placed->skull };
	Vec *const pairs[] = { placed->shoulder, placed->elbow, placed->wrist, placed->hand, placed->hip, placed->knee, placed->ankle,
		placed->heel, placed->toe };
	for (uint32_t i = 0; i < sizeof singles / sizeof *singles; i++)
		singles[i]->y += by;
	for (uint32_t i = 0; i < sizeof pairs / sizeof *pairs; i++) {
		pairs[i][LEFT].y += by;
		pairs[i][RIGHT].y += by;
	}
}

// Has them do the next bit of it, where enough of them is in the picture.
static void go_on(CrowdFilm *film, Skeleton *placed, Vec joint[JOINTS])
{
	Dice *const dice = &film->dice;
	Skeleton figure;
	for (uint32_t i = 0; i < 12; i++) {
		if (!film->goes_on)
			begin_act(film);
		film->goes_on--;
		film->phase += film->pace;
		film->turned += film->turns;
		film->scene.turned = film->turned;
		film->scene.aside = film->at_x + 0.01f * dice_bell(dice);
		film->scene.away = film->at_z + 0.01f * dice_bell(dice);
		crowd_act_at(&film->act, film->phase, &figure);
		scene_place(&film->scene, &figure, placed);
		if (film->act.what != DOES_SIT)
			lift(placed, 0.7f * film->lift);
		follow_joints(placed, joint);
		if (joints_seen(&film->scene, joint) >= 8)
			return;
		film->goes_on = 0;
	}
}

// Where the finder expects their limbs: where they are, not quite, as the tracker has them from the picture before.
static uint32_t limbs_about(Dice *dice, float size, const Vec joint[JOINTS], OutlineLimb limbs[OUTLINE_LIMBS])
{
	static const struct {
		uint8_t from, to;
		float thick;
	} parts[OUTLINE_LIMBS] = { { JOINT_HEAD, JOINT_CHEST, 0.09f }, { JOINT_CHEST, JOINT_WAIST, 0.14f }, { JOINT_WAIST, JOINT_HIPS, 0.14f },
		{ JOINT_SHOULDER, JOINT_SHOULDER + 1, 0.08f }, { JOINT_HIP, JOINT_HIP + 1, 0.11f }, { JOINT_SHOULDER, JOINT_ELBOW, 0.055f },
		{ JOINT_ELBOW, JOINT_HAND, 0.045f }, { JOINT_SHOULDER + 1, JOINT_ELBOW + 1, 0.055f }, { JOINT_ELBOW + 1, JOINT_HAND + 1, 0.045f },
		{ JOINT_HIP, JOINT_KNEE, 0.085f }, { JOINT_KNEE, JOINT_ANKLE, 0.055f }, { JOINT_ANKLE, JOINT_TOE, 0.045f },
		{ JOINT_HIP + 1, JOINT_KNEE + 1, 0.085f }, { JOINT_KNEE + 1, JOINT_ANKLE + 1, 0.055f },
		{ JOINT_ANKLE + 1, JOINT_TOE + 1, 0.045f } };
	if (dice_chance(dice, 0.12f))
		return 0;
	Vec off[JOINTS];
	for (uint32_t i = 0; i < JOINTS; i++)
		off[i] = vec_add(joint[i], vec(0.035f * dice_bell(dice), 0.035f * dice_bell(dice), 0.035f * dice_bell(dice)));
	// One of them may be anywhere.
	if (dice_chance(dice, 0.15f)) {
		const uint32_t which = dice_one_of(dice, JOINTS);
		off[which] = vec_add(off[which], vec(0.15f * dice_bell(dice), 0.15f * dice_bell(dice), 0.15f * dice_bell(dice)));
	}
	for (uint32_t i = 0; i < OUTLINE_LIMBS; i++)
		limbs[i] = (OutlineLimb){ off[parts[i].from], off[parts[i].to], parts[i].thick * size };
	return OUTLINE_LIMBS;
}

// Where the joints are for whoever goes by what the outline takes for up and for the floor.
static void joints_by(const Outline *outline, const Scene *scene, const Vec joint[JOINTS], Vec by[JOINTS])
{
	for (uint32_t i = 0; i < JOINTS; i++) {
		const Vec lens = to_lens(scene, joint[i]);
		by[i] = vec(vec_dot(lens, outline->right), vec_dot(lens, outline->up) + outline->high, -vec_dot(lens, outline->away));
	}
}

// What the finder makes of it --------------------------------------------------------------------------------------------

// Without a film: takes for the player's what is, but for what the finder gets wrong as a rule.
static void take_nearly(CrowdFilm *film, const Vec joint[JOINTS], CrowdLook *look)
{
	Dice *const dice = &film->dice;
	Outline *const outline = &film->outline;
	const Vec up = vec_add(scene_up(&film->scene), film->leans);
	// The lens some centimetres higher or lower than thought; and for one in three nobody knows where the floor is, which is rare in films.
	const bool floor = !dice_chance(dice, 0.33f);
	const float high = film->scene.high + (floor ? 0.012f * dice_bell(dice) : dice_between(dice, -0.3f, 0.3f));
	memcpy(look->taken, look->player, sizeof look->taken);
	outline_given(outline, look->mm, up, high, floor ? FLOOR_SEEN : FLOOR_SUPPOSED, look->taken);
	// What lies that low is the floor's.
	const float low = floor ? dice_between(dice, 0.045f, 0.075f) : -9.0f;
	// A hand, a foot or more is gone, by what is before it or by how it was expected elsewhere.
	const bool lacks = dice_chance(dice, 0.22f);
	const uint32_t which = JOINT_SHOULDER + 2 + dice_one_of(dice, JOINTS - JOINT_SHOULDER - 2);
	const float r = dice_between(dice, 0.06f, 0.32f);
	Vec by[JOINTS];
	joints_by(outline, &film->scene, joint, by);
	for (uint32_t place = 0; place < OUTLINE_PLACES; place++) {
		const Vec at = vec(outline->x[place], outline->y[place], outline->z[place]);
		if (at.y < low || (lacks && vec_length(vec_sub(at, by[which])) < r))
			look->taken[place] = false;
	}
	// Something that stands where they touch it is theirs, as far as it goes on at like distances: a strip beside them, as a rule from
	// there down.
	if (dice_chance(dice, 0.65f)) {
		static uint16_t queue[OUTLINE_PLACES];
		const float wide = dice_between(dice, 0.05f, 0.30f);
		const float above = dice_between(dice, 0.0f, 0.30f);
		const float below = dice_between(dice, 0.15f, 1.5f);
		uint32_t count = 0;
		for (uint32_t tries = 0; tries < 3000 && !count; tries++) {
			const uint32_t place = dice_one_of(dice, OUTLINE_PLACES - 2 * DEPTH_COLUMNS - 2) + DEPTH_COLUMNS + 1;
			const bool beside = look->taken[place - 1] || look->taken[place + 1] || look->taken[place + DEPTH_COLUMNS];
			if (beside && look->mm[place] && !look->taken[place] && outline->y[place] > low &&
				fabsf(outline->z[place] - outline->middle.z) < 0.35f)
				queue[count++] = (uint16_t)place;
		}
		for (uint32_t i = 0; i < count; i++) {
			static const int32_t steps[4] = { 1, -1, DEPTH_COLUMNS, -DEPTH_COLUMNS };
			const uint32_t place = queue[i];
			const float left = outline->x[queue[0]] - wide;
			const float top = outline->y[queue[0]] + above;
			const float foot = fmaxf(fmaxf(low, 0.02f), outline->y[queue[0]] - below);
			for (uint32_t k = 0; k < 4; k++) {
				const uint32_t next = (uint32_t)((int32_t)place + steps[k]);
				if (next >= OUTLINE_PLACES || look->taken[next] || !look->mm[next] || outline->y[next] < foot || outline->y[next] > top ||
					outline->x[next] < left || outline->x[next] > left + 2.0f * wide ||
					abs((int)look->mm[next] - (int)look->mm[place]) > 40)
					continue;
				look->taken[next] = true;
				queue[count++] = (uint16_t)next;
			}
		}
	}
	outline_given(outline, look->mm, up, high, floor ? FLOOR_SEEN : FLOOR_SUPPOSED, look->taken);
	for (uint32_t place = 0; place < OUTLINE_PLACES; place++)
		look->taken[place] = outline->player[place];
}

// Whether what the finder took is the player above all, whatever else it is; adds up what it got wrong.
static bool found_them(CrowdFound *found, const Outline *outline, const CrowdLook *look)
{
	uint32_t all = 0;
	uint32_t taken = 0;
	uint32_t both = 0;
	for (uint32_t place = 0; place < OUTLINE_PLACES; place++) {
		const bool theirs = look->player[place] && outline->y[place] > 0.06f;
		all += theirs;
		taken += look->taken[place];
		both += look->taken[place] && look->player[place];
	}
	if (taken < 60 || both * 100 < all * 45 || both * 100 < taken * 55) {
		found->elsewhere++;
		return false;
	}
	const double missed = all > both ? (double)(all - both) / all : 0.0;
	const double wrong = (double)(taken - both) / taken;
	found->good++;
	found->missed += missed;
	found->wrong += wrong;
	found->much_missed += missed > 0.1;
	found->much_wrong += wrong > 0.1;
	return true;
}

static bool make_sample(CrowdFilm *film, const Vec joint[JOINTS], CrowdLook *look)
{
	static GlanceView view;
	if (!glance_look(&film->outline, &view))
		return false;
	Vec by[JOINTS];
	for (uint32_t i = 0; i < JOINTS; i++) {
		if (!in_picture(&film->scene, joint[i], &look->column[i], &look->row[i]))
			look->column[i] = look->row[i] = -1.0f;
	}
	joints_by(&film->outline, &film->scene, joint, by);
	Sample *const sample = &look->sample;
	memset(sample, 0, sizeof *sample);
	sample_look(&view, sample);
	sample_tell(&view, by, NULL, sample);
	sample->size = film->size;
	sample->source = SAMPLE_DRAWN;
	sample->who = film->who;
	sample->what = film->act.what;
	look->scene = film->scene;
	return true;
}

// The next picture of a film; true if it makes a sample.
static bool next_picture(Crowd *crowd, CrowdLook *look)
{
	enum { COMES = 7 };
	CrowdFilm *const film = crowd->film;
	Dice *const dice = &film->dice;
	Skeleton placed;
	Vec joint[JOINTS];
	film->scene.seed = dice_roll(dice);
	film->scene.nobody = film->empty > 0;
	if (film->empty) {
		film->empty--;
		scene_see(&film->scene, &placed, look->mm, look->player);
		(void)outline_take(&film->outline, look->mm, vec_add(scene_up(&film->scene), film->leans));
		return false;
	}
	if (film->comes)
		come_in(film, COMES);
	film->comes -= film->comes > 0;
	go_on(film, &placed, joint);
	scene_see(&film->scene, &placed, look->mm, look->player);
	Vec by[JOINTS];
	OutlineLimb limbs[OUTLINE_LIMBS];
	joints_by(&film->outline, &film->scene, joint, by);
	outline_expect(&film->outline, limbs, limbs_about(dice, film->size, by, limbs));
	const Vec trembles = vec(0.001f * dice_bell(dice), 0.0f, 0.001f * dice_bell(dice));
	crowd->films.pictures++;
	if (!outline_take(&film->outline, look->mm, vec_add(vec_add(scene_up(&film->scene), film->leans), trembles)) || !film->outline.count) {
		crowd->films.lost++;
		// Whoever isn't found for so long won't be.
		if (++film->in_vain > 20)
			crowd->left = 0;
		return false;
	}
	for (uint32_t place = 0; place < OUTLINE_PLACES; place++)
		look->taken[place] = film->outline.player[place];
	if (!found_them(&crowd->films, &film->outline, look)) {
		film->in_vain++;
		return false;
	}
	film->in_vain = 0;
	return make_sample(film, joint, look);
}

// Somebody of whom there is but one picture.
static bool only_picture(Crowd *crowd, CrowdLook *look)
{
	CrowdFilm *const film = crowd->film;
	Skeleton placed;
	Vec joint[JOINTS];
	film->scene.seed = dice_roll(&film->dice);
	go_on(film, &placed, joint);
	scene_see(&film->scene, &placed, look->mm, look->player);
	take_nearly(film, joint, look);
	crowd->singles.pictures++;
	return found_them(&crowd->singles, &film->outline, look) && make_sample(film, joint, look);
}

bool crowd_start(Crowd *crowd, uint32_t seed)
{
	*crowd = (Crowd){ .seed = seed, .film = calloc(1, sizeof *crowd->film) };
	return crowd->film != NULL;
}

void crowd_next(Crowd *crowd, CrowdLook *look)
{
	enum { PICTURES = 56 };
	for (;;) {
		if (crowd->left) {
			crowd->left--;
			if (next_picture(crowd, look))
				return;
			continue;
		}
		begin(crowd->film, crowd->seed, crowd->number++);
		CrowdFilm *const film = crowd->film;
		// A quarter of all samples are of the one picture.
		if (dice_chance(&film->dice, 0.93f)) {
			if (only_picture(crowd, look))
				return;
			continue;
		}
		// In most films the room is there first; in the others they stand in it from the first picture on.
		if (dice_chance(&film->dice, 0.65f)) {
			film->empty = 8 + dice_one_of(&film->dice, 20);
			film->comes = dice_chance(&film->dice, 0.7f) ? 7 : 0;
		}
		outline_start(&film->outline);
		crowd->left = PICTURES + film->empty;
	}
}
