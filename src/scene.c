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

// What is seen of somebody, by its colour.
typedef enum { SKIN, HAIRS, SHIRT, TROUSERS, SHOES, WEARS } Wear;

typedef struct {
	Vec at;
	float r;
} Ball;

// What a ball leaves behind that is rolled from one place to another while its size changes.
typedef struct {
	Ball from, to;
	Thing thing;
	Wear wear;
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
		shape->cones[shape->count++] = (Cone){ from, to, thing, shape->wear };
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
	shape->wear = SHIRT;
	join(shape, (Ball){ shoulder, 0.060f * thick }, (Ball){ elbow, 0.042f * thick }, arm);
	shape->wear = SKIN;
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
	shape->wear = TROUSERS;
	join(shape, (Ball){ hip, 0.088f * thick }, (Ball){ knee, 0.056f * thick }, thigh);
	join(shape, (Ball){ knee, 0.054f * thick }, calf, leg);
	join(shape, calf, (Ball){ ankle, 0.036f * thick }, leg);
	const Ball foot[] = { { skeleton->heel[side], 0.040f * thick }, { skeleton->toe[side], 0.030f * thick },
		{ ankle, 0.038f * thick } };
	shape->wear = SHOES;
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
