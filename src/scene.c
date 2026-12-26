#include "scene.h"

#include <math.h>
#include <string.h>

enum {
	PLACES = DEPTH_ROWS * DEPTH_COLUMNS,
	CONES_MAX = 96,
	JOINTS = 23,
};

// What is seen of somebody, by its colour.
typedef enum { SKIN, HAIRS, SHIRT, TROUSERS, SHOES, WEARS } Wear;

// From BODY on it is the player: of whoever is dressed in their own way, WORN and one of the above, or HANGS and one of those for what
// hangs in folds.
typedef enum { NOTHING, ROOM, OTHER, BODY, HAIR, DARK, WORN, HANGS = WORN + WEARS, THINGS = HANGS + WEARS } Thing;

typedef struct {
	Vec at;
	float r;
} Ball;

// What a ball leaves behind that is rolled from one place to another while its size changes. If it is an egg, `round` makes it one: the
// ways that the three axes of the room, or of the lens, go once the egg is stretched into a ball.
typedef struct {
	Ball from, to;
	Thing thing;
	Wear wear;
	bool egg;
	Vec round[3];
} Cone;

typedef struct {
	Cone cones[CONES_MAX];
	uint32_t count;
	// What the next ones wear.
	Wear wear;
} Shape;

// What one eye sees: how far along the lens's own axis each place is, metres, 0 for nothing; what is there; and how
// squarely it is looked at, 1 for straight on.
typedef struct {
	float far[PLACES];
	float square[PLACES];
	uint8_t thing[PLACES];
} Sight;

// The sensor's light stands so far from its lens, along x, which runs to the sensor's left.
static const float LIGHT = -0.075f;

void scene_usual(Scene *scene)
{
	*scene = (Scene){ .high = 0.9f, .down = 0.06f, .away = 2.6f, .tall = 1.0f, .trunk = 1.0f, .arms = 1.0f, .legs = 1.0f,
		.stout = 1.0f, .wall = 3.8f, .troubles = true, .seed = 1 };
}

static uint32_t roll(uint32_t *seed)
{
	uint32_t next = *seed ? *seed : 0x9E3779B9;
	next ^= next << 13;
	next ^= next >> 17;
	next ^= next << 5;
	*seed = next;
	return next;
}

// 0 to 1, all as likely.
static float even(uint32_t *seed)
{
	return (float)(roll(seed) >> 8) / 16777216.0f;
}

// About 0, by 1 as a rule.
static float bell(uint32_t *seed)
{
	const float sum = even(seed) + even(seed) + even(seed) + even(seed);
	return (sum - 2.0f) * 1.7320508f;
}

static void every_joint(Skeleton *skeleton, Vec *joints[JOINTS])
{
	Vec *const singles[] = { &skeleton->hips_at, &skeleton->waist, &skeleton->chest_at, &skeleton->neck, &skeleton->skull };
	Vec *const pairs[] = { skeleton->shoulder, skeleton->elbow, skeleton->wrist, skeleton->hand, skeleton->hip,
		skeleton->knee, skeleton->ankle, skeleton->heel, skeleton->toe };
	uint32_t count = 0;
	for (uint32_t i = 0; i < sizeof singles / sizeof singles[0]; i++)
		joints[count++] = singles[i];
	for (uint32_t i = 0; i < sizeof pairs / sizeof pairs[0]; i++) {
		joints[count++] = &pairs[i][LEFT];
		joints[count++] = &pairs[i][RIGHT];
	}
}

// Where a joint is once the one it hangs from has moved and the bone between them is `by` times as long.
static Vec hung(Vec parent_now, Vec parent, Vec joint, float by)
{
	return vec_along(parent_now, vec_sub(joint, parent), by);
}

static Vec turned(Vec way, float by)
{
	return vec(way.x * cosf(by) + way.z * sinf(by), way.y, way.z * cosf(by) - way.x * sinf(by));
}

static void turn_basis(Basis *basis, float by)
{
	basis->right = turned(basis->right, by);
	basis->up = turned(basis->up, by);
	basis->forward = turned(basis->forward, by);
}

void scene_place(const Scene *scene, const Skeleton *figure, Skeleton *placed)
{
	*placed = *figure;
	placed->waist = hung(placed->hips_at, figure->hips_at, figure->waist, scene->trunk);
	placed->chest_at = hung(placed->waist, figure->waist, figure->chest_at, scene->trunk);
	placed->neck = hung(placed->chest_at, figure->chest_at, figure->neck, 1.0f);
	placed->skull = hung(placed->neck, figure->neck, figure->skull, 1.0f + scene->build.head);
	for (int side = LEFT; side <= RIGHT; side++) {
		placed->shoulder[side] = hung(placed->chest_at, figure->chest_at, figure->shoulder[side], 1.0f + scene->build.shoulders);
		placed->elbow[side] = hung(placed->shoulder[side], figure->shoulder[side], figure->elbow[side], scene->arms);
		placed->wrist[side] = hung(placed->elbow[side], figure->elbow[side], figure->wrist[side], scene->arms);
		placed->hand[side] = hung(placed->wrist[side], figure->wrist[side], figure->hand[side], 1.0f);
		placed->hip[side] = hung(placed->hips_at, figure->hips_at, figure->hip[side], 1.0f + scene->build.hips);
		placed->knee[side] = hung(placed->hip[side], figure->hip[side], figure->knee[side], scene->legs);
		placed->ankle[side] = hung(placed->knee[side], figure->knee[side], figure->ankle[side], scene->legs);
		placed->heel[side] = hung(placed->ankle[side], figure->ankle[side], figure->heel[side], 1.0f);
		placed->toe[side] = hung(placed->ankle[side], figure->ankle[side], figure->toe[side], 1.0f);
	}
	// As far above the floor as before, whatever has become longer.
	const float up = figure_lowest(figure) - figure_lowest(placed);
	Vec *joints[JOINTS];
	every_joint(placed, joints);
	for (uint32_t i = 0; i < JOINTS; i++) {
		Vec at = *joints[i];
		at.y += up;
		at = vec_scale(turned(at, scene->turned), scene->tall);
		*joints[i] = vec(at.x + scene->aside, at.y, at.z - scene->away);
	}
	turn_basis(&placed->hips, scene->turned);
	turn_basis(&placed->chest, scene->turned);
	turn_basis(&placed->head, scene->turned);
}

static void join(Shape *shape, Ball from, Ball to, Thing thing)
{
	if (shape->count < CONES_MAX)
		shape->cones[shape->count++] = (Cone){ .from = from, .to = to, .thing = thing, .wear = shape->wear };
}

// Each ball with every other, which fills what lies between them well enough.
static void join_all(Shape *shape, const Ball *balls, uint32_t count, Thing thing)
{
	for (uint32_t i = 0; i < count; i++) {
		for (uint32_t j = i + 1; j < count; j++)
			join(shape, balls[i], balls[j], thing);
	}
}

// The balls of figure.c, `thick` times as big, and fingers.
static void shape_arm(Shape *shape, const Skeleton *skeleton, float thick, int side, Thing arm)
{
	const Vec shoulder = skeleton->shoulder[side];
	const Vec elbow = skeleton->elbow[side];
	const Vec wrist = skeleton->wrist[side];
	const Vec hand = skeleton->hand[side];
	shape->wear = SHIRT;
	join(shape, (Ball){ shoulder, 0.060f * thick }, (Ball){ elbow, 0.042f * thick }, arm);
	shape->wear = SKIN;
	const Ball below = { vec_mix(elbow, wrist, 0.30f), 0.041f * thick };
	join(shape, (Ball){ elbow, 0.041f * thick }, below, arm);
	join(shape, below, (Ball){ wrist, 0.028f * thick }, arm);
	join(shape, (Ball){ vec_mix(wrist, hand, 0.35f), 0.030f * thick }, (Ball){ hand, 0.036f * thick }, arm);
	join(shape, (Ball){ hand, 0.030f * thick }, (Ball){ vec_mix(wrist, hand, 1.8f), 0.016f * thick }, arm);
}

static void shape_leg(Shape *shape, const Skeleton *skeleton, float thick, int side, Thing thigh, Thing leg)
{
	const Vec hip = skeleton->hip[side];
	const Vec knee = skeleton->knee[side];
	const Vec ankle = skeleton->ankle[side];
	const Vec shin = vec_unit(vec_sub(ankle, knee), vec(0.0f, -1.0f, 0.0f));
	const Vec bulge = vec_along(vec_sub(knee, vec_mix(hip, ankle, 0.5f)), skeleton->hips.forward, 0.05f);
	const Vec front = vec_square(bulge, shin, skeleton->hips.forward);
	const Ball calf = { vec_along(vec_mix(knee, ankle, 0.30f), front, -0.018f), 0.054f * thick };
	shape->wear = TROUSERS;
	join(shape, (Ball){ hip, 0.088f * thick }, (Ball){ knee, 0.056f * thick }, thigh);
	join(shape, (Ball){ knee, 0.054f * thick }, calf, leg);
	join(shape, calf, (Ball){ ankle, 0.036f * thick }, leg);
	const Ball foot[] = { { skeleton->heel[side], 0.040f * thick }, { skeleton->toe[side], 0.030f * thick },
		{ ankle, 0.038f * thick } };
	shape->wear = SHOES;
	join_all(shape, foot, 3, leg);
}

// The mannequin's body, or somebody else's.
static void shape_body(const Scene *scene, const Skeleton *skeleton, bool other, Shape *shape)
{
	const Thing skin = other ? OTHER : BODY;
	const Thing thigh = scene->dark_legs && !other ? DARK : skin;
	const Thing leg = scene->dark_shins && !other ? DARK : thigh;
	const float size = other && scene->other_tall > 0.0f ? scene->other_tall : scene->tall;
	const float thick = size * scene->stout;
	const Basis *const chest = &skeleton->chest;
	const Basis *const head = &skeleton->head;
	for (int side = LEFT; side <= RIGHT; side++) {
		shape_arm(shape, skeleton, thick, side, skin);
		shape_leg(shape, skeleton, thick, side, thigh, leg);
	}
	if (scene->holds && !other) {
		const Vec one = skeleton->hand[LEFT];
		const Vec far = skeleton->hand[RIGHT];
		join(shape, (Ball){ vec_mix(one, far, 0.25f), 0.042f }, (Ball){ vec_mix(one, far, 0.75f), 0.042f }, BODY);
	}
	const Ball belly[] = { { skeleton->hip[LEFT], 0.090f * thick }, { skeleton->hip[RIGHT], 0.090f * thick },
		{ vec_along(skeleton->waist, skeleton->hips.up, -0.06f * size), 0.115f * thick } };
	shape->wear = TROUSERS;
	join_all(shape, belly, 3, skin);
	const Vec ribs = vec_along(skeleton->chest_at, chest->up, -0.115f * size);
	const Ball breast[] = { { vec_along(skeleton->chest_at, chest->right, -0.130f * size), 0.078f * thick },
		{ vec_along(skeleton->chest_at, chest->right, 0.130f * size), 0.078f * thick },
		{ vec_along(ribs, chest->right, -0.055f * size), 0.100f * thick },
		{ vec_along(ribs, chest->right, 0.055f * size), 0.100f * thick }, { skeleton->waist, 0.110f * thick } };
	shape->wear = SHIRT;
	join_all(shape, breast, 5, skin);
	shape->wear = SKIN;
	join(shape, (Ball){ vec_along(skeleton->chest_at, chest->up, 0.02f * size), 0.054f * size },
		(Ball){ vec_along(skeleton->neck, head->up, 0.085f * size), 0.048f * size }, skin);
	const Vec skull = skeleton->skull;
	const Ball brow = { vec_along(vec_along(skull, head->up, 0.004f * size), head->forward, 0.018f * size), 0.086f * size };
	const Ball chin = { vec_along(vec_along(skull, head->up, -0.062f * size), head->forward, 0.030f * size), 0.058f * size };
	const Ball crown = { vec_along(vec_along(skull, head->up, 0.022f * size), head->forward, -0.016f * size), 0.098f * size };
	const Ball nape = { vec_along(vec_along(skull, head->up, -0.020f * size), head->forward, -0.034f * size), 0.080f * size };
	join(shape, brow, chin, skin);
	shape->wear = HAIRS;
	join(shape, crown, nape, other ? OTHER : HAIR);
}

// Somebody built and dressed in their own way ----------------------------------------------------------------------------

enum {
	// A piece of cloth is a tube of so many threads, held together by rings.
	THREADS = 16,
	RINGS_MAX = 18,
	CLOTHS_MAX = 6,
	SOLIDS_MAX = 32,
	PRESSES = 6,
	// It falls for so many sixtieths of a second from where it is laid around them; in the first of them it only gets out of where it can't
	// be, or that would fling it away.
	FALLS = 22,
	SETTLES = 4,
};

// How far something falls in the first of those, metres; how much of its speed is left after each; and how far it gets in one at most, or
// it would be through an arm before anything held it.
static const float FALL = 0.0027f;
static const float KEEPS = 0.93f;
static const float MOVES_MOST = 0.020f;
static const float RING_APART = 0.075f;
static const float TAU = 6.28318531f;
static const Vec DOWN = { 0.0f, -1.0f, 0.0f };

typedef struct {
	_Alignas(16) float x[THREADS], y[THREADS], z[THREADS];
} Ring;

typedef struct {
	Ring at[RINGS_MAX], was[RINGS_MAX];
	uint32_t rings;
	// The most that a thread has from a ring to the next one, and that each ring has from thread to thread, metres.
	float down[RINGS_MAX], round[RINGS_MAX];
	// Of what hangs on a limb: the place on it that each ring was laid around, and how far the ring's middle gets from there; the others
	// may hang anywhere, and have a 0. Also which way each thread was laid from there, and how far off on that side it stays at least.
	Vec around[RINGS_MAX];
	float strays[RINGS_MAX];
	Ring out[RINGS_MAX];
	float least[RINGS_MAX];
	// Whether it stands open, between the last thread and the first.
	bool open;
	Thing thing;
} Cloth;

typedef struct {
	Cloth cloths[CLOTHS_MAX];
	uint32_t count;
} Wardrobe;

// What cloth can't go through: a cone, its numbers made ready. All of it is within `reach` of `middle`.
typedef struct {
	Vec from, along;
	// One over the square of its length; how thick it is where it begins, and by how much more at its end.
	float over, r, more;
	Vec round[3];
	Vec middle;
	float reach;
} Solid;

// A piece of an arm: it presses cloth that way, to the trunk, rather than gets into it.
typedef struct {
	Vec from, along, in;
	float over, r;
} Press;

// An oval about a body or a limb, the way it faces first, and half as wide and as deep as it is.
typedef struct {
	Vec middle, right, ahead;
	float wide, deep;
} Oval;

// Half as wide and half as deep as somebody is about the chest, the waist and the hips, metres.
typedef struct {
	float size, thick;
	float chest_wide, chest_deep, waist_wide, waist_deep, hips_wide, hips_deep;
	// How far their middles lie behind the joints there.
	float chest_back, waist_back, hips_back;
} Girth;

