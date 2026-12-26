#include "pretend.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

void __real_glance_think(const GlanceView *view, Glance *glance);
void __wrap_glance_think(const GlanceView *view, Glance *glance);

static const float PI = 3.14159265f;
// How far off a joint of the trunk or a knee is on average, and one at the end of a limb, metres: from as little to as much.
static const float OFF_TRUNK[2] = { 0.03f, 0.06f };
static const float OFF_END[2] = { 0.05f, 0.12f };
// How much of an error stays from one picture to the next, of the part that wanders; and how big the two parts are, against the whole.
static const float STAYS = 0.95f;
static const float WANDERS = 0.75f;
static const float NEW = 0.66f;
// In so many of a hundred pictures it has left for right, or is quite wrong, by up to so much, metres.
static const float SWAPPED = 2.0f;
static const float WRONG = 2.0f;
static const float WRONG_BY = 0.35f;
// A joint that is behind other limbs, whose skin is nearer to the sensor by so much, metres, or that the sensor can't see, it only
// supposes: so many times as far off as others.
static const float HIDDEN_BY = 0.17f;
static const float SUPPOSES = 2.5f;

static struct {
	GlanceKind kind;
	uint32_t seed;
	Vec truth[JOINTS];
	float size;
	// What wanders, for each joint; how far off it is on average, metres; and how much more or less it says it is.
	Vec wander[JOINTS];
	float off[JOINTS], tells[JOINTS];
} state;

static float chance(void)
{
	state.seed = state.seed * 1664525u + 1013904223u;
	return (float)(state.seed >> 8) / 16777216.0f;
}

static float between(const float range[2])
{
	return range[0] + (range[1] - range[0]) * chance();
}

// Spread as errors are, about 0, 1 wide.
static float normal(void)
{
	float sum = 0.0f;
	for (uint32_t i = 0; i < 12; i++)
		sum += chance();
	return sum - 6.0f;
}

static Vec normals(float by)
{
	const float x = normal();
	const float y = normal();
	return vec_scale(vec(x, y, normal()), by);
}

const char *glance_kind_name(GlanceKind kind)
{
	static const char *const names[GLANCE_KINDS] = { "none", "pretended", "net" };
	return kind < GLANCE_KINDS ? names[kind] : "?";
}

GlanceKind glance_kind(GlanceKind otherwise)
{
	const char *const wanted = getenv("GLANCE");
	for (uint32_t i = 0; wanted && i < GLANCE_KINDS; i++) {
		if (strcmp(wanted, glance_kind_name((GlanceKind)i)) == 0)
			return (GlanceKind)i;
	}
	return otherwise;
}

void pretend_start(GlanceKind kind, uint32_t seed)
{
	static const float tells[2] = { 0.75f, 1.35f };
	state.kind = kind;
	state.seed = seed;
	for (uint32_t i = 0; i < JOINTS; i++) {
		const bool end = i == JOINT_HAND || i == JOINT_HAND + 1 || i >= JOINT_ANKLE;
		state.wander[i] = normals(1.0f);
		state.off[i] = between(end ? OFF_END : OFF_TRUNK);
		state.tells[i] = between(tells);
	}
}

void pretend_see(const Vec joint[JOINTS], float size)
{
	memcpy(state.truth, joint, sizeof state.truth);
	state.size = size;
}

// The same joint of the other side.
static uint32_t other_side(uint32_t joint)
{
	return joint < JOINT_SHOULDER ? joint : (joint - JOINT_SHOULDER) % 2 ? joint - 1 : joint + 1;
}

static bool is_hidden(const GlanceView *view, Vec joint)
{
	const float cell = (float)GLANCE_MM / 1000.0f / GLANCE_WIDE;
	const float column = (joint.x - view->middle.x) / cell + GLANCE_WIDE / 2;
	const float row = (view->middle.y - joint.y) / cell + GLANCE_WIDE / 2;
	if (column < 0.0f || row < 0.0f || column >= GLANCE_WIDE || row >= GLANCE_WIDE)
		return true;
	const uint32_t at = (uint32_t)row * GLANCE_WIDE + (uint32_t)column;
	return view->plane[0][at] > 0.0f ? view->plane[1][at] > joint.z - view->middle.z + HIDDEN_BY : view->plane[2][at] > 0.6f;
}

static void pretend(const GlanceView *view, Glance *glance)
{
	float turned = 0.0f;
	(void)glance_facing(state.truth, &turned);
	const bool swapped = 100.0f * chance() < SWAPPED;
	const bool wrong = 100.0f * chance() < WRONG;
	Vec said[JOINTS];
	float off[JOINTS];
	for (uint32_t i = 0; i < JOINTS; i++) {
		// Of errors one wide each way the mean is 1.6 long.
		const float more = is_hidden(view, state.truth[i]) ? SUPPOSES : 1.0f;
		const float wide = more * state.off[i] / 1.6f;
		state.wander[i] = vec_add(vec_scale(state.wander[i], STAYS), normals(sqrtf(1.0f - STAYS * STAYS)));
		said[i] = vec_add(state.truth[i], vec_scale(state.wander[i], WANDERS * wide));
		said[i] = vec_add(said[i], normals(NEW * wide));
		if (wrong)
			said[i] = vec_add(said[i], normals(WRONG_BY / 1.6f));
		off[i] = more * state.off[i] * state.tells[i] * (0.8f + 0.4f * chance()) * (wrong ? 1.8f : 1.0f);
	}
	for (uint32_t side = 0; side < GLANCE_SIDES; side++) {
		// Whoever is seen as facing the other way has their left where the right was.
		const float apart = turned - (float)side * 2.0f * PI / GLANCE_SIDES;
		const bool other = (cosf(apart) < -0.17f) != swapped;
		for (uint32_t i = 0; i < JOINTS; i++) {
			glance->joint[side][i] = said[other ? other_side(i) : i];
			glance->off[side][i] = off[other ? other_side(i) : i];
		}
	}
	float all = 0.0f;
	for (uint32_t i = 0; i < GLANCE_TURNS; i++) {
		const float apart = cosf(turned - (float)i * 2.0f * PI / GLANCE_TURNS);
		glance->turn[i] = expf(4.0f * (swapped ? -apart : apart)) + 0.03f * expf(-4.0f * apart) + 0.2f;
		all += glance->turn[i];
	}
	for (uint32_t i = 0; i < GLANCE_TURNS; i++)
		glance->turn[i] /= all;
	glance->size = state.size * (1.0f + 0.05f * normal());
}

void __wrap_glance_think(const GlanceView *view, Glance *glance)
{
	if (state.kind == GLANCE_NET) {
		__real_glance_think(view, glance);
		return;
	}
	memset(glance, 0, sizeof *glance);
	if (state.kind == GLANCE_PRETENDED) {
		pretend(view, glance);
		return;
	}
	for (uint32_t side = 0; side < GLANCE_SIDES; side++) {
		for (uint32_t i = 0; i < JOINTS; i++)
			glance->off[side][i] = 9.0f;
	}
	for (uint32_t i = 0; i < GLANCE_TURNS; i++)
		glance->turn[i] = 1.0f / GLANCE_TURNS;
	glance->size = 1.0f;
}

void dress_wide(Scene *scene)
{
	scene->own = true;
	scene->wears = (SceneClothes){ .top = 0.78f, .top_loose = 0.07f, .top_flare = 0.02f, .sleeve = 0.45f, .sleeve_loose = 0.05f,
		.trouser = 1.0f, .trouser_loose = 0.06f, .stuff = 0.005f, .folds = 0.018f, .hair_silent = 0.5f };
}
