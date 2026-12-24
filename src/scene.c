#include "scene.h"

#include <math.h>
#include <string.h>

enum {
	PLACES = DEPTH_ROWS * DEPTH_COLUMNS,
	CONES_MAX = 96,
	JOINTS = 23,
};

// From BODY on it is the player.
typedef enum { NOTHING, ROOM, OTHER, BODY, HAIR, DARK } Thing;

typedef struct {
	Vec at;
	float r;
} Ball;

// What a ball leaves behind that is rolled from one place to another while its size changes.
typedef struct {
	Ball from, to;
	Thing thing;
} Cone;

typedef struct {
	Cone cones[CONES_MAX];
	uint32_t count;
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
	placed->skull = hung(placed->neck, figure->neck, figure->skull, 1.0f);
	for (int side = LEFT; side <= RIGHT; side++) {
		placed->shoulder[side] = hung(placed->chest_at, figure->chest_at, figure->shoulder[side], 1.0f);
		placed->elbow[side] = hung(placed->shoulder[side], figure->shoulder[side], figure->elbow[side], scene->arms);
		placed->wrist[side] = hung(placed->elbow[side], figure->elbow[side], figure->wrist[side], scene->arms);
		placed->hand[side] = hung(placed->wrist[side], figure->wrist[side], figure->hand[side], 1.0f);
		placed->hip[side] = hung(placed->hips_at, figure->hips_at, figure->hip[side], 1.0f);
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
		shape->cones[shape->count++] = (Cone){ from, to, thing };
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
static void shape_limbs(Shape *shape, const Skeleton *skeleton, float thick, int side, Thing arm, Thing thigh, Thing leg)
{
	const Vec shoulder = skeleton->shoulder[side];
	const Vec elbow = skeleton->elbow[side];
	const Vec wrist = skeleton->wrist[side];
	const Vec hand = skeleton->hand[side];
	join(shape, (Ball){ shoulder, 0.060f * thick }, (Ball){ elbow, 0.042f * thick }, arm);
	const Ball below = { vec_mix(elbow, wrist, 0.30f), 0.041f * thick };
	join(shape, (Ball){ elbow, 0.041f * thick }, below, arm);
	join(shape, below, (Ball){ wrist, 0.028f * thick }, arm);
	join(shape, (Ball){ vec_mix(wrist, hand, 0.35f), 0.030f * thick }, (Ball){ hand, 0.036f * thick }, arm);
	join(shape, (Ball){ hand, 0.030f * thick }, (Ball){ vec_mix(wrist, hand, 1.8f), 0.016f * thick }, arm);

	const Vec hip = skeleton->hip[side];
	const Vec knee = skeleton->knee[side];
	const Vec ankle = skeleton->ankle[side];
	const Vec shin = vec_unit(vec_sub(ankle, knee), vec(0.0f, -1.0f, 0.0f));
	const Vec bulge = vec_along(vec_sub(knee, vec_mix(hip, ankle, 0.5f)), skeleton->hips.forward, 0.05f);
	const Vec front = vec_square(bulge, shin, skeleton->hips.forward);
	const Ball calf = { vec_along(vec_mix(knee, ankle, 0.30f), front, -0.018f), 0.054f * thick };
	join(shape, (Ball){ hip, 0.088f * thick }, (Ball){ knee, 0.056f * thick }, thigh);
	join(shape, (Ball){ knee, 0.054f * thick }, calf, leg);
	join(shape, calf, (Ball){ ankle, 0.036f * thick }, leg);
	const Ball foot[] = { { skeleton->heel[side], 0.040f * thick }, { skeleton->toe[side], 0.030f * thick },
		{ ankle, 0.038f * thick } };
	join_all(shape, foot, 3, leg);
}

// The player's body, or somebody else's.
static void shape_body(const Scene *scene, const Skeleton *skeleton, bool other, Shape *shape)
{
	const Thing skin = other ? OTHER : BODY;
	const Thing thigh = scene->dark_legs && !other ? DARK : skin;
	const Thing leg = scene->dark_shins && !other ? DARK : thigh;
	const float size = other && scene->other_tall > 0.0f ? scene->other_tall : scene->tall;
	const float thick = size * scene->stout;
	const Basis *const chest = &skeleton->chest;
	const Basis *const head = &skeleton->head;
	shape_limbs(shape, skeleton, thick, LEFT, skin, thigh, leg);
	shape_limbs(shape, skeleton, thick, RIGHT, skin, thigh, leg);
	if (scene->holds && !other) {
		const Vec one = skeleton->hand[LEFT];
		const Vec far = skeleton->hand[RIGHT];
		join(shape, (Ball){ vec_mix(one, far, 0.25f), 0.042f }, (Ball){ vec_mix(one, far, 0.75f), 0.042f }, BODY);
	}
	const Ball belly[] = { { skeleton->hip[LEFT], 0.090f * thick }, { skeleton->hip[RIGHT], 0.090f * thick },
		{ vec_along(skeleton->waist, skeleton->hips.up, -0.06f * size), 0.115f * thick } };
	join_all(shape, belly, 3, skin);
	const Vec ribs = vec_along(skeleton->chest_at, chest->up, -0.115f * size);
	const Ball breast[] = { { vec_along(skeleton->chest_at, chest->right, -0.130f * size), 0.078f * thick },
		{ vec_along(skeleton->chest_at, chest->right, 0.130f * size), 0.078f * thick },
		{ vec_along(ribs, chest->right, -0.055f * size), 0.100f * thick },
		{ vec_along(ribs, chest->right, 0.055f * size), 0.100f * thick }, { skeleton->waist, 0.110f * thick } };
	join_all(shape, breast, 5, skin);
	join(shape, (Ball){ vec_along(skeleton->chest_at, chest->up, 0.02f * size), 0.054f * size },
		(Ball){ vec_along(skeleton->neck, head->up, 0.085f * size), 0.048f * size }, skin);
	const Vec skull = skeleton->skull;
	const Ball brow = { vec_along(vec_along(skull, head->up, 0.004f * size), head->forward, 0.018f * size), 0.086f * size };
	const Ball chin = { vec_along(vec_along(skull, head->up, -0.062f * size), head->forward, 0.030f * size), 0.058f * size };
	const Ball crown = { vec_along(vec_along(skull, head->up, 0.022f * size), head->forward, -0.016f * size), 0.098f * size };
	const Ball nape = { vec_along(vec_along(skull, head->up, -0.020f * size), head->forward, -0.034f * size), 0.080f * size };
	join(shape, brow, chin, skin);
	join(shape, crown, nape, other ? OTHER : HAIR);
}

// From the room to the sensor's own directions (src/depth.h).
static Vec to_lens(const Scene *scene, Vec at)
{
	const float away = -at.z;
	const float above = at.y - scene->high;
	return vec(at.x, away * sinf(scene->down) + above * cosf(scene->down),
		away * cosf(scene->down) - above * sinf(scene->down));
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

void scene_see(const Scene *scene, const Skeleton *placed, uint16_t mm[PLACES], bool *player)
{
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
	}
}