// Which of a shape's cones are the trunk's, an arm's and a leg's: from the first to before the last.
typedef struct {
	uint32_t trunk[2], arm[2][2], leg[2][2];
} Parts;

// By three ways.
static Vec rounded(const Vec *round, Vec at)
{
	return vec_along(vec_along(vec_scale(round[0], at.x), round[1], at.y), round[2], at.z);
}

// A ball that is `up` times as low and `ahead` times as flat as it is wide, rolled from one place to another.
static void join_egg(Shape *shape, Ball from, Ball to, const Basis *ways, float up, float ahead, Thing thing)
{
	if (shape->count >= CONES_MAX)
		return;
	Cone *const cone = &shape->cones[shape->count++];
	*cone = (Cone){ .from = from, .to = to, .thing = thing, .wear = shape->wear, .egg = true };
	const Vec axis[3] = { ways->right, ways->up, ways->forward };
	const float by[3] = { 1.0f, up, ahead };
	for (uint32_t i = 0; i < 3; i++) {
		cone->round[0] = vec_along(cone->round[0], axis[i], by[i] * axis[i].x);
		cone->round[1] = vec_along(cone->round[1], axis[i], by[i] * axis[i].y);
		cone->round[2] = vec_along(cone->round[2], axis[i], by[i] * axis[i].z);
	}
}

static Girth girth_of(const Scene *scene)
{
	const SceneBuild *const build = &scene->build;
	const float size = scene->tall;
	const float thick = size * scene->stout;
	return (Girth){ .size = size, .thick = thick,
		.chest_wide = 0.158f * thick * (1.0f + 0.6f * build->shoulders), .chest_deep = 0.107f * thick,
		.waist_wide = 0.138f * thick + 0.25f * build->belly * size, .waist_deep = 0.102f * thick + 0.15f * build->belly * size,
		.hips_wide = 0.172f * thick * (1.0f + build->hips), .hips_deep = 0.108f * thick,
		.chest_back = build->back * size, .waist_back = 0.25f * build->back * size, .hips_back = 0.015f * thick };
}

// Hair that hangs from a place on the head straight down, but not through them.
static void hang_hair(Shape *shape, const Skeleton *skeleton, float size, float back, Vec from, float r, float reaches, float end_r)
{
	const Basis *const chest = &skeleton->chest;
	Vec end = vec_along(from, DOWN, reaches);
	// Before or behind the chest, whichever is nearer.
	const Vec off = vec_sub(end, vec_along(skeleton->chest_at, chest->forward, -back));
	const float ahead = vec_dot(off, chest->forward);
	const float least = (0.125f * size) * (ahead < 0.0f ? -1.0f : 1.0f);
	if (fabsf(ahead) < fabsf(least) && vec_dot(off, chest->up) < 0.10f * size)
		end = vec_along(end, chest->forward, least - ahead);
	join_egg(shape, (Ball){ from, r }, (Ball){ end, end_r }, &skeleton->head, 1.0f, 1.6f, HAIR);
}

static void shape_head(const Scene *scene, const Skeleton *skeleton, Shape *shape)
{
	const SceneClothes *const wears = &scene->wears;
	const Basis *const head = &skeleton->head;
	const float size = scene->tall;
	const float large = size * (1.0f + scene->build.head);
	const float hangs = wears->hair_long * size;
	const float behind = scene->build.back * size;
	const float full = wears->hair_thick * size;
	const Vec skull = skeleton->skull;
	shape->wear = SKIN;
	join(shape, (Ball){ vec_along(vec_along(skeleton->chest_at, skeleton->chest.up, 0.02f * size), skeleton->chest.forward, -0.5f * behind),
		0.066f * size }, (Ball){ vec_along(skull, head->up, -0.075f * large), 0.057f * size }, BODY);
	const Ball brow = { vec_along(vec_along(skull, head->up, 0.004f * large), head->forward, 0.018f * large), 0.086f * large };
	const Ball chin = { vec_along(vec_along(skull, head->up, -0.062f * large), head->forward, 0.030f * large), 0.061f * large };
	const Ball crown = { vec_along(vec_along(skull, head->up, 0.030f * large + 0.3f * full), head->forward, -0.016f * large - 0.3f * full),
		0.096f * large + 0.8f * full };
	const Ball nape = { vec_along(vec_along(skull, head->up, -0.020f * large), head->forward, -0.034f * large - 0.3f * full),
		0.078f * large + 0.8f * full };
	join(shape, brow, chin, BODY);
	const Vec back = vec_along(vec_along(skull, head->forward, -0.055f * large), head->up, -0.02f * large);
	switch (wears->hair) {
	case HAIR_NONE:
		join(shape, (Ball){ crown.at, 0.090f * large }, (Ball){ nape.at, 0.074f * large }, BODY);
		return;
	case HAIR_CAP: {
		const Vec above = vec_along(vec_along(skull, head->up, 0.050f * large), head->forward, 0.115f * large);
		shape->wear = SHIRT;
		join(shape, (Ball){ crown.at, 0.103f * large }, (Ball){ vec_along(crown.at, head->forward, 0.015f), 0.100f * large }, BODY);
		join_egg(shape, (Ball){ above, 0.075f * large }, (Ball){ above, 0.075f * large }, head, 6.0f, 1.0f, BODY);
		shape->wear = HAIRS;
		join(shape, nape, nape, HAIR);
		return;
	}
	case HAIR_HOOD:
		shape->wear = SHIRT;
		join(shape, (Ball){ vec_along(skull, head->forward, -0.030f * large), 0.120f * large },
			(Ball){ vec_along(skeleton->neck, skeleton->chest.forward, -0.03f * size), 0.105f * size }, BODY);
		return;
	default:
		break;
	}
	shape->wear = HAIRS;
	join(shape, crown, nape, HAIR);
	if (wears->hair == HAIR_DOWN_BACK) {
		hang_hair(shape, skeleton, size, behind, back, 0.090f * large, hangs, 0.065f * size);
	} else if (wears->hair == HAIR_OVER_SHOULDERS) {
		for (float side = -1.0f; side <= 1.0f; side += 2.0f) {
			const Vec from = vec_along(vec_along(skull, head->right, 0.060f * side * large), head->forward, 0.005f);
			hang_hair(shape, skeleton, size, behind, from, 0.050f * large, hangs, 0.040f * size);
		}
	} else if (wears->hair == HAIR_TAIL) {
		const Vec tied = vec_along(vec_along(skull, head->forward, -0.115f * large), head->up, 0.030f * large);
		hang_hair(shape, skeleton, size, behind, tied, 0.030f * size, hangs, 0.022f * size);
	} else if (wears->hair == HAIR_BUN) {
		const Vec tied = vec_along(vec_along(skull, head->forward, -0.085f * large), head->up, 0.085f * large);
		join(shape, (Ball){ tied, 0.045f * large }, (Ball){ tied, 0.045f * large }, HAIR);
	}
}

static void shape_held(const Scene *scene, const Skeleton *skeleton, Shape *shape)
{
	const int hand = scene->wears.hand == LEFT ? LEFT : RIGHT;
	const Vec at = skeleton->hand[hand];
	const Vec along = vec_unit(vec_sub(at, skeleton->elbow[hand]), DOWN);
	// Square to the forearm, as what is gripped is.
	const Vec across = vec_square(skeleton->chest.forward, along, skeleton->chest.right);
	shape->wear = SKIN;
	if (scene->holds) {
		const Vec far = skeleton->hand[1 - hand];
		join(shape, (Ball){ vec_mix(at, far, 0.25f), 0.042f }, (Ball){ vec_mix(at, far, 0.75f), 0.042f }, BODY);
	}
	switch (scene->wears.held) {
	case HELD_PHONE: {
		const Basis ways = { across, along, vec_cross(across, along) };
		const Vec middle = vec_along(at, along, 0.05f);
		join_egg(shape, (Ball){ vec_along(middle, across, -0.03f), 0.042f }, (Ball){ vec_along(middle, across, 0.04f), 0.042f }, &ways,
			1.0f, 4.0f, BODY);
		break;
	}
	case HELD_BOTTLE:
		join(shape, (Ball){ vec_along(at, across, -0.05f), 0.035f }, (Ball){ vec_along(at, across, 0.13f), 0.030f }, BODY);
		break;
	case HELD_TOWEL: {
		const Vec right = vec_square(skeleton->chest.right, DOWN, skeleton->hips.right);
		const Basis ways = { right, vec(0.0f, 1.0f, 0.0f), vec_cross(right, vec(0.0f, 1.0f, 0.0f)) };
		shape->wear = SHIRT;
		join_egg(shape, (Ball){ at, 0.045f }, (Ball){ vec_along(at, DOWN, 0.36f), 0.095f }, &ways, 1.0f, 3.5f, BODY);
		break;
	}
	case HELD_WEIGHTS:
		for (int side = LEFT; side <= RIGHT; side++) {
			const Vec held = skeleton->hand[side];
			const Vec grip = vec_square(skeleton->chest.forward, vec_unit(vec_sub(held, skeleton->elbow[side]), DOWN), across);
			for (float end = -1.0f; end <= 1.0f; end += 2.0f)
				join(shape, (Ball){ held, 0.018f }, (Ball){ vec_along(held, grip, 0.085f * end), 0.042f }, BODY);
		}
		break;
	default:
		break;
	}
}

// The seat's two halves, and the bust's; and from the neck to the shoulders.
static void shape_rounds(const Scene *scene, const Skeleton *skeleton, const Girth *girth, float top, float below, Thing thigh,
	Shape *shape)
{
	const SceneBuild *const build = &scene->build;
	const Basis *const chest = &skeleton->chest;
	const Basis *const hips = &skeleton->hips;
	const float size = girth->size;
	const float thick = girth->thick;
	for (int side = LEFT; side <= RIGHT; side++) {
		const float s = side == LEFT ? -1.0f : 1.0f;
		const float round = 0.082f * thick + below;
		const Vec cheek = vec_along(vec_along(vec_along(skeleton->hips_at, hips->up, -0.050f * size), hips->right, 0.062f * s * thick),
			hips->forward, -(0.034f * thick + build->seat * size));
		shape->wear = TROUSERS;
		join(shape, (Ball){ cheek, round }, (Ball){ cheek, round }, thigh);
		shape->wear = SHIRT;
		if (build->bust > 0.0f) {
			const float r = 0.055f * thick + 0.35f * build->bust * size;
			const Vec beside = vec_along(vec_along(skeleton->chest_at, chest->up, -0.125f * size), chest->right, 0.075f * s * thick);
			const Vec breast = vec_along(beside, chest->forward, girth->chest_deep - girth->chest_back + build->bust * size - r);
			join(shape, (Ball){ breast, r + top }, (Ball){ breast, r + top }, BODY);
		}
		join(shape, (Ball){ vec_along(vec_along(skeleton->chest_at, chest->up, 0.050f * size), chest->forward, -0.6f * girth->chest_back),
			0.050f * thick + top },
			(Ball){ vec_along(vec_mix(skeleton->chest_at, skeleton->shoulder[side], 0.92f), chest->forward, -0.35f * girth->chest_back),
				0.055f * thick + top }, BODY);
	}
}

// The body of somebody of a build of their own, as thick as what they wear close to it makes them.
static void shape_person(const Scene *scene, const Skeleton *skeleton, const Girth *girth, Shape *shape, Parts *parts)
{
	const SceneBuild *const build = &scene->build;
	const SceneClothes *const wears = &scene->wears;
	const float size = girth->size;
	const float thick = girth->thick;
	const Basis *const chest = &skeleton->chest;
	const Basis *const hips = &skeleton->hips;
	const Thing thigh = scene->dark_legs ? DARK : BODY;
	const Thing leg = scene->dark_shins ? DARK : thigh;
	for (int side = LEFT; side <= RIGHT; side++) {
		parts->arm[side][0] = shape->count;
		shape_arm(shape, skeleton, thick * (1.0f + build->arms), side, BODY);
		if (wears->fingers > 0.0f) {
			const Vec way = vec_unit(vec_sub(skeleton->hand[side], skeleton->wrist[side]), DOWN);
			join(shape, (Ball){ skeleton->hand[side], 0.036f * thick },
				(Ball){ vec_along(skeleton->hand[side], way, wears->fingers * size), 0.019f * thick }, BODY);
		}
		parts->arm[side][1] = parts->leg[side][0] = shape->count;
		shape_leg(shape, skeleton, thick * (1.0f + build->legs), side, thigh, leg);
		parts->leg[side][1] = shape->count;
	}
	const float top = wears->top > 0.0f ? wears->stuff : 0.0f;
	const float below = wears->trouser > 0.0f || wears->skirt > 0.0f ? wears->stuff : 0.0f;
	parts->trunk[0] = shape->count;
	const Vec back = vec_along(skeleton->chest_at, chest->forward, -girth->chest_back);
	const Vec upper = vec_along(back, chest->up, -0.034f * size);
	const Vec waist = vec_along(skeleton->waist, hips->forward, -girth->waist_back);
	const Vec seat = vec_along(vec_along(skeleton->hips_at, hips->up, -0.030f * size), hips->forward, -girth->hips_back);
	const Ball ribs = { vec_along(back, chest->up, -0.140f * size), girth->chest_wide + top };
	const float chest_flat = girth->chest_wide / girth->chest_deep;
	const float waist_flat = girth->waist_wide / girth->waist_deep;
	const float hips_flat = girth->hips_wide / girth->hips_deep;
	shape->wear = SHIRT;
	join_egg(shape, (Ball){ upper, 0.90f * girth->chest_wide + top }, ribs, chest, 2.2f, chest_flat, BODY);
	join_egg(shape, ribs, (Ball){ waist, girth->waist_wide + top }, chest, 2.6f, 0.5f * (chest_flat + waist_flat), BODY);
	shape->wear = TROUSERS;
	join_egg(shape, (Ball){ waist, girth->waist_wide + below }, (Ball){ seat, girth->hips_wide + below }, hips, 2.2f,
		0.5f * (waist_flat + hips_flat), thigh);
	shape_rounds(scene, skeleton, girth, top, below, thigh, shape);
	if (build->belly > 0.0f) {
		const float r = 0.100f * thick + 0.5f * build->belly * size;
		const Vec belly = vec_along(vec_along(waist, hips->up, -0.045f * size), hips->forward,
			girth->waist_deep + 0.85f * build->belly * size - r);
		shape->wear = SHIRT;
		join_egg(shape, (Ball){ belly, 1.15f * r + top }, (Ball){ belly, 1.15f * r + top }, hips, 1.0f, 1.15f, BODY);
	}
	parts->trunk[1] = shape->count;
	shape->wear = SHOES;
	for (int side = LEFT; side <= RIGHT && wears->shoes > 0.0f; side++)
		join(shape, (Ball){ skeleton->heel[side], 0.040f * thick + wears->shoes },
			(Ball){ skeleton->toe[side], 0.032f * thick + wears->shoes }, leg);
	shape->wear = SHIRT;
	if (wears->hood) {
		const Vec lies = vec_along(vec_along(skeleton->neck, chest->forward, -0.075f * size), chest->up, -0.01f * size);
		join_egg(shape, (Ball){ lies, 0.105f * size }, (Ball){ vec_along(lies, chest->up, -0.05f * size), 0.085f * size }, chest, 1.6f,
			1.6f, BODY);
	}
	shape_head(scene, skeleton, shape);
	shape_held(scene, skeleton, shape);
}

// Cloth ------------------------------------------------------------------------------------------------------------------

static void make_solids(const Shape *shape, uint32_t from, uint32_t end, Solid *solids, uint32_t *count)
{
	for (uint32_t i = from; i < end && *count < SOLIDS_MAX; i++) {
		const Cone *const cone = &shape->cones[i];
		const Vec whole = vec_sub(cone->to.at, cone->from.at);
		Solid *const solid = &solids[(*count)++];
		*solid = (Solid){ .from = cone->from.at, .r = cone->from.r, .more = cone->to.r - cone->from.r,
			.round = { { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } },
			.middle = vec_mix(cone->from.at, cone->to.at, 0.5f),
			.reach = 0.5f * vec_length(whole) + fmaxf(cone->from.r, cone->to.r) };
		if (cone->egg)
			memcpy(solid->round, cone->round, sizeof solid->round);
		solid->along = rounded(solid->round, whole);
		solid->over = 1.0f / (vec_dot(solid->along, solid->along) + 1e-9f);
	}
}

// Both arms from a third of the upper one on, each piece with the way from it to the trunk.
static uint32_t make_presses(const Skeleton *skeleton, float r, Press presses[PRESSES])
{
	uint32_t count = 0;
	const Vec trunk = vec_sub(skeleton->chest_at, skeleton->waist);
	for (int side = LEFT; side <= RIGHT; side++) {
		const Vec joints[4] = { vec_mix(skeleton->shoulder[side], skeleton->elbow[side], 0.35f), skeleton->elbow[side],
			skeleton->wrist[side], vec_mix(skeleton->wrist[side], skeleton->hand[side], 1.6f) };
		for (uint32_t i = 0; i < 3; i++) {
			const Vec along = vec_sub(joints[i + 1], joints[i]);
			const Vec middle = vec_mix(joints[i], joints[i + 1], 0.5f);
			const float up = vec_dot(vec_sub(middle, skeleton->waist), trunk) / (vec_dot(trunk, trunk) + 1e-9f);
			const Vec in = vec_sub(vec_along(skeleton->waist, trunk, fmaxf(fminf(up, 0.8f), -0.8f)), middle);
			const float over = 1.0f / (vec_dot(along, along) + 1e-9f);
			const Vec square = vec_along(in, along, -vec_dot(in, along) * over);
			if (vec_length(square) < 0.06f)
				continue;
			presses[count++] = (Press){ joints[i], along, vec_unit(square, DOWN), over, r * (i ? 0.80f : 1.0f) };
		}
	}
	return count;
}

static Vec thread_at(const Ring *ring, uint32_t thread)
{
	return vec(ring->x[thread], ring->y[thread], ring->z[thread]);
}

static void set_thread(Ring *ring, uint32_t thread, Vec at)
{
	ring->x[thread] = at.x;
	ring->y[thread] = at.y;
	ring->z[thread] = at.z;
}

// Lays the next ring, the first thread in front, or on the one side of what stands open there; there is `room` more of it than the oval
// takes.
static void lay_ring(Cloth *cloth, const Oval *oval, float gap, float room, float down)
{
	if (cloth->rings >= RINGS_MAX)
		return;
	Ring *const ring = &cloth->at[cloth->rings];
	const float wide = oval->wide;
	const float deep = oval->deep;
	const float from = cloth->open ? asinf(fminf(0.5f * gap / wide, 0.95f)) : 0.0f;
	const float each = (TAU - 2.0f * from) / (float)(cloth->open ? THREADS - 1 : THREADS);
	for (uint32_t i = 0; i < THREADS; i++) {
		const float round = from + each * (float)i;
		set_thread(ring, i, vec_along(vec_along(oval->middle, oval->right, wide * sinf(round)), oval->ahead, deep * cosf(round)));
	}
	const float whole = 0.5f * TAU * (3.0f * (wide + deep) - sqrtf((3.0f * wide + deep) * (wide + 3.0f * deep)));
	cloth->round[cloth->rings] = (1.0f + room) * whole * each / TAU;
	cloth->down[cloth->rings] = down;
	cloth->strays[cloth->rings] = 0.0f;
	cloth->rings++;
}

// Cloth that lies beyond an arm, as the trunk has it, goes to the arm's inner side.
static void tuck_in(Cloth *cloth, const Oval *oval, const Press *presses, uint32_t count)
{
	Ring *const ring = &cloth->at[cloth->rings - 1];
	for (uint32_t i = 0; i < THREADS; i++) {
		const Vec out = vec_sub(thread_at(ring, i), oval->middle);
		const float a = vec_dot(out, out) + 1e-9f;
		float share = 1.0f;
		for (uint32_t k = 0; k < count; k++) {
			const Press *const press = &presses[k];
			// Where the way out comes nearest to the arm.
			const Vec between = vec_sub(oval->middle, press->from);
			const float b = vec_dot(out, press->along);
			const float c = vec_dot(out, between);
			const float d = vec_dot(press->along, between);
			const float whole = a / press->over - b * b;
			float s = whole > 1e-9f ? (b * d - c / press->over) / whole : 0.0f;
			const float t = fmaxf(fminf((d + b * s) * press->over, 1.0f), 0.0f);
			s = (b * t - c) / a;
			if (s <= 0.0f || s > 1.0f + press->r / sqrtf(a))
				continue;
			const Vec off = vec_sub(vec_along(between, out, s), vec_scale(press->along, t));
			const float inside = press->r * press->r - vec_dot(off, off);
			if (inside > 0.0f)
				share = fminf(share, fmaxf(s - sqrtf(inside / a), 0.35f));
		}
		if (share < 1.0f)
			set_thread(ring, i, vec_along(oval->middle, out, share));
	}
}

// Threads give no more than their length, from a ring to the next one: the lower end comes most of the way.
static void hold_down(Ring *restrict upper, Ring *restrict lower, float most, float gives)
{
	for (uint32_t i = 0; i < THREADS; i++) {
		const float x = lower->x[i] - upper->x[i];
		const float y = lower->y[i] - upper->y[i];
		const float z = lower->z[i] - upper->z[i];
		const float length = sqrtf(x * x + y * y + z * z + 1e-10f);
		const float over = fmaxf(1.0f - most / length, 0.0f);
		const float down = over * (1.0f - gives);
		const float up = over * gives;
		lower->x[i] -= x * down;
		lower->y[i] -= y * down;
		lower->z[i] -= z * down;
		upper->x[i] += x * up;
		upper->y[i] += y * up;
		upper->z[i] += z * up;
	}
}

// Nor does a ring.
static void hold_round(Ring *ring, float most, bool open)
{
	// Once more the first behind the last, and how far each gives way, the last one's before the first's.
	float x[THREADS + 1], y[THREADS + 1], z[THREADS + 1];
	float by_x[THREADS + 1], by_y[THREADS + 1], by_z[THREADS + 1];
	memcpy(x, ring->x, sizeof ring->x);
	memcpy(y, ring->y, sizeof ring->y);
	memcpy(z, ring->z, sizeof ring->z);
	x[THREADS] = x[0];
	y[THREADS] = y[0];
	z[THREADS] = z[0];
	for (uint32_t i = 0; i < THREADS; i++) {
		const float to_x = x[i + 1] - x[i];
		const float to_y = y[i + 1] - y[i];
		const float to_z = z[i + 1] - z[i];
		const float length = sqrtf(to_x * to_x + to_y * to_y + to_z * to_z + 1e-10f);
		const float over = fmaxf(0.5f * (1.0f - most / length), 0.0f);
		by_x[i + 1] = to_x * over;
		by_y[i + 1] = to_y * over;
		by_z[i + 1] = to_z * over;
	}
	if (open)
		by_x[THREADS] = by_y[THREADS] = by_z[THREADS] = 0.0f;
	by_x[0] = by_x[THREADS];
	by_y[0] = by_y[THREADS];
	by_z[0] = by_z[THREADS];
	for (uint32_t i = 0; i < THREADS; i++) {
		ring->x[i] += by_x[i + 1] - by_x[i];
		ring->y[i] += by_y[i + 1] - by_y[i];
		ring->z[i] += by_z[i + 1] - by_z[i];
	}
}

// Moves a ring out of what it can't go through, `off` beyond its skin.
static void keep_out(Ring *restrict ring, const Solid *restrict solid, float off)
{
	const Vec *const round = solid->round;
	const Vec along = solid->along;
	for (uint32_t i = 0; i < THREADS; i++) {
		const float x = ring->x[i] - solid->from.x;
		const float y = ring->y[i] - solid->from.y;
		const float z = ring->z[i] - solid->from.z;
		const float to_x = round[0].x * x + round[1].x * y + round[2].x * z;
		const float to_y = round[0].y * x + round[1].y * y + round[2].y * z;
		const float to_z = round[0].z * x + round[1].z * y + round[2].z * z;
		const float t = fminf(fmaxf((to_x * along.x + to_y * along.y + to_z * along.z) * solid->over, 0.0f), 1.0f);
		const float out_x = to_x - along.x * t;
		const float out_y = to_y - along.y * t;
		const float out_z = to_z - along.z * t;
		const float over = 1.0f / sqrtf(out_x * out_x + out_y * out_y + out_z * out_z + 1e-10f);
		// Which way out is, in the room, and how much farther that is once the egg is a ball.
		const float way_x = (round[0].x * out_x + round[1].x * out_y + round[2].x * out_z) * over;
		const float way_y = (round[0].y * out_x + round[1].y * out_y + round[2].y * out_z) * over;
		const float way_z = (round[0].z * out_x + round[1].z * out_y + round[2].z * out_z) * over;
		const float steep = way_x * way_x + way_y * way_y + way_z * way_z;
		const float by = fmaxf(solid->r + solid->more * t + off * sqrtf(steep) - 1.0f / over, 0.0f) / steep;
		ring->x[i] += way_x * by;
		ring->y[i] += way_y * by;
		ring->z[i] += way_z * by;
	}
}

static void press_in(Ring *restrict ring, const Press *restrict press)
{
	const Vec along = press->along;
	const Vec in = press->in;
	for (uint32_t i = 0; i < THREADS; i++) {
		const float x = ring->x[i] - press->from.x;
		const float y = ring->y[i] - press->from.y;
		const float z = ring->z[i] - press->from.z;
		const float t = fminf(fmaxf((x * along.x + y * along.y + z * along.z) * press->over, 0.0f), 1.0f);
		const float out_x = x - along.x * t;
		const float out_y = y - along.y * t;
		const float out_z = z - along.z * t;
		const float inward = out_x * in.x + out_y * in.y + out_z * in.z;
		const float past = press->r * press->r - (out_x * out_x + out_y * out_y + out_z * out_z);
		const float by = past > 0.0f ? sqrtf(past + inward * inward) - inward : 0.0f;
		ring->x[i] += in.x * by;
		ring->y[i] += in.y * by;
		ring->z[i] += in.z * by;
	}
}

// Whether a ring is anywhere near a solid.
static bool near_it(Vec middle, float reach, const Solid *solid, float off)
{
	const Vec apart = vec_sub(middle, solid->middle);
	const float most = reach + solid->reach + off;
	return vec_dot(apart, apart) < most * most;
}

static float slowly(float by)
{
	return fmaxf(fminf(by, MOVES_MOST), -MOVES_MOST);
}

static void move_ring(Ring *restrict at, Ring *restrict was)
{
	for (uint32_t i = 0; i < THREADS; i++) {
		const float x = at->x[i] + slowly(KEEPS * (at->x[i] - was->x[i]));
		const float y = at->y[i] + slowly(KEEPS * (at->y[i] - was->y[i]) - FALL);
		const float z = at->z[i] + slowly(KEEPS * (at->z[i] - was->z[i]));
		was->x[i] = at->x[i];
		was->y[i] = at->y[i];
		was->z[i] = at->z[i];
		at->x[i] = x;
		at->y[i] = y;
		at->z[i] = z;
	}
}

// What hangs on a limb is held by it as a whole, or its own weight would pull it through between two threads.
static void hold_about(Ring *restrict ring, Vec *middle, Vec around, float strays)
{
	const Vec off = vec_sub(*middle, around);
	const float far = vec_length(off);
	if (far <= strays)
		return;
	const Vec back = vec_scale(off, strays / far - 1.0f);
	for (uint32_t i = 0; i < THREADS; i++) {
		ring->x[i] += back.x;
		ring->y[i] += back.y;
		ring->z[i] += back.z;
	}
	*middle = vec_add(*middle, back);
}

// And each of its threads stays on its own side of the limb, so that it goes round it whatever happens.
static void hold_sides(Ring *restrict ring, const Ring *restrict out, Vec around, float least)
{
	for (uint32_t i = 0; i < THREADS; i++) {
		const float far = (ring->x[i] - around.x) * out->x[i] + (ring->y[i] - around.y) * out->y[i] + (ring->z[i] - around.z) * out->z[i];
		const float by = fmaxf(least - far, 0.0f);
		ring->x[i] += out->x[i] * by;
		ring->y[i] += out->y[i] * by;
		ring->z[i] += out->z[i] * by;
	}
}

// What keeps a piece of cloth where it is.
typedef struct {
	const Solid *solids;
	uint32_t count;
	const Press *presses;
	uint32_t pressing;
	// How far off the skin it stays, metres.
	float off;
} Under;

// Lets it fall until it hangs. Its first ring is sewn on.
static void hang(Cloth *cloth, const Under *under)
{
	for (uint32_t step = 0; step < FALLS; step++) {
		if (step < SETTLES)
			memcpy(cloth->was, cloth->at, cloth->rings * sizeof cloth->at[0]);
		for (uint32_t k = 1; k < cloth->rings; k++)
			move_ring(&cloth->at[k], &cloth->was[k]);
		for (uint32_t k = 1; k < cloth->rings; k++)
			hold_down(&cloth->at[k - 1], &cloth->at[k], cloth->down[k], k == 1 ? 0.0f : 0.2f);
		for (uint32_t k = 1; k < cloth->rings; k++) {
			Ring *const at = &cloth->at[k];
			hold_round(at, cloth->round[k], cloth->open);
			hold_round(at, cloth->round[k], cloth->open);
			for (uint32_t i = 0; i < under->pressing; i++)
				press_in(at, &under->presses[i]);
			Vec middle = vec(0.0f, 0.0f, 0.0f);
			for (uint32_t i = 0; i < THREADS; i += 4)
				middle = vec_along(middle, thread_at(at, i), 4.0f / THREADS);
			if (cloth->strays[k] > 0.0f) {
				hold_about(at, &middle, cloth->around[k], cloth->strays[k]);
				hold_sides(at, &cloth->out[k], cloth->around[k], cloth->least[k]);
			}
			float reach = 0.0f;
			for (uint32_t i = 0; i < THREADS; i++) {
				const float x = at->x[i] - middle.x;
				const float y = at->y[i] - middle.y;
				const float z = at->z[i] - middle.z;
				reach = fmaxf(reach, x * x + y * y + z * z);
			}
			reach = sqrtf(reach);
			for (uint32_t i = 0; i < under->count; i++) {
				if (near_it(middle, reach, &under->solids[i], under->off))
					keep_out(at, &under->solids[i], under->off);
			}
			for (uint32_t i = 0; i < THREADS; i++)
				at->y[i] = fmaxf(at->y[i], 0.012f);
		}
	}
}

// Folds, along the threads above all, and higher towards the hem.
static void crease(Cloth *cloth, float high, uint32_t *seed)
{
	float ridge[THREADS];
	for (uint32_t i = 0; i < THREADS; i++)
		ridge[i] = bell(seed);
	for (uint32_t k = 1; k < cloth->rings; k++) {
		Ring *const ring = &cloth->at[k];
		Vec middle = vec(0.0f, 0.0f, 0.0f);
		for (uint32_t i = 0; i < THREADS; i++)
			middle = vec_along(middle, thread_at(ring, i), 1.0f / THREADS);
		const float much = high * (0.4f + 0.6f * (float)k / (float)cloth->rings);
		for (uint32_t i = 0; i < THREADS; i++) {
			const Vec at = thread_at(ring, i);
			const Vec out = vec_unit(vec_sub(at, middle), DOWN);
			set_thread(ring, i, vec_along(at, out, much * (0.5f * ridge[i] + 0.4f * bell(seed))));
		}
	}
}

static Cloth *next_cloth(Wardrobe *wardrobe, Thing thing, bool open)
{
	Cloth *const cloth = &wardrobe->cloths[wardrobe->count++];
	cloth->rings = 0;
	cloth->open = open;
	cloth->thing = thing;
	return cloth;
}

static uint32_t rings_for(float reaches, float size, uint32_t least)
{
	const uint32_t rings = (uint32_t)(reaches / (RING_APART * size) + 1.5f);
	return rings < least ? least : rings > RINGS_MAX ? RINGS_MAX : rings;
}

// A place `down` metres from the hip on along a leg, and past its foot.
static Vec along_leg(const Skeleton *skeleton, int side, float down)
{
	const Vec thigh = vec_sub(skeleton->knee[side], skeleton->hip[side]);
	const float length = vec_length(thigh);
	if (down < length)
		return vec_along(skeleton->hip[side], thigh, down / length);
	return vec_along(skeleton->knee[side], vec_unit(vec_sub(skeleton->ankle[side], skeleton->knee[side]), DOWN), down - length);
}

// What goes around both legs `down` metres from the hips.
static Oval about_legs(const Skeleton *skeleton, const Girth *girth, float down, float off)
{
	const Vec at[2] = { along_leg(skeleton, LEFT, down), along_leg(skeleton, RIGHT, down) };
	const Vec next[2] = { along_leg(skeleton, LEFT, down + 0.05f), along_leg(skeleton, RIGHT, down + 0.05f) };
	const Vec along = vec_unit(vec_sub(vec_mix(next[0], next[1], 0.5f), vec_mix(at[0], at[1], 0.5f)), DOWN);
	const Vec between = vec_sub(at[1], at[0]);
	const Vec right = vec_square(vec_along(between, skeleton->hips.right, 0.04f), along, skeleton->hips.right);
	const float r = (0.092f - 0.040f * fminf(down / (0.8f * girth->size), 1.0f)) * girth->thick;
	return (Oval){ vec_mix(at[0], at[1], 0.5f), right, vec_cross(right, vec_scale(along, -1.0f)),
		0.5f * fabsf(vec_dot(between, right)) + r + off, r + off + 0.02f * girth->size };
}

// Around the trunk, `share` of the way from the chest to the waist, or from the waist to the hips.
static Oval about_trunk(const Skeleton *skeleton, const Girth *girth, bool above, float share)
{
	const Basis *const ways = above ? &skeleton->chest : &skeleton->hips;
	// As wide as the ribs for some way down.
	const float narrows = fmaxf(share * 1.4f - 0.4f, 0.0f);
	if (above)
		return (Oval){ vec_along(vec_mix(skeleton->chest_at, skeleton->waist, share), ways->forward,
			-(girth->chest_back + (girth->waist_back - girth->chest_back) * share)), ways->right, ways->forward,
			girth->chest_wide + (girth->waist_wide - girth->chest_wide) * narrows,
			girth->chest_deep + (girth->waist_deep - girth->chest_deep) * share };
	return (Oval){ vec_along(vec_mix(skeleton->waist, skeleton->hips_at, share), ways->forward,
		-(girth->waist_back + (girth->hips_back - girth->waist_back) * share)), ways->right, ways->forward,
		girth->waist_wide + (girth->hips_wide - girth->waist_wide) * share,
		girth->waist_deep + (girth->hips_deep - girth->waist_deep) * share };
}

// From the shoulders down.
static void lay_top(Cloth *cloth, const Scene *scene, const Skeleton *skeleton, const Girth *girth, const Press *presses, uint32_t pressing)
{
	const SceneClothes *const wears = &scene->wears;
	const Basis *const chest = &skeleton->chest;
	const float size = girth->size;
	const float reaches = wears->top * size;
	const float to_waist = vec_length(vec_sub(skeleton->waist, skeleton->chest_at));
	const float to_hips = to_waist + vec_length(vec_sub(skeleton->hips_at, skeleton->waist));
	const uint32_t rings = rings_for(reaches, size, 3);
	const float each = reaches / (float)(rings - 1);
	// What is loose hangs straight down; what is close follows the waist.
	const float straight = fminf(wears->top_loose / 0.035f, 1.0f);
	const float widest = fmaxf(girth->chest_wide, reaches > to_hips ? girth->hips_wide : girth->waist_wide);
	const float gap = wears->top_gap * size;
	const float shoulders = 0.5f * vec_length(vec_sub(skeleton->shoulder[RIGHT], skeleton->shoulder[LEFT]));
	const Vec neck = vec_along(skeleton->chest_at, chest->forward, -0.7f * girth->chest_back);
	const Oval yoke = { vec_along(neck, chest->up, 0.040f * size), chest->right, chest->forward, shoulders + 0.012f * size,
		0.066f * girth->thick + 0.2f * wears->top_loose };
	lay_ring(cloth, &yoke, gap, 0.0f, each);
	for (uint32_t i = 1; i < rings; i++) {
		const float down = each * (float)i;
		const float off = wears->top_loose + wears->stuff + wears->top_flare * down / reaches;
		Oval oval;
		if (down > to_hips) {
			oval = about_legs(skeleton, girth, down - to_hips, 0.0f);
		} else {
			const bool above = down < to_waist;
			oval = about_trunk(skeleton, girth, above, above ? down / to_waist : (down - to_waist) / (to_hips - to_waist));
			oval.wide += (widest - oval.wide) * straight;
		}
		// It is two flat pieces that hang from the shoulders, so what is too much of it is at their sides above all.
		oval.wide += 1.40f * off;
		oval.deep += 0.55f * off;
		lay_ring(cloth, &oval, gap, 0.02f, each);
		tuck_in(cloth, &oval, presses, pressing);
	}
	// The hem is no narrower than the rings above it, or it would stand out where it is lifted, nor is there more of it in a squat.
	for (uint32_t i = 2; i < cloth->rings; i++) {
		const float most = 1.25f * cloth->round[1] + wears->top_flare * TAU / THREADS;
		cloth->round[i] = fmaxf(fminf(cloth->round[i], most), 0.8f * cloth->round[i - 1]);
	}
}

// Around an arm or a leg: its three joints, how thick it is at each, and how much of it is covered, 0.5 to its middle joint.
typedef struct {
	Vec root, middle, end;
	float r[3];
	float share, off, cuff, size;
	Vec ahead;
	// How much deeper it is cut at its root, metres, and which way; and which way the trunk is from there.
	float cut;
	Vec below, in;
	// 1 if it is held all round at its root, as trousers are by what holds them up.
	float held;
} Tube;

static void lay_limb(Cloth *cloth, const Tube *tube)
{
	const Vec halves[2] = { vec_sub(tube->middle, tube->root), vec_sub(tube->end, tube->middle) };
	const float lengths[2] = { vec_length(halves[0]), vec_length(halves[1]) };
	const float reaches = tube->share < 0.5f ? 2.0f * tube->share * lengths[0] : lengths[0] + (2.0f * tube->share - 1.0f) * lengths[1];
	const uint32_t rings = rings_for(reaches, tube->size, 3);
	const float each = reaches / (float)(rings - 1);
	for (uint32_t i = 0; i < rings; i++) {
		const float down = each * (float)i;
		const bool above = down < lengths[0];
		const float part = above ? down / lengths[0] : (down - lengths[0]) / lengths[1];
		Oval oval;
		oval.middle = above ? vec_along(tube->root, halves[0], part) : vec_along(tube->middle, halves[1], part);
		// Where the joint bends, half the one way and half the other.
		const float bends = fmaxf(1.0f - fabsf(down - lengths[0]) / (0.08f * tube->size), 0.0f);
		const Vec one = vec_unit(halves[above ? 0 : 1], DOWN);
		const Vec other = vec_unit(halves[above ? 1 : 0], DOWN);
		const Vec along = vec_unit(vec_mix(one, other, 0.5f * bends), one);
		oval.ahead = vec_square(tube->ahead, along, vec_square(vec(0.0f, 1.0f, 0.0f), along, vec(1.0f, 0.0f, 0.0f)));
		const float *const r = &tube->r[above ? 0 : 1];
		const float thick = r[0] + (r[1] - r[0]) * part;
		const bool cuff = i + 1 == rings && tube->cuff > 0.0f;
		const float root = fmaxf(1.0f - 2.0f * down / lengths[0], 0.0f);
		// What is too much of a trouser leg is at its sides, as it was folded there.
		const float off = tube->off * (1.0f - 0.6f * tube->held * root);
		oval.wide = cuff ? tube->r[2] + tube->cuff : thick + off * (1.0f + 0.25f * tube->held);
		oval.deep = cuff ? tube->r[2] + tube->cuff : thick + off * (1.0f - 0.35f * tube->held);
		const Vec around = oval.middle;
		// It lies on the limb, at the shoulder on its outer side, and what is too much hangs below.
		const Vec sags = vec_along(vec_along(DOWN, along, -vec_dot(DOWN, along)), tube->in, 0.4f * root);
		const float slack = cuff ? 0.0f : fmaxf(tube->off - 0.010f, 0.0f) * (1.0f - tube->held * root);
		oval.middle = vec_along(oval.middle, sags, slack * fminf(1.0f / (vec_length(sags) + 1e-6f), 2.5f));
		// Of an arm that is raised, the armhole reaches down the side.
		const float deeper = above ? 0.5f * tube->cut * (1.0f - part) : 0.0f;
		const Vec sinks = vec_along(tube->below, along, -vec_dot(tube->below, along));
		const float much = vec_length(sinks);
		if (deeper * much > 0.004f) {
			oval.ahead = vec_scale(sinks, 1.0f / much);
			oval.middle = vec_along(oval.middle, sinks, deeper);
			oval.deep += deeper * much;
		}
		oval.right = vec_cross(oval.ahead, along);
		if (cloth->rings >= RINGS_MAX)
			return;
		lay_ring(cloth, &oval, 0.0f, 0.0f, each);
		cloth->around[i] = around;
		cloth->strays[i] = 0.010f + 1.2f * (0.5f * (oval.wide + oval.deep) - thick);
		cloth->least[i] = 0.6f * thick;
		for (uint32_t k = 0; k < THREADS; k++) {
			const Vec off = vec_sub(thread_at(&cloth->at[i], k), around);
			set_thread(&cloth->out[i], k, vec_unit(vec_along(off, along, -vec_dot(off, along)), DOWN));
		}
	}
}

// From the waist down around both legs: a skirt, or what a pair of trousers has above its legs.
static void lay_skirt(Cloth *cloth, const Skeleton *skeleton, const Girth *girth, float reaches, float off, float loose, float flare)
{
	const float to_hips = 0.09f * girth->size;
	const uint32_t rings = rings_for(reaches, girth->size, 4);
	const float each = reaches / (float)(rings - 1);
	const float waist = vec_length(vec_sub(skeleton->waist, skeleton->hips_at));
	for (uint32_t i = 0; i < rings; i++) {
		const float down = each * (float)i;
		const float by = off + loose * fminf(down / to_hips, 1.0f) + flare * down / reaches;
		Oval oval;
		if (down > to_hips) {
			oval = about_legs(skeleton, girth, down - to_hips, by);
		} else {
			oval = about_trunk(skeleton, girth, false, fmaxf(1.0f - (to_hips - down) / waist, 0.0f));
			oval.wide += by;
			oval.deep += by;
		}
		lay_ring(cloth, &oval, 0.0f, 0.01f, each);
	}
}

static void hang_trousers(const Scene *scene, const Skeleton *skeleton, const Girth *girth, const Shape *shape, const Parts *parts,
	const Under *both, Thing thing, Wardrobe *wardrobe)
{
	const SceneClothes *const wears = &scene->wears;
	const float stout = girth->thick * (1.0f + scene->build.legs);
	for (int side = LEFT; side <= RIGHT; side++) {
		Solid leg[SOLIDS_MAX];
		uint32_t legs = 0;
		make_solids(shape, parts->leg[side][0], parts->leg[side][1], leg, &legs);
		Cloth *const cloth = next_cloth(wardrobe, thing, false);
		lay_limb(cloth, &(Tube){ .root = skeleton->hip[side], .middle = skeleton->knee[side], .end = skeleton->ankle[side],
			.r = { 0.086f * stout, 0.056f * stout, 0.038f * stout }, .share = wears->trouser, .off = wears->trouser_loose + wears->stuff,
			.size = girth->size, .ahead = skeleton->hips.forward, .held = 1.0f });
		hang(cloth, &(Under){ leg, legs, NULL, 0, both->off });
	}
	// Loose ones hang low between the legs.
	if (wears->trouser_loose > 0.025f) {
		Cloth *const cloth = next_cloth(wardrobe, thing, false);
		lay_skirt(cloth, skeleton, girth, (0.15f + 1.3f * wears->trouser_loose) * girth->size, 0.006f + wears->stuff,
			0.7f * wears->trouser_loose, 0.0f);
		hang(cloth, both);
	}
}

// Everything loose that they wear, as it hangs on them.
static void hang_clothes(const Scene *scene, const Skeleton *skeleton, const Girth *girth, const Shape *shape, const Parts *parts,
	uint32_t *seed, Wardrobe *wardrobe)
{
	const SceneClothes *const wears = &scene->wears;
	const float off = 0.008f + 0.5f * wears->stuff;
	const Thing below = scene->dark_legs ? DARK : (Thing)(HANGS + TROUSERS);
	wardrobe->count = 0;
	Solid solids[SOLIDS_MAX];
	uint32_t count = 0;
	make_solids(shape, parts->trunk[0], parts->trunk[1], solids, &count);
	// The thighs, and the calves of whoever wears something that long.
	const uint32_t many = fmaxf(wears->top - 0.45f, wears->skirt) > 0.40f ? 3 : 1;
	for (int side = LEFT; side <= RIGHT; side++)
		make_solids(shape, parts->leg[side][0], parts->leg[side][0] + many, solids, &count);
	Under under = { solids, count, NULL, 0, off };
	if (wears->trouser > 0.0f && wears->trouser_loose > 0.0f)
		hang_trousers(scene, skeleton, girth, shape, parts, &under, below, wardrobe);
	if (wears->skirt > 0.0f) {
		Cloth *const cloth = next_cloth(wardrobe, below, false);
		lay_skirt(cloth, skeleton, girth, wears->skirt * girth->size, 0.006f + wears->stuff, wears->skirt_loose, wears->skirt_flare);
		hang(cloth, &under);
	}
	const float stout = girth->thick * (1.0f + scene->build.arms);
	if (wears->top > 0.0f) {
		Press presses[PRESSES];
		under.presses = presses;
		under.pressing = make_presses(skeleton, 0.046f * stout + (wears->sleeve > 0.6f ? 0.6f * wears->sleeve_loose : 0.0f), presses);
		under.off += wears->trouser > 0.0f ? 0.15f * wears->trouser_loose : 0.0f;
		Cloth *const cloth = next_cloth(wardrobe, (Thing)(HANGS + SHIRT), wears->top_gap > 0.0f);
		lay_top(cloth, scene, skeleton, girth, presses, under.pressing);
		hang(cloth, &under);
	}
	for (int side = LEFT; side <= RIGHT && wears->sleeve > 0.0f && wardrobe->count < CLOTHS_MAX; side++) {
		Solid arm[SOLIDS_MAX];
		uint32_t arms = 0;
		make_solids(shape, parts->arm[side][0], parts->arm[side][1], arm, &arms);
		Cloth *const cloth = next_cloth(wardrobe, (Thing)(HANGS + SHIRT), false);
		// Long sleeves end in a cuff, unless they are very wide.
		lay_limb(cloth, &(Tube){ .root = skeleton->shoulder[side], .middle = skeleton->elbow[side], .end = skeleton->wrist[side],
			.r = { 0.062f * stout, 0.043f * stout, 0.030f * stout }, .share = wears->sleeve, .off = wears->sleeve_loose + wears->stuff,
			.cuff = wears->sleeve > 0.9f && wears->sleeve_loose < 0.05f ? 0.008f : 0.0f, .size = girth->size,
			.ahead = skeleton->chest.forward, .cut = 0.02f + 0.9f * fmaxf(wears->sleeve_loose, wears->top_loose),
			.below = vec_scale(skeleton->chest.up, -1.0f),
			.in = vec_unit(vec_sub(skeleton->chest_at, skeleton->shoulder[side]), DOWN) });
		hang(cloth, &(Under){ arm, arms, NULL, 0, off });
	}
	for (uint32_t i = 0; i < wardrobe->count && wears->folds > 0.0f; i++)
		crease(&wardrobe->cloths[i], wears->folds, seed);
}

// A number between two, all as likely.
static float between(uint32_t *seed, float low, float high)
{
	return low + (high - low) * even(seed);
}

static void build_anyhow(Scene *scene, uint32_t *seed)
{
	SceneBuild *const build = &scene->build;
	// A child's head is larger for its body, and its shoulders are narrower.
	const float child = fminf(fmaxf((1.60f - scene->tall * 1.75f) / 0.60f, 0.0f), 1.0f);
	*build = (SceneBuild){ .head = 0.08f + 0.35f * child + 0.04f * bell(seed), .shoulders = 0.055f * bell(seed) - 0.08f * child,
		.hips = 0.05f * bell(seed), .arms = 0.08f * bell(seed) - 0.3f * fmaxf(scene->stout - 1.15f, 0.0f), .legs = 0.08f * bell(seed) };
	build->belly = even(seed) < 0.35f ? between(seed, 0.01f, 0.05f + 0.16f * fmaxf(scene->stout - 0.95f, 0.0f)) : 0.0f;
	build->bust = child < 0.4f && even(seed) < 0.40f ? between(seed, 0.01f, 0.07f) : 0.0f;
	build->seat = even(seed) < 0.5f ? between(seed, 0.0f, 0.04f) : 0.0f;
	build->back = 0.062f + 0.012f * bell(seed);
}

static void put_on_top(SceneClothes *wears, uint32_t *seed)
{
	const float which = even(seed);
	if (which < 0.18f) {
		// Bare, or in something that lies close.
		wears->stuff = 0.003f;
	} else if (which < 0.42f) {
		// A T-shirt.
		wears->top = between(seed, 0.50f, 0.70f);
		wears->top_loose = between(seed, 0.010f, 0.055f);
		wears->sleeve = between(seed, 0.22f, 0.48f);
		wears->sleeve_loose = between(seed, 0.012f, 0.050f);
	} else if (which < 0.62f) {
		// Something wide and long over the hips.
		wears->top = between(seed, 0.64f, 0.92f);
		wears->top_loose = between(seed, 0.035f, 0.115f);
		wears->top_flare = between(seed, 0.0f, 0.05f);
		wears->sleeve = even(seed) < 0.4f ? 1.0f : between(seed, 0.30f, 0.85f);
		wears->sleeve_loose = between(seed, 0.020f, 0.070f);
	} else if (which < 0.82f) {
		// A jumper or a hoodie.
		wears->top = between(seed, 0.48f, 0.68f);
		wears->top_loose = between(seed, 0.020f, 0.080f);
		// Now and then over half the hand.
		wears->sleeve = between(seed, 0.92f, 1.10f);
		wears->sleeve_loose = between(seed, 0.012f, 0.045f);
		wears->stuff = between(seed, 0.006f, 0.022f);
		wears->hood = even(seed) < 0.5f;
	} else if (which < 0.90f) {
		// A coat, or a shirt over another, that stands open.
		wears->top = between(seed, 0.52f, 1.05f);
		wears->top_loose = between(seed, 0.030f, 0.080f);
		wears->top_flare = between(seed, 0.0f, 0.06f);
		wears->top_gap = between(seed, 0.05f, 0.30f);
		wears->sleeve = 1.0f;
		wears->sleeve_loose = between(seed, 0.015f, 0.050f);
		wears->stuff = between(seed, 0.004f, 0.018f);
	} else {
		// A dress.
		wears->top = between(seed, 0.75f, 1.20f);
		wears->top_loose = between(seed, 0.010f, 0.060f);
		wears->top_flare = between(seed, 0.02f, 0.18f);
		wears->sleeve = even(seed) < 0.4f ? 0.0f : between(seed, 0.2f, 1.0f);
		wears->sleeve_loose = between(seed, 0.010f, 0.060f);
	}
}

static void put_on_below(SceneClothes *wears, uint32_t *seed)
{
	const float which = even(seed);
	// Below that: bare, or in something that lies close.
	if (which >= 0.92f) {
		wears->skirt = between(seed, 0.35f, 0.95f);
		wears->skirt_loose = between(seed, 0.005f, 0.060f);
		wears->skirt_flare = between(seed, 0.0f, 0.16f);
	} else if (which >= 0.82f) {
		// Shorts.
		wears->trouser = between(seed, 0.22f, 0.55f);
		wears->trouser_loose = between(seed, 0.015f, 0.065f);
	} else if (which >= 0.66f) {
		// Wide trousers, and those that most people wear.
		wears->trouser = between(seed, 0.85f, 1.03f);
		wears->trouser_loose = between(seed, 0.030f, 0.100f);
	} else if (which >= 0.28f) {
		wears->trouser = between(seed, 0.90f, 1.02f);
		wears->trouser_loose = between(seed, 0.003f, 0.022f);
	}
}

// Which of some there is, by how likely each is; the shares are 1 together.
static uint32_t by_share(uint32_t *seed, const float *share, uint32_t count)
{
	float left = even(seed);
	uint32_t which = 0;
	while (which + 1 < count && (left -= share[which]) >= 0.0f)
		which++;
	return which;
}

void scene_dress(Scene *scene, uint32_t number)
{
	static const float hairs[HAIRS_WORN] = { [HAIR_SHORT] = 0.46f, [HAIR_DOWN_BACK] = 0.14f, [HAIR_OVER_SHOULDERS] = 0.07f,
		[HAIR_TAIL] = 0.09f, [HAIR_BUN] = 0.06f, [HAIR_NONE] = 0.06f, [HAIR_CAP] = 0.07f, [HAIR_HOOD] = 0.05f };
	static const float helds[HELDS] = { [HELD_NOTHING] = 0.82f, [HELD_PHONE] = 0.07f, [HELD_BOTTLE] = 0.05f, [HELD_TOWEL] = 0.02f,
		[HELD_WEIGHTS] = 0.04f };
	uint32_t seed = (number ^ number >> 15) * 0x2C1B3C6Du + 0x297A2D39u;
	for (uint32_t i = 0; i < 4; i++)
		(void)roll(&seed);
	SceneClothes *const wears = &scene->wears;
	scene->own = true;
	build_anyhow(scene, &seed);
	*wears = (SceneClothes){ .stuff = 0.004f, .folds = between(&seed, 0.004f, 0.026f), .hair_silent = between(&seed, -1.0f, 1.0f),
		.hair_long = between(&seed, 0.15f, 0.50f), .hair_thick = between(&seed, 0.0f, 0.04f), .hand = even(&seed) < 0.5f ? LEFT : RIGHT };
	put_on_top(wears, &seed);
	put_on_below(wears, &seed);
	wears->shoes = even(&seed) < 0.6f ? between(&seed, 0.003f, 0.016f) : 0.0f;
	wears->hair = (SceneHair)by_share(&seed, hairs, HAIRS_WORN);
	wears->hood = wears->hood && wears->hair != HAIR_HOOD;
	// Fists, or hands that hang open or are held out flat.
	wears->fingers = even(&seed) < 0.3f ? 0.0f : between(&seed, 0.03f, 0.105f);
	wears->held = (SceneHeld)by_share(&seed, helds, HELDS);
	// Black stuff, of some kinds, sends hardly any of the sensor's light back, and so does some hair.
	wears->hair_silent = fmaxf(wears->hair_silent, 0.0f);
	wears->top_silent = even(&seed) < 0.15f ? between(&seed, 0.03f, 0.55f) : 0.0f;
	wears->below_silent = even(&seed) < 0.28f ? between(&seed, 0.03f, 0.95f) : 0.0f;
	wears->shoes_silent = even(&seed) < 0.45f ? between(&seed, 0.05f, 1.0f) : 0.0f;
}

// From the room to the sensor's own directions (src/depth.h).
static Vec to_lens(const Scene *scene, Vec at)
{
	const float away = -at.z;
	const float above = at.y - scene->high;
	return vec(at.x, away * sinf(scene->down) + above * cosf(scene->down),
		away * cosf(scene->down) - above * sinf(scene->down));
}

// The same of a way, and back: it is a mirror.
static Vec way_to_lens(const Scene *scene, Vec way)
{
	return vec(way.x, way.y * cosf(scene->down) - way.z * sinf(scene->down), -way.z * cosf(scene->down) - way.y * sinf(scene->down));
}

Vec scene_up(const Scene *scene)
{
	return vec(0.0f, cosf(scene->down), -sinf(scene->down));
}

// The way a place of the picture looks, 1 long along the lens's axis.
static Vec looking(uint32_t place)
{
	Vec way;
	depth_place((float)(place % DEPTH_COLUMNS), (float)(place / DEPTH_COLUMNS), 1000.0f, &way.x, &way.y, &way.z);
	return way;
}

static void nearer(float *best, Vec *middle, float at, Vec centre)
{
	if (at > 0.0f && (*best == 0.0f || at < *best)) {
		*best = at;
		*middle = centre;
	}
}

// How many times `way` it is from 0 to where a cone's skin is first met, or 0 if it never is; and which way it faces.
//
// A point p is inside if the ball that has rolled a share t of the way reaches it for any t from 0 to 1. The best t for
// p is a fraction of two dot products, and putting it back in leaves a square equation in how far along the ray p is.
static float meet_cone(const Cone *cone, Vec way, Vec *skin)
{
	const Vec along = vec_sub(cone->to.at, cone->from.at);
	const float less = cone->from.r - cone->to.r;
	const float whole = vec_dot(along, along) - less * less;
	float best = 0.0f;
	Vec middle = cone->from.at;
	if (whole > 1e-8f) {
		const float e = vec_dot(way, along);
		const float q = -vec_dot(cone->from.at, along) - cone->from.r * less;
		const float a = vec_dot(way, way) - e * e / whole;
		const float b = vec_dot(way, cone->from.at) + e * q / whole;
		const float c = vec_dot(cone->from.at, cone->from.at) - cone->from.r * cone->from.r - q * q / whole;
		const float inside = b * b - a * c;
		if (inside > 0.0f && fabsf(a) > 1e-7f) {
			for (float end = -1.0f; end <= 1.0f; end += 2.0f) {
				const float at = (b + end * sqrtf(inside)) / a;
				const float t = (at * e + q) / whole;
				if (t >= 0.0f && t <= 1.0f)
					nearer(&best, &middle, at, vec_along(cone->from.at, along, t));
			}
		}
	}
	const Ball *const balls[] = { &cone->from, &cone->to };
	for (uint32_t i = 0; i < 2; i++) {
		const float a = vec_dot(way, way);
		const float b = vec_dot(way, balls[i]->at);
		const float inside = b * b - a * (vec_dot(balls[i]->at, balls[i]->at) - balls[i]->r * balls[i]->r);
		if (inside > 0.0f)
			nearer(&best, &middle, (b - sqrtf(inside)) / a, balls[i]->at);
	}
	if (best > 0.0f)
		*skin = vec_unit(vec_sub(vec_scale(way, best), middle), vec(0.0f, 0.0f, -1.0f));
	return best;
}

// The places of the picture that a ball may cover.
static void around(Ball ball, float low[2], float high[2])
{
	float column;
	float row;
	float edge;
	float unused;
	if (ball.at.z - ball.r < 0.1f || !depth_seen(ball.at.x, ball.at.y, ball.at.z, &column, &row))
		return;
	const float near = ball.at.z - ball.r;
	depth_seen(-ball.r, 0.0f, near, &edge, &unused);
	const float wide = edge - (DEPTH_COLUMNS - 1) / 2.0f + 1.5f + ball.r / near * 40.0f;
	low[0] = fminf(low[0], column - wide);
	low[1] = fminf(low[1], row - wide);
	high[0] = fmaxf(high[0], column + wide);
	high[1] = fmaxf(high[1], row + wide);
}

static uint32_t within(float at, uint32_t most)
{
	return at <= 0.0f ? 0 : at >= (float)most ? most : (uint32_t)at;
}

// Everybody as an eye sees them that stands `aside` from the lens, along x.
static void look_at_bodies(const Scene *scene, const Shape *shape, float aside, Sight *sight)
{
	memset(sight, 0, sizeof *sight);
	for (uint32_t i = 0; i < shape->count; i++) {
		Cone cone = shape->cones[i];
		cone.from.at = to_lens(scene, cone.from.at);
		cone.to.at = to_lens(scene, cone.to.at);
		cone.from.at.x -= aside;
		cone.to.at.x -= aside;
		float low[2] = { 1e9f, 1e9f };
		float high[2] = { -1e9f, -1e9f };
		around(cone.from, low, high);
		around(cone.to, low, high);
		if (high[0] < 0.0f || high[1] < 0.0f)
			continue;
		const uint32_t last_row = within(high[1] + 1.0f, DEPTH_ROWS - 1);
		const uint32_t last_column = within(high[0] + 1.0f, DEPTH_COLUMNS - 1);
		for (uint32_t row = within(low[1], DEPTH_ROWS - 1); row <= last_row; row++) {
			for (uint32_t column = within(low[0], DEPTH_COLUMNS - 1); column <= last_column; column++) {
				const uint32_t place = row * DEPTH_COLUMNS + column;
				const Vec way = looking(place);
				Vec skin = vec(0.0f, 0.0f, -1.0f);
				const float far = meet_cone(&cone, way, &skin);
				if (far <= 0.0f || (sight->far[place] > 0.0f && far >= sight->far[place]))
					continue;
				sight->far[place] = far;
				sight->square[place] = -vec_dot(skin, way) / vec_length(way);
				sight->thing[place] = (uint8_t)cone.thing;
			}
		}
	}
}

// Makes an egg that is where the lens has it a ball, and its way likewise.
static void stretch(const Scene *scene, Cone *cone)
{
	Vec round[3];
	for (uint32_t i = 0; i < 3; i++) {
		const Vec axis = vec(i == 0 ? 1.0f : 0.0f, i == 1 ? 1.0f : 0.0f, i == 2 ? 1.0f : 0.0f);
		round[i] = way_to_lens(scene, rounded(cone->round, way_to_lens(scene, axis)));
	}
	memcpy(cone->round, round, sizeof round);
	cone->from.at = rounded(round, cone->from.at);
	cone->to.at = rounded(round, cone->to.at);
}

// A quicker way to the same as meet_cone and look_at_bodies, for whoever is dressed in their own way: so many places at a time.
enum { LOT = 8 };

// Farther off than anything.
static const float NOWHERE = 1e9f;

// A cone as the lens has it, and what all the rays that may meet it have in common: see meet_cone.
typedef struct {
	Cone cone;
	Vec along;
	float over, less, q, c, from_c, to_c;
} Ready;

static Ready make_ready(const Cone *cone)
{
	Ready ready = { .cone = *cone, .along = vec_sub(cone->to.at, cone->from.at), .less = cone->from.r - cone->to.r };
	const float whole = vec_dot(ready.along, ready.along) - ready.less * ready.less;
	const float from = vec_dot(cone->from.at, cone->from.at) - cone->from.r * cone->from.r;
	ready.q = -vec_dot(cone->from.at, ready.along) - cone->from.r * ready.less;
	ready.over = whole > 1e-8f ? 1.0f / whole : 0.0f;
	// Without a way to roll, no ray is to meet it on the way.
	ready.c = whole > 1e-8f ? from - ready.q * ready.q * ready.over : NOWHERE;
	ready.from_c = from;
	ready.to_c = vec_dot(cone->to.at, cone->to.at) - cone->to.r * cone->to.r;
	return ready;
}

// Of so many places in a row, from `place` on: `way` is the first one's as the cone has it, and it goes on by `step`.
static void meet_lot(const Ready *ready, Vec way, Vec step, uint32_t place, uint8_t thing, Sight *sight)
{
	const Vec along = ready->along;
	const Vec from = ready->cone.from.at;
	const Vec to = ready->cone.to.at;
	const Vec *const round = ready->cone.round;
	const bool egg = ready->cone.egg;
	float *restrict const seen = &sight->far[place];
	float far[LOT], square[LOT];
	for (uint32_t i = 0; i < LOT; i++) {
		const float x = way.x + step.x * (float)(int32_t)i;
		const float y = way.y + step.y * (float)(int32_t)i;
		const float z = way.z + step.z * (float)(int32_t)i;
		const float e = x * along.x + y * along.y + z * along.z;
		const float ww = x * x + y * y + z * z;
		const float wf = x * from.x + y * from.y + z * from.z;
		const float wt = x * to.x + y * to.y + z * to.z;
		// The two places where it meets the cone, if the ball reaches them on its way.
		const float a = ww - e * e * ready->over;
		const float b = wf + e * ready->q * ready->over;
		const float inside = b * b - a * ready->c;
		const float root = sqrtf(fmaxf(inside, 0.0f));
		const float first = (b - root) / a;
		const float last = (b + root) / a;
		const float first_t = (first * e + ready->q) * ready->over;
		const float last_t = (last * e + ready->q) * ready->over;
		float best = NOWHERE;
		float t = 0.0f;
		const bool is_first = (inside > 0.0f) & (first > 0.0f) & (first_t >= 0.0f) & (first_t <= 1.0f);
		best = is_first ? first : best;
		t = is_first ? first_t : t;
		const bool is_last = (inside > 0.0f) & (last > 0.0f) & (last_t >= 0.0f) & (last_t <= 1.0f) & (last < best);
		best = is_last ? last : best;
		t = is_last ? last_t : t;
		// The balls at its two ends.
		const float in_from = wf * wf - ww * ready->from_c;
		const float at_from = (wf - sqrtf(fmaxf(in_from, 0.0f))) / ww;
		const bool is_from = (in_from > 0.0f) & (at_from > 0.0f) & (at_from < best);
		best = is_from ? at_from : best;
		t = is_from ? 0.0f : t;
		const float in_to = wt * wt - ww * ready->to_c;
		const float at_to = (wt - sqrtf(fmaxf(in_to, 0.0f))) / ww;
		const bool is_to = (in_to > 0.0f) & (at_to > 0.0f) & (at_to < best);
		best = is_to ? at_to : best;
		t = is_to ? 1.0f : t;
		far[i] = best;
		// The skin faces away from the middle of the ball that is met.
		const float out_x = x * best - from.x - along.x * t;
		const float out_y = y * best - from.y - along.y * t;
		const float out_z = z * best - from.z - along.z * t;
		const float toward = -(out_x * x + out_y * y + out_z * z);
		const float back_x = egg ? round[0].x * out_x + round[1].x * out_y + round[2].x * out_z : out_x;
		const float back_y = egg ? round[0].y * out_x + round[1].y * out_y + round[2].y * out_z : out_y;
		const float back_z = egg ? round[0].z * out_x + round[1].z * out_y + round[2].z * out_z : out_z;
		square[i] = toward / sqrtf(back_x * back_x + back_y * back_y + back_z * back_z + 1e-12f);
	}
	bool any = false;
	for (uint32_t i = 0; i < LOT; i++)
		any |= far[i] < seen[i];
	if (!any)
		return;
	for (uint32_t i = 0; i < LOT; i++) {
		if (far[i] >= seen[i])
			continue;
		const Vec look = looking(place + i);
		seen[i] = far[i];
		sight->square[place + i] = square[i] / vec_length(look);
		sight->thing[place + i] = thing;
	}
}

static void look_quickly(const Scene *scene, const Shape *shape, Sight *sight)
{
	for (uint32_t i = 0; i < shape->count; i++) {
		Cone cone = shape->cones[i];
		cone.from.at = to_lens(scene, cone.from.at);
		cone.to.at = to_lens(scene, cone.to.at);
		float low[2] = { 1e9f, 1e9f };
		float high[2] = { -1e9f, -1e9f };
		around(cone.from, low, high);
		around(cone.to, low, high);
		if (high[0] < 0.0f || high[1] < 0.0f || low[0] >= DEPTH_COLUMNS || low[1] >= DEPTH_ROWS)
			continue;
		if (cone.egg)
			stretch(scene, &cone);
		const uint8_t thing = cone.thing == OTHER || cone.thing == DARK ? (uint8_t)cone.thing : (uint8_t)(WORN + cone.wear);
		const Ready ready = make_ready(&cone);
		const uint32_t end_row = within(high[1] + 1.0f, DEPTH_ROWS - 1) + 1;
		const uint32_t end_column = within(high[0] + 1.0f, DEPTH_COLUMNS - 1) + 1;
		const uint32_t first_column = within(low[0], DEPTH_COLUMNS - 1) / LOT * LOT;
		const Vec step = vec_sub(looking(1), looking(0));
		for (uint32_t row = within(low[1], DEPTH_ROWS - 1); row < end_row; row++) {
			for (uint32_t column = first_column; column < end_column; column += LOT) {
				const uint32_t place = row * DEPTH_COLUMNS + column;
				const Vec way = looking(place);
				if (cone.egg)
					meet_lot(&ready, rounded(cone.round, way), rounded(cone.round, step), place, thing, sight);
				else
					meet_lot(&ready, way, step, place, thing, sight);
			}
		}
	}
}

// A corner of a piece of cloth: where the lens has it, and its place in the picture, with one over how far off it is.
typedef struct {
	Vec at;
	float column, row, over;
} Corner;

static void look_at_corners(const Corner *a, const Corner *b, const Corner *c, Thing thing, Sight *sight)
{
	if (a->over <= 0.0f || b->over <= 0.0f || c->over <= 0.0f)
		return;
	const float b_column = b->column - a->column;
	const float b_row = b->row - a->row;
	const float c_column = c->column - a->column;
	const float c_row = c->row - a->row;
	const float whole = b_column * c_row - c_column * b_row;
	const uint32_t first_row = within(ceilf(fminf(a->row, fminf(b->row, c->row))), DEPTH_ROWS);
	const uint32_t first_column = within(ceilf(fminf(a->column, fminf(b->column, c->column))), DEPTH_COLUMNS);
	const uint32_t end_row = within(floorf(fmaxf(a->row, fmaxf(b->row, c->row))) + 1.0f, DEPTH_ROWS);
	const uint32_t end_column = within(floorf(fmaxf(a->column, fmaxf(b->column, c->column))) + 1.0f, DEPTH_COLUMNS);
	if (fabsf(whole) < 1e-6f || first_row >= end_row || first_column >= end_column)
		return;
	const Vec out = vec_cross(vec_sub(b->at, a->at), vec_sub(c->at, a->at));
	const float square = fabsf(vec_dot(out, a->at)) / (vec_length(out) * vec_length(a->at) + 1e-9f);
	const float once = 1.0f / whole;
	for (uint32_t row = first_row; row < end_row; row++) {
		for (uint32_t column = first_column; column < end_column; column++) {
			const float x = (float)column - a->column;
			const float y = (float)row - a->row;
			const float to_b = (x * c_row - c_column * y) * once;
			const float to_c = (b_column * y - x * b_row) * once;
			if (to_b < 0.0f || to_c < 0.0f || to_b + to_c > 1.0f)
				continue;
			const float over = a->over + (b->over - a->over) * to_b + (c->over - a->over) * to_c;
			const uint32_t place = row * DEPTH_COLUMNS + column;
			if (over * sight->far[place] <= 1.0f)
				continue;
			sight->far[place] = 1.0f / over;
			sight->square[place] = square;
			sight->thing[place] = (uint8_t)thing;
		}
	}
}

// What hangs on them, before or behind what is seen already.
static void look_at_clothes(const Scene *scene, const Wardrobe *wardrobe, Sight *sight)
{
	for (uint32_t i = 0; i < wardrobe->count; i++) {
		const Cloth *const cloth = &wardrobe->cloths[i];
		const uint32_t across = cloth->open ? THREADS - 1 : THREADS;
		Corner corners[RINGS_MAX][THREADS];
		for (uint32_t k = 0; k < cloth->rings; k++) {
			for (uint32_t j = 0; j < THREADS; j++) {
				Corner *const corner = &corners[k][j];
				const Vec at = to_lens(scene, thread_at(&cloth->at[k], j));
				corner->at = at;
				corner->over = at.z > 0.2f && depth_seen(at.x, at.y, at.z, &corner->column, &corner->row) ? 1.0f / at.z : 0.0f;
			}
		}
		for (uint32_t k = 0; k + 1 < cloth->rings; k++) {
			for (uint32_t j = 0; j < across; j++) {
				const uint32_t next = (j + 1) % THREADS;
				look_at_corners(&corners[k][j], &corners[k][next], &corners[k + 1][j], cloth->thing, sight);
				look_at_corners(&corners[k + 1][next], &corners[k][next], &corners[k + 1][j], cloth->thing, sight);
			}
		}
	}
}

// Folds too narrow for the threads to make: waves across whatever hangs, down it above all.
static void add_folds(float high, uint32_t *seed, Sight *sight)
{
	enum { WAVES = 3 };
	float x[WAVES];
	float y[WAVES];
	float from[WAVES];
	for (uint32_t i = 0; i < WAVES; i++) {
		const float each = TAU / between(seed, 0.05f, 0.20f);
		const float leans = 0.45f * bell(seed);
		x[i] = each * cosf(leans);
		y[i] = each * sinf(leans);
		from[i] = between(seed, 0.0f, TAU);
	}
	for (uint32_t place = 0; place < PLACES; place++) {
		if (sight->thing[place] < HANGS)
			continue;
		const float far = sight->far[place];
		const Vec at = vec_scale(looking(place), far);
		float wave = 0.0f;
		for (uint32_t i = 0; i < WAVES; i++)
			wave += sinf(at.x * x[i] + at.y * y[i] + from[i]);
		sight->far[place] = far + 0.3f * high * wave;
	}
}

// Where a ray enters a box, its sides along x, y and z; 0 if it doesn't.
static float meet_box(Vec from, Vec way, Vec low, Vec high)
{
	const float starts[3] = { from.x, from.y, from.z };
	const float ways[3] = { way.x, way.y, way.z };
	const float lows[3] = { low.x, low.y, low.z };
	const float highs[3] = { high.x, high.y, high.z };
	float enters = 0.0f;
	float leaves = 1e9f;
	for (uint32_t i = 0; i < 3; i++) {
		if (fabsf(ways[i]) < 1e-6f) {
			if (starts[i] < lows[i] || starts[i] > highs[i])
				return 0.0f;
			continue;
		}
		const float a = (lows[i] - starts[i]) / ways[i];
		const float b = (highs[i] - starts[i]) / ways[i];
		enters = fmaxf(enters, fminf(a, b));
		leaves = fminf(leaves, fmaxf(a, b));
	}
	return enters > 0.0f && enters < leaves ? enters : 0.0f;
}

// The floor, the wall and what stands there.
static void add_room(const Scene *scene, Sight *sight)
{
	const Vec up = scene_up(scene);
	const Vec ahead = vec(0.0f, sinf(scene->down), cosf(scene->down));
	const Vec eye = vec(0.0f, scene->high, 0.0f);
	for (uint32_t place = 0; place < PLACES; place++) {
		const Vec look = looking(place);
		// In the room: to the player's right, up, and away from the sensor.
		const Vec way = vec(look.x, vec_dot(look, up), vec_dot(look, ahead));
		float far = 0.0f;
		float square = 1.0f;
		Vec unused = eye;
		if (way.y < -1e-4f)
			nearer(&far, &unused, -eye.y / way.y, eye);
		if (far > 0.0f)
			square = -way.y / vec_length(way);
		const float before = far;
		if (way.z > 1e-4f)
			nearer(&far, &unused, scene->wall / way.z, eye);
		if (scene->sofa) {
			nearer(&far, &unused, meet_box(eye, way, vec(-1.0f, 0.0f, scene->wall - 0.95f), vec(1.0f, 0.42f, scene->wall)), eye);
			nearer(&far, &unused, meet_box(eye, way, vec(-1.0f, 0.0f, scene->wall - 0.30f), vec(1.0f, 0.85f, scene->wall)), eye);
		}
		for (uint32_t i = 0; i < scene->boxes; i++)
			nearer(&far, &unused, meet_box(eye, way, scene->box[i].low, scene->box[i].high), eye);
		if (far != before)
			square = 1.0f;
		if (far <= 0.0f || (sight->far[place] > 0.0f && sight->far[place] <= far))
			continue;
		sight->far[place] = far;
		sight->square[place] = square;
		sight->thing[place] = ROOM;
	}
}

// Whether somebody stands between the sensor's light and what the lens sees there.
static bool in_shadow(const Sight *light, uint32_t place, float far)
{
	const Vec at = vec_scale(looking(place), far);
	float column;
	float row;
	if (!depth_seen(at.x - LIGHT, at.y, at.z, &column, &row) || column < 0.0f || row < 0.0f || column > DEPTH_COLUMNS - 1 ||
		row > DEPTH_ROWS - 1)
		return false;
	const float lit = light->far[(uint32_t)(row + 0.5f) * DEPTH_COLUMNS + (uint32_t)(column + 0.5f)];
	return lit > 0.0f && lit < far - 0.05f;
}

// What the sensor would say of something so far away: its own steps, a little off, turned back into millimetres.
static uint16_t in_steps(const DepthTable *table, float far, float off)
{
	const float raw = 2842.5f * (atanf(far / 0.1236f) - 1.1863f) + off;
	return raw < 0.0f || raw >= DEPTH_RAWS ? 0 : table->mm[(uint32_t)(raw + 0.5f)];
}

// The room as the lens sees it with nobody there, which stays the same for as long as nothing in it is moved.
static const Sight *room_seen(const Scene *scene)
{
	static Sight room;
	static Scene of;
	static bool known;
	Scene now = { .high = scene->high, .down = scene->down, .wall = scene->wall, .sofa = scene->sofa, .boxes = scene->boxes };
	memcpy(now.box, scene->box, sizeof now.box);
	bool same = known && of.high == now.high && of.down == now.down && of.wall == now.wall && of.sofa == now.sofa && of.boxes == now.boxes;
	for (uint32_t i = 0; i < now.boxes && same; i++) {
		const Vec low = vec_sub(of.box[i].low, now.box[i].low);
		const Vec high = vec_sub(of.box[i].high, now.box[i].high);
		same = vec_dot(low, low) + vec_dot(high, high) == 0.0f;
	}
	if (!same) {
		memset(&room, 0, sizeof room);
		add_room(&now, &room);
		of = now;
		known = true;
	}
	return &room;
}

// How far off whatever is nearest is that the light sees in each column of its own, of what the lens sees in a row of its places. Two
// pieces of the same thing have no gap between them.
static void find_lit(const float far[DEPTH_COLUMNS], float lit[DEPTH_COLUMNS])
{
	int32_t before = 0;
	for (uint32_t column = 0; column < DEPTH_COLUMNS; column++)
		lit[column] = NOWHERE;
	for (uint32_t column = 0; column < DEPTH_COLUMNS; column++) {
		if (far[column] <= 0.0f)
			continue;
		const int32_t at = (int32_t)((float)column + LIGHT * DEPTH_FOCAL / far[column] + 1000.5f) - 1000;
		const bool goes_on = column > 0 && fabsf(far[column] - far[column - 1]) < 0.04f && at > before;
		for (int32_t to = goes_on ? before + 1 : at; to <= at; to++) {
			if (to >= 0 && to < DEPTH_COLUMNS)
				lit[to] = fminf(lit[to], far[column]);
		}
		before = at;
	}
}

static uint64_t many_bits(uint64_t *state)
{
	*state += 0x9E3779B97F4A7C15u;
	uint64_t bits = *state;
	bits = (bits ^ bits >> 30) * 0xBF58476D1CE4E5B9u;
	bits = (bits ^ bits >> 27) * 0x94D049BB133111EBu;
	return bits ^ bits >> 31;
}

// Of how much of each thing the sensor says nothing, in patches that lie otherwise in every picture.
typedef struct {
	float share[THINGS];
	float x[2], y[2], from[2];
} Silence;

static Silence silence_of(const Scene *scene, uint32_t *seed)
{
	const SceneClothes *const wears = &scene->wears;
	Silence silence = { .share = { [DARK] = 1.0f, [WORN + HAIRS] = wears->hair_silent, [WORN + SHIRT] = wears->top_silent,
		[WORN + TROUSERS] = wears->below_silent, [WORN + SHOES] = wears->shoes_silent, [HANGS + SHIRT] = wears->top_silent,
		[HANGS + TROUSERS] = wears->below_silent } };
	for (uint32_t i = 0; i < 2; i++) {
		silence.x[i] = between(seed, 0.2f, 0.9f);
		silence.y[i] = between(seed, -0.9f, 0.9f);
		silence.from[i] = between(seed, 0.0f, TAU);
	}
	return silence;
}

// How likely it is that the sensor says nothing of a place: it has the least to say of what it sees from the side.
static float silent_at(const Silence *silence, uint8_t thing, float square, uint32_t place)
{
	const float share = silence->share[thing];
	if (share <= 0.0f || share >= 1.0f)
		return share;
	const float column = (float)(place % DEPTH_COLUMNS);
	const float row = (float)(place / DEPTH_COLUMNS);
	const float patch = sinf(column * silence->x[0] + row * silence->y[0] + silence->from[0]) +
		sinf(column * silence->x[1] - row * silence->y[1] + silence->from[1]);
	return share + share * (1.0f - share) * (1.2f * patch + 1.5f * (0.7f - square));
}

// What the sensor says of what the lens sees, as scene_see has it, but for how the dice fall.
static void say_quickly(const Scene *scene, const Sight *lens, uint32_t *patches, uint16_t mm[PLACES], bool *player)
{
	static DepthTable table;
	static float bells[256];
	if (!table.mm[1000]) {
		depth_table_usual(&table);
		for (uint32_t i = 0; i < 256; i++) {
			const float share = ((float)i + 0.5f) / 256.0f;
			bells[i] = 0.6f * logf(share / (1.0f - share));
		}
	}
	static bool shaded[PLACES];
	for (uint32_t row = 0; row < DEPTH_ROWS && scene->troubles; row++) {
		float lit[DEPTH_COLUMNS];
		const float *const far = &lens->far[row * DEPTH_COLUMNS];
		find_lit(far, lit);
		for (uint32_t column = 0; column < DEPTH_COLUMNS; column++) {
			const float at = far[column] > 0.0f ? (float)column + LIGHT * DEPTH_FOCAL / far[column] + 0.5f : -1.0f;
			shaded[row * DEPTH_COLUMNS + column] = at >= 0.0f && lit[(uint32_t)at] < far[column] - 0.05f;
		}
	}
	const Silence silence = silence_of(scene, patches);
	uint64_t state = (uint64_t)scene->seed * 0x2545F4914F6CDD1Du + 1;
	for (uint32_t place = 0; place < PLACES; place++) {
		uint32_t from = place;
		bool nothing = lens->far[place] <= 0.0f;
		float off = 0.0f;
		if (scene->troubles) {
			const uint64_t bits = many_bits(&state);
			const uint32_t column = place % DEPTH_COLUMNS;
			const uint32_t row = place / DEPTH_COLUMNS;
			const uint32_t aside = (uint32_t)(bits & 0xFF) * 3 >> 8;
			const uint32_t over = (uint32_t)(bits >> 8 & 0xFF) * 3 >> 8;
			const uint32_t other_column = column + aside < 1 ? 0 : column + aside > DEPTH_COLUMNS ? DEPTH_COLUMNS - 1 : column + aside - 1;
			const uint32_t other_row = row + over < 1 ? 0 : row + over > DEPTH_ROWS ? DEPTH_ROWS - 1 : row + over - 1;
			const uint32_t other = other_row * DEPTH_COLUMNS + other_column;
			const float first = (float)(bits >> 16 & 0x3FF) / 1024.0f;
			const float next = (float)(bits >> 26 & 0x3FF) / 1024.0f;
			const float last = (float)(bits >> 36 & 0x3FF) / 1024.0f;
			if (fabsf(lens->far[other] - lens->far[place]) > 0.06f) {
				if (first < 0.35f)
					from = other;
				nothing = nothing || next < 0.12f;
			}
			nothing = nothing || lens->far[from] <= 0.0f || (bits >> 46 & 0xFF) < 2 || (lens->square[from] < 0.17f && last < 0.6f) ||
				last < silent_at(&silence, lens->thing[from], lens->square[from], from) || shaded[from];
			off = 0.45f * bells[bits >> 56];
		}
		nothing = nothing || lens->thing[from] == DARK || (scene->reaches > 0.0f && lens->far[from] > scene->reaches);
		if (!nothing) {
			// in_steps, by the first terms of what atanf is of large numbers.
			const float u = 0.1236f / lens->far[from];
			const float raw = 2842.5f * (0.25f * TAU - 1.1863f - u * (1.0f - u * u * (1.0f / 3.0f - 0.2f * u * u))) + off;
			mm[place] = raw < 0.0f || raw >= DEPTH_RAWS ? 0 : table.mm[(uint32_t)(raw + 0.5f)];
		} else {
			mm[place] = 0;
		}
		if (player)
			player[place] = mm[place] != 0 && lens->thing[from] >= BODY;
	}
}

// Whoever is dressed in their own way, and the room they are in.
static void see_dressed(const Scene *scene, const Skeleton *placed, uint16_t mm[PLACES], bool *player)
{
	static Shape shape;
	static Wardrobe wardrobe;
	static Sight lens;
	uint32_t crumpled = scene->seed * 2246822519u + 7;
	shape.count = 0;
	wardrobe.count = 0;
	if (!scene->nobody) {
		const Girth girth = girth_of(scene);
		Parts parts;
		shape_person(scene, placed, &girth, &shape, &parts);
		hang_clothes(scene, placed, &girth, &shape, &parts, &crumpled, &wardrobe);
	}
	if (scene->other)
		shape_body(scene, scene->other, true, &shape);
	for (uint32_t place = 0; place < PLACES; place++)
		lens.far[place] = NOWHERE;
	memset(lens.thing, NOTHING, sizeof lens.thing);
	look_quickly(scene, &shape, &lens);
	look_at_clothes(scene, &wardrobe, &lens);
	if (wardrobe.count)
		add_folds(scene->wears.folds, &crumpled, &lens);
	const Sight *const room = room_seen(scene);
	for (uint32_t place = 0; place < PLACES; place++) {
		const bool there = room->far[place] > 0.0f && room->far[place] < lens.far[place];
		lens.square[place] = there ? room->square[place] : lens.square[place];
		lens.thing[place] = there ? ROOM : lens.thing[place];
		lens.far[place] = there ? room->far[place] : lens.far[place] < NOWHERE ? lens.far[place] : 0.0f;
	}
	say_quickly(scene, &lens, &crumpled, mm, player);
}

void scene_see(const Scene *scene, const Skeleton *placed, uint16_t mm[PLACES], bool *player)
{
	if (scene->own) {
		see_dressed(scene, placed, mm, player);
		return;
	}
	static Shape shape;
	static Sight lens;
	static Sight light;
	static DepthTable table;
	depth_table_usual(&table);
	shape.count = 0;
	if (!scene->nobody)
		shape_body(scene, placed, false, &shape);
	if (scene->other)
		shape_body(scene, scene->other, true, &shape);
	look_at_bodies(scene, &shape, 0.0f, &lens);
	if (scene->troubles)
		look_at_bodies(scene, &shape, LIGHT, &light);
	add_room(scene, &lens);
	uint32_t seed = scene->seed * 2654435761u + 1;
	for (uint32_t place = 0; place < PLACES; place++) {
		uint32_t from = place;
		bool nothing = lens.far[place] <= 0.0f;
		float off = 0.0f;
		if (scene->troubles) {
			// Beside an edge the sensor may as well say what is on its other side.
			const uint32_t column = place % DEPTH_COLUMNS;
			const uint32_t row = place / DEPTH_COLUMNS;
			const uint32_t other_column = within((float)column + (float)(roll(&seed) % 3) - 1.0f, DEPTH_COLUMNS - 1);
			const uint32_t other_row = within((float)row + (float)(roll(&seed) % 3) - 1.0f, DEPTH_ROWS - 1);
			const uint32_t other = other_row * DEPTH_COLUMNS + other_column;
			if (fabsf(lens.far[other] - lens.far[place]) > 0.06f) {
				if (even(&seed) < 0.35f)
					from = other;
				nothing = nothing || even(&seed) < 0.12f;
			}
			nothing = nothing || lens.far[from] <= 0.0f || even(&seed) < 0.01f ||
				(lens.square[from] < 0.17f && even(&seed) < 0.6f) || (lens.thing[from] == HAIR && even(&seed) < 0.5f) ||
				in_shadow(&light, from, lens.far[from]);
			off = 0.45f * bell(&seed);
		}
		nothing = nothing || lens.thing[from] == DARK || (scene->reaches > 0.0f && lens.far[from] > scene->reaches);
		mm[place] = nothing ? 0 : in_steps(&table, lens.far[from], off);
		if (player)
			player[place] = mm[place] != 0 && lens.thing[from] >= BODY;
		if (scene->other_shown)
			scene->other_shown[place] = mm[place] != 0 && lens.thing[from] == OTHER;
	}
}

// In colours -----------------------------------------------------------------------------------------------------------

enum {
	LOOK_COLUMNS = COLOUR_WIDTH / 2,
	LOOK_ROWS = COLOUR_HEIGHT / 2,
};

// Red, green and blue, in shares of the brightest.
typedef struct {
	float part[3];
} Paint;

// How the colour lens looks: the way of each of its columns and rows, x and y to 1 along its axis; and how far from the
// depth camera's lens it stands, along x.
typedef struct {
	uint32_t columns, rows;
	float x[LOOK_COLUMNS];
	float y[LOOK_ROWS];
	float aside;
} Looks;

// Whatever is in the room is of a colour between these two: greens, or beiges.
static const Paint GREENS[2] = { { { 0.15f, 0.42f, 0.18f } }, { { 0.33f, 0.72f, 0.37f } } };
static const Paint BEIGES[2] = { { { 0.44f, 0.38f, 0.30f } }, { { 0.80f, 0.75f, 0.66f } } };

void scene_eye_usual(SceneEye *eye)
{
	*eye = (SceneEye){ .light = 1.0f, .grain = 0.01f, .lamp = { 0.9f, 2.3f, -0.8f }, .wall = WALL_CHEQUERED, .seed = 1 };
	colour_lens_usual(&eye->lens);
}

// The other way round from colour_seen: which way a place of the colour picture looks.
static void set_looks(const ColourLens *lens, bool quick, Looks *looks)
{
	const uint32_t each = quick ? 4 : 2;
	looks->columns = COLOUR_WIDTH / each;
	looks->rows = COLOUR_HEIGHT / each;
	float unused;
	for (uint32_t i = 0; i < looks->columns; i++) {
		const float at = (float)(i * each) + (float)(each - 1) / 2.0f;
		const float across = lens->mirrored ? (COLOUR_WIDTH - 1) - at : at;
		const float column = (across - (COLOUR_WIDTH - 1) / 2.0f - lens->aside) / (4.0f * lens->size) + (DEPTH_COLUMNS - 1) / 2.0f;
		depth_place(column, 0.0f, 1000.0f, &looks->x[i], &unused, &unused);
	}
	for (uint32_t i = 0; i < looks->rows; i++) {
		const float at = (float)(i * each) + (float)(each - 1) / 2.0f;
		const float row = (at - (COLOUR_HEIGHT - 1) / 2.0f - lens->down) / (4.0f * lens->size) + (DEPTH_ROWS - 1) / 2.0f;
		depth_place(0.0f, row, 1000.0f, &unused, &looks->y[i], &unused);
	}
	depth_place((DEPTH_COLUMNS - 1) / 2.0f + lens->near / (4.0f * lens->size), 0.0f, 1000.0f, &looks->aside, &unused, &unused);
}

static Paint mixed(Paint from, Paint to, float share)
{
	Paint paint;
	for (uint32_t i = 0; i < 3; i++)
		paint.part[i] = from.part[i] + (to.part[i] - from.part[i]) * share;
	return paint;
}

// A colour of the room's: its darkest at 0, its lightest at 1.
static Paint room_paint(const SceneEye *eye, float light)
{
	const Paint *const two = eye->dress == DRESS_TOLD_APART ? GREENS : BEIGES;
	return mixed(two[0], two[1], light);
}

static Paint wall_paint(const SceneEye *eye, float x, float y)
{
	if (eye->wall == WALL_CHEQUERED)
		return room_paint(eye, ((int)floorf(x / 0.25f) + (int)floorf(y / 0.25f)) % 2 ? 1.0f : 0.0f);
	if (eye->wall == WALL_BOOKS) {
		// Every 4 cm another book, on boards a foot apart.
		const float shelf = y / 0.32f;
		uint32_t seed = (uint32_t)((int)floorf(shelf) * 7919 + (int)floorf(x / 0.04f) * 104729 + 1);
		(void)roll(&seed);
		(void)roll(&seed);
		return room_paint(eye, shelf - floorf(shelf) < 0.08f ? 0.0f : 1.4f * even(&seed) - 0.2f);
	}
	return room_paint(eye, 1.0f);
}

// What of the room a look from `from` meets, seen as the room has it: its paint, and how far that is.
static float meet_room(const Scene *scene, const SceneEye *eye, Vec from, Vec way, Paint *paint)
{
	float far = 0.0f;
	Vec unused = from;
	if (way.y < -1e-4f) {
		nearer(&far, &unused, -from.y / way.y, from);
		*paint = room_paint(eye, 0.25f);
	}
	const float before = far;
	if (way.z > 1e-4f)
		nearer(&far, &unused, scene->wall / way.z, from);
	if (far != before)
		*paint = wall_paint(eye, from.x + way.x * far, from.y + way.y * far);
	if (scene->sofa) {
		const float bare = far;
		nearer(&far, &unused, meet_box(from, way, vec(-1.0f, 0.0f, scene->wall - 0.95f), vec(1.0f, 0.42f, scene->wall)), from);
		nearer(&far, &unused, meet_box(from, way, vec(-1.0f, 0.0f, scene->wall - 0.30f), vec(1.0f, 0.85f, scene->wall)), from);
		if (far != bare)
			*paint = room_paint(eye, 0.6f);
	}
	for (uint32_t i = 0; i < scene->boxes; i++) {
		const float bare = far;
		nearer(&far, &unused, meet_box(from, way, scene->box[i].low, scene->box[i].high), from);
		if (far != bare)
			*paint = room_paint(eye, 0.15f * (float)(i % 6));
	}
	return far;
}

// What somebody wears where a look meets them, at `at` as the lens has it.
static Paint worn(const Scene *scene, const Skeleton *placed, const SceneEye *eye, const Cone *cone, Vec at)
{
	static const Paint skin = { { 0.72f, 0.50f, 0.40f } };
	static const Paint hair = { { 0.17f, 0.11f, 0.09f } };
	static const Paint clothes[DRESSES][3] = {
		[DRESS_TOLD_APART] = { { { 0.76f, 0.13f, 0.13f } }, { { 0.12f, 0.15f, 0.36f } }, { { 0.86f, 0.86f, 0.86f } } },
		[DRESS_GREY] = { { { 0.45f, 0.46f, 0.48f } }, { { 0.20f, 0.26f, 0.40f } }, { { 0.70f, 0.70f, 0.70f } } },
		[DRESS_LIGHT] = { { { 0.85f, 0.84f, 0.82f } }, { { 0.62f, 0.56f, 0.46f } }, { { 0.80f, 0.80f, 0.80f } } },
		[DRESS_BLACK] = { { { 0.07f, 0.07f, 0.08f } }, { { 0.06f, 0.06f, 0.07f } }, { { 0.10f, 0.10f, 0.10f } } },
	};
	static const Paint right_side = { { 0.14f, 0.24f, 0.78f } };
	if (cone->thing == OTHER)
		return room_paint(eye, 0.2f * (float)cone->wear);
	if (cone->thing == DARK)
		return (Paint){ { 0.04f, 0.04f, 0.04f } };
	if (cone->wear == SKIN || cone->wear == HAIRS)
		return cone->wear == SKIN ? skin : hair;
	const Paint *const cloth = &clothes[eye->dress][cone->wear - SHIRT];
	if (cone->wear != SHIRT || eye->dress != DRESS_TOLD_APART)
		return *cloth;
	const Vec chest = to_lens(scene, placed->chest_at);
	const Vec right = vec_sub(to_lens(scene, vec_along(placed->chest_at, placed->chest.right, 1.0f)), chest);
	return vec_dot(vec_sub(at, chest), right) > 0.0f ? right_side : *cloth;
}

// Makes from and to take in all looks between two of their slopes; what lies beyond the picture reaches to its edge.
static void looks_between(const float *looks, uint32_t count, float least, float most, uint32_t *from, uint32_t *to)
{
	const float first = looks[0];
	const float last = looks[count - 1];
	least = fminf(least, fmaxf(first, last));
	most = fmaxf(most, fminf(first, last));
	for (uint32_t i = 0; i < count; i++) {
		if (looks[i] < least || looks[i] > most)
			continue;
		*from = i < *from ? i : *from;
		*to = i > *to ? i : *to;
	}
}

// The looks that a ball may be met by, from the first to the last.
static void looks_around(const Looks *looks, Ball ball, uint32_t from[2], uint32_t to[2])
{
	const float near = fmaxf(ball.at.z - ball.r, 0.1f);
	const float x[2] = { fminf(ball.at.x - ball.r, (ball.at.x - ball.r) / ball.at.z * near) / near,
		fmaxf(ball.at.x + ball.r, (ball.at.x + ball.r) / ball.at.z * near) / near };
	const float y[2] = { fminf(ball.at.y - ball.r, (ball.at.y - ball.r) / ball.at.z * near) / near,
		fmaxf(ball.at.y + ball.r, (ball.at.y + ball.r) / ball.at.z * near) / near };
	looks_between(looks->x, looks->columns, x[0], x[1], &from[0], &to[0]);
	looks_between(looks->y, looks->rows, y[0], y[1], &from[1], &to[1]);
}

// Darkens what the lamp doesn't reach of the room.
static void shade_room(const Scene *scene, const Shape *shape, const SceneEye *eye, const Looks *looks, const float *far,
	Paint *seen)
{
	static Cone cones[CONES_MAX];
	const Vec lamp = to_lens(scene, eye->lamp);
	// Everybody within one ball, as the lamp sees them.
	Vec middle = vec(0.0f, 0.0f, 0.0f);
	for (uint32_t i = 0; i < shape->count; i++) {
		cones[i] = shape->cones[i];
		cones[i].from.at = vec_sub(to_lens(scene, cones[i].from.at), lamp);
		cones[i].to.at = vec_sub(to_lens(scene, cones[i].to.at), lamp);
		middle = vec_along(middle, vec_add(cones[i].from.at, cones[i].to.at), 0.5f / (float)shape->count);
	}
	float reach = 0.0f;
	for (uint32_t i = 0; i < shape->count; i++)
		reach = fmaxf(reach, fmaxf(vec_length(vec_sub(cones[i].from.at, middle)) + cones[i].from.r,
			vec_length(vec_sub(cones[i].to.at, middle)) + cones[i].to.r));
	for (uint32_t row = 0; row < looks->rows; row++) {
		for (uint32_t column = 0; column < looks->columns; column++) {
			const uint32_t at = row * looks->columns + column;
			const Vec there = vec(looks->x[column] * far[at] + looks->aside, looks->y[row] * far[at], far[at]);
			const Vec way = vec_sub(there, lamp);
			const float along = vec_dot(way, middle) / vec_dot(way, way);
			if (far[at] <= 0.0f || along <= 0.0f || vec_length(vec_sub(vec_scale(way, along), middle)) > reach)
				continue;
			bool dark = false;
			for (uint32_t i = 0; i < shape->count && !dark; i++) {
				Vec unused;
				const float meets = meet_cone(&cones[i], way, &unused);
				dark = meets > 0.0f && meets < 0.97f;
			}
			for (uint32_t k = 0; k < 3 && dark; k++)
				seen[at].part[k] *= 1.0f - eye->shade;
		}
	}
}

void scene_colours(const Scene *scene, const Skeleton *placed, const SceneEye *eye, bool quick, uint8_t picture[COLOUR_BYTES])
{
	static Shape shape;
	static Looks looks;
	static float far[LOOK_ROWS * LOOK_COLUMNS];
	static Paint seen[LOOK_ROWS * LOOK_COLUMNS];
	set_looks(&eye->lens, quick, &looks);
	const Vec up = scene_up(scene);
	const Vec ahead = vec(0.0f, sinf(scene->down), cosf(scene->down));
	const Vec stands = vec(looks.aside, scene->high, 0.0f);
	for (uint32_t row = 0; row < looks.rows; row++) {
		for (uint32_t column = 0; column < looks.columns; column++) {
			const Vec look = vec(looks.x[column], looks.y[row], 1.0f);
			const Vec way = vec(look.x, vec_dot(look, up), vec_dot(look, ahead));
			const uint32_t at = row * looks.columns + column;
			seen[at] = (Paint){ { 0.0f, 0.0f, 0.0f } };
			far[at] = meet_room(scene, eye, stands, way, &seen[at]);
		}
	}
	shape.count = 0;
	if (!scene->nobody)
		shape_body(scene, placed, false, &shape);
	if (scene->other)
		shape_body(scene, scene->other, true, &shape);
	if (eye->shade > 0.0f && shape.count)
		shade_room(scene, &shape, eye, &looks, far, seen);
	for (uint32_t i = 0; i < shape.count; i++) {
		Cone cone = shape.cones[i];
		cone.from.at = to_lens(scene, cone.from.at);
		cone.to.at = to_lens(scene, cone.to.at);
		cone.from.at.x -= looks.aside;
		cone.to.at.x -= looks.aside;
		if (cone.from.at.z < cone.from.r + 0.1f || cone.to.at.z < cone.to.r + 0.1f)
			continue;
		uint32_t from[2] = { looks.columns, looks.rows };
		uint32_t to[2] = { 0, 0 };
		looks_around(&looks, cone.from, from, to);
		looks_around(&looks, cone.to, from, to);
		for (uint32_t row = from[1]; row <= to[1]; row++) {
			for (uint32_t column = from[0]; column <= to[0]; column++) {
				const uint32_t at = row * looks.columns + column;
				const Vec way = vec(looks.x[column], looks.y[row], 1.0f);
				Vec skin = vec(0.0f, 0.0f, -1.0f);
				const float there = meet_cone(&cone, way, &skin);
				if (there <= 0.0f || (far[at] > 0.0f && there >= far[at]))
					continue;
				far[at] = there;
				const Vec met = vec(way.x * there + looks.aside, way.y * there, there);
				const float light = 0.70f - 0.30f * vec_dot(skin, way) / vec_length(way);
				const Paint paint = worn(scene, placed, eye, &cone, met);
				for (uint32_t k = 0; k < 3; k++)
					seen[at].part[k] = paint.part[k] * light;
			}
		}
	}
	// Behind which glass each place of a square of four lies.
	static const uint8_t glass[2][2] = { { 1, 0 }, { 2, 1 } };
	const float parts[3] = { 255.0f * eye->light * (1.0f + eye->warm), 255.0f * eye->light,
		255.0f * eye->light * (1.0f - eye->warm) };
	const uint32_t each = quick ? 4 : 2;
	uint32_t seed = eye->seed * 2654435761u + 1;
	for (uint32_t row = 0; row < COLOUR_HEIGHT; row++) {
		const Paint *const line = &seen[row / each * looks.columns];
		for (uint32_t column = 0; column < COLOUR_WIDTH; column++) {
			const uint32_t part = glass[row % 2][(column + eye->swapped) % 2];
			const float grain = eye->grain > 0.0f ? 255.0f * eye->grain * bell(&seed) : 0.0f;
			const float value = line[column / each].part[part] * parts[part] + grain + 0.5f;
			picture[row * COLOUR_WIDTH + column] = value <= 0.0f ? 0 : value >= 255.0f ? 255 : (uint8_t)value;
		}
	}
}
