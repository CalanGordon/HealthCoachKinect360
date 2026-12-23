#include "figure.h"

#include <math.h>
#include <string.h>

// A person of 1.75 m, in metres.
static const float THIGH = 0.420f;
static const float SHIN = 0.410f;
static const float UPPER_ARM = 0.280f;
static const float FOREARM = 0.260f;
static const float HIP_HALF = 0.095f;
static const float HIP_DROP = 0.040f;
static const float SHOULDER_HALF = 0.185f;
static const float LOW_SPINE = 0.140f;
static const float HIGH_SPINE = 0.320f;

static const Vec RIGHTWARD = { 1.0f, 0.0f, 0.0f };
static const Vec UPWARD = { 0.0f, 1.0f, 0.0f };
static const Vec FORWARD = { 0.0f, 0.0f, 1.0f };

void pose_stand(Pose *pose)
{
	*pose = (Pose){ .hips = { 0.0f, 0.952f, 0.0f } };
	for (int side = LEFT; side <= RIGHT; side++) {
		const float s = side == LEFT ? -1.0f : 1.0f;
		pose->arm[side] = (Limb){ .a = { s * 0.12f, -1.0f, 0.0f }, .b = { s * 0.04f, -1.0f, 0.16f } };
		pose->leg[side] = (Limb){ .planted = true, .a = { s * 0.10f, 0.085f, 0.0f }, .b = { s * 0.15f, 0.0f, 1.0f } };
		pose->foot[side].out = 0.18f;
	}
}

// Turned to its right, then leant forward, then to its right, each as it now stands.
static Basis turned(Basis from, float yaw, float pitch, float roll)
{
	const Vec forward = vec_along(vec_scale(from.forward, cosf(yaw)), from.right, sinf(yaw));
	const Vec right = vec_along(vec_scale(from.right, cosf(yaw)), from.forward, -sinf(yaw));
	const Vec up = vec_along(vec_scale(from.up, cosf(pitch)), forward, sinf(pitch));
	Basis made;
	made.forward = vec_along(vec_scale(forward, cosf(pitch)), from.up, -sinf(pitch));
	made.up = vec_along(vec_scale(up, cosf(roll)), right, sinf(roll));
	made.right = vec_along(vec_scale(right, cosf(roll)), up, -sinf(roll));
	return made;
}

static Vec in_room(const Basis *basis, Vec way)
{
	return vec_along(vec_along(vec_scale(basis->right, way.x), basis->up, way.y), basis->forward, way.z);
}

// The joint and the end of a limb from `from`; returns how far a planted one fell short.
static float solve_limb(const Limb *limb, const Basis *body, Vec from, float upper, float lower, Vec *joint, Vec *end)
{
	if (!limb->planted) {
		*joint = vec_along(from, in_room(body, vec_unit(limb->a, UPWARD)), upper);
		*end = vec_along(*joint, in_room(body, vec_unit(limb->b, UPWARD)), lower);
		return 0.0f;
	}
	const Vec whole = vec_sub(limb->a, from);
	const float wanted = vec_length(whole);
	const Vec way = vec_unit(whole, vec_scale(UPWARD, -1.0f));
	const float longest = (upper + lower) * 0.9995f;
	const float shortest = fabsf(upper - lower) + 0.01f;
	const float reach = wanted > longest ? longest : wanted < shortest ? shortest : wanted;
	const float along = (upper * upper - lower * lower + reach * reach) / (2.0f * reach);
	const float out = sqrtf(fmaxf(upper * upper - along * along, 0.0f));
	*joint = vec_along(vec_along(from, way, along), vec_square(limb->b, way, FORWARD), out);
	*end = vec_along(from, way, reach);
	return wanted > longest ? wanted - longest : 0.0f;
}

static void solve_foot(const Pose *pose, Skeleton *skeleton, int side)
{
	const Foot *const foot = &pose->foot[side];
	const float s = side == LEFT ? -1.0f : 1.0f;
	Vec toward;
	Vec sole;
	if (foot->hung) {
		const Vec shin = vec_unit(vec_sub(skeleton->ankle[side], skeleton->knee[side]), vec_scale(UPWARD, -1.0f));
		// The knee's front is the shin's; a straight leg's is the hips'.
		const Vec middle = vec_mix(skeleton->hip[side], skeleton->ankle[side], 0.5f);
		const Vec bulge = vec_along(vec_sub(skeleton->knee[side], middle), skeleton->hips.forward, 0.05f);
		const Vec front = vec_square(bulge, shin, skeleton->hips.forward);
		toward = vec_unit(vec_mix(front, shin, foot->pitch), front);
		sole = vec_unit(vec_mix(shin, vec_scale(front, -1.0f), foot->pitch), shin);
	} else {
		const float out = s * foot->out + pose->yaw;
		const Vec ahead = { sinf(out), 0.0f, cosf(out) };
		toward = vec_along(vec_scale(ahead, cosf(foot->pitch)), UPWARD, -sinf(foot->pitch));
		sole = vec_along(vec_scale(UPWARD, -cosf(foot->pitch)), ahead, -sinf(foot->pitch));
	}
	skeleton->heel[side] = vec_along(vec_along(skeleton->ankle[side], sole, 0.045f), toward, -0.035f);
	skeleton->toe[side] = vec_along(vec_along(skeleton->ankle[side], sole, 0.055f), toward, 0.135f);
}

// The trunk, the head and where the limbs begin, by the three ways they stand and where the hips are.
static void stack(Skeleton *skeleton)
{
	skeleton->waist = vec_along(skeleton->hips_at, skeleton->hips.up, LOW_SPINE);
	skeleton->chest_at = vec_along(skeleton->waist, skeleton->chest.up, HIGH_SPINE + 0.008f * skeleton->breath);
	skeleton->neck = vec_along(skeleton->chest_at, skeleton->chest.up, 0.070f);
	skeleton->skull = vec_along(vec_along(skeleton->neck, skeleton->head.up, 0.155f), skeleton->head.forward, 0.012f);
	for (int side = LEFT; side <= RIGHT; side++) {
		const float s = side == LEFT ? -1.0f : 1.0f;
		skeleton->shoulder[side] = vec_along(skeleton->chest_at, skeleton->chest.right, s * SHOULDER_HALF);
		skeleton->hip[side] = vec_along(vec_along(skeleton->hips_at, skeleton->hips.right, s * HIP_HALF),
			skeleton->hips.up, -HIP_DROP);
	}
}

void figure_solve(const Pose *pose, Skeleton *skeleton)
{
	const Basis room = { RIGHTWARD, UPWARD, FORWARD };
	skeleton->short_by = 0.0f;
	skeleton->hips = turned(room, pose->yaw, pose->pitch, pose->roll);
	skeleton->chest = turned(skeleton->hips, pose->twist, pose->bend, pose->side);
	skeleton->head = turned(skeleton->chest, pose->look, pose->nod, pose->tilt);
	skeleton->hips_at = pose->hips;
	skeleton->breath = pose->breath;
	stack(skeleton);
	for (int side = LEFT; side <= RIGHT; side++) {
		const float arm = solve_limb(&pose->arm[side], &skeleton->chest, skeleton->shoulder[side], UPPER_ARM, FOREARM,
			&skeleton->elbow[side], &skeleton->wrist[side]);
		const float leg = solve_limb(&pose->leg[side], &skeleton->hips, skeleton->hip[side], THIGH, SHIN,
			&skeleton->knee[side], &skeleton->ankle[side]);
		skeleton->short_by = fmaxf(skeleton->short_by, fmaxf(arm, leg));
		const Vec forearm = vec_unit(vec_sub(skeleton->wrist[side], skeleton->elbow[side]), UPWARD);
		skeleton->hand[side] = vec_along(skeleton->wrist[side], vec_unit(pose->palm[side], forearm), 0.065f);
		solve_foot(pose, skeleton, side);
	}
}

static Basis basis_between(const Basis *from, const Basis *to, float share)
{
	// From lying on the back to lying on the belly is by way of sitting up, facing the viewer.
	const float midway = 4.0f * share * (1.0f - share);
	Basis made;
	made.up = vec_unit(vec_along(vec_mix(from->up, to->up, share), UPWARD, 0.4f * midway), UPWARD);
	made.forward = vec_square(vec_along(vec_mix(from->forward, to->forward, share), FORWARD, 0.3f * midway), made.up,
		to->forward);
	made.right = vec_cross(made.up, made.forward);
	return made;
}

// The end of a bone that points from the way it had to the way it gets, swinging out where those are opposite.
static Vec bone_between(Vec at, float length, Vec from, Vec from_end, Vec to, Vec to_end, float share, Vec out)
{
	const Vec before = vec_unit(vec_sub(from_end, from), out);
	const Vec after = vec_unit(vec_sub(to_end, to), out);
	const Vec way = vec_along(vec_mix(before, after, share), out, 0.8f * share * (1.0f - share));
	return vec_along(at, vec_unit(way, out), length);
}

static void lift(Skeleton *skeleton, float by)
{
	Vec *const singles[] = { &skeleton->hips_at, &skeleton->waist, &skeleton->chest_at, &skeleton->neck, &skeleton->skull };
	for (uint32_t i = 0; i < sizeof singles / sizeof singles[0]; i++)
		singles[i]->y += by;
	Vec *const pairs[] = { skeleton->shoulder, skeleton->elbow, skeleton->wrist, skeleton->hand, skeleton->hip,
		skeleton->knee, skeleton->ankle, skeleton->heel, skeleton->toe };
	for (uint32_t i = 0; i < sizeof pairs / sizeof pairs[0]; i++) {
		pairs[i][LEFT].y += by;
		pairs[i][RIGHT].y += by;
	}
}

void figure_between(const Skeleton *from, const Skeleton *to, float share, Skeleton *made)
{
	made->short_by = 0.0f;
	made->breath = from->breath + (to->breath - from->breath) * share;
	made->hips = basis_between(&from->hips, &to->hips, share);
	made->chest = basis_between(&from->chest, &to->chest, share);
	made->head = basis_between(&from->head, &to->head, share);
	made->hips_at = vec_mix(from->hips_at, to->hips_at, share);
	stack(made);
	for (int side = LEFT; side <= RIGHT; side++) {
		const Vec out = vec_scale(made->chest.right, side == LEFT ? -1.0f : 1.0f);
		made->elbow[side] = bone_between(made->shoulder[side], UPPER_ARM, from->shoulder[side], from->elbow[side],
			to->shoulder[side], to->elbow[side], share, out);
		made->wrist[side] = bone_between(made->elbow[side], FOREARM, from->elbow[side], from->wrist[side],
			to->elbow[side], to->wrist[side], share, out);
		made->hand[side] = bone_between(made->wrist[side], 0.065f, from->wrist[side], from->hand[side],
			to->wrist[side], to->hand[side], share, out);
		made->knee[side] = bone_between(made->hip[side], THIGH, from->hip[side], from->knee[side], to->hip[side],
			to->knee[side], share, made->hips.forward);
		made->ankle[side] = bone_between(made->knee[side], SHIN, from->knee[side], from->ankle[side], to->knee[side],
			to->ankle[side], share, vec_scale(made->hips.forward, -1.0f));
		made->heel[side] = vec_add(made->ankle[side], vec_mix(vec_sub(from->heel[side], from->ankle[side]),
			vec_sub(to->heel[side], to->ankle[side]), share));
		made->toe[side] = vec_add(made->ankle[side], vec_mix(vec_sub(from->toe[side], from->ankle[side]),
			vec_sub(to->toe[side], to->ankle[side]), share));
	}
	// Never through the floor, by more than a pose of its own may be.
	const float under = -0.030f - figure_lowest(made);
	if (under > 0.0f)
		lift(made, under);
}

Vec figure_hip(const Pose *pose, int side)
{
	const Basis room = { RIGHTWARD, UPWARD, FORWARD };
	const Basis hips = turned(room, pose->yaw, pose->pitch, pose->roll);
	return vec_along(vec_along(pose->hips, hips.right, side == LEFT ? -HIP_HALF : HIP_HALF), hips.up, -HIP_DROP);
}

float figure_lowest(const Skeleton *skeleton)
{
	float lowest = skeleton->skull.y - 0.100f;
	lowest = fminf(lowest, skeleton->hips_at.y - 0.095f);
	lowest = fminf(lowest, skeleton->chest_at.y - 0.100f);
	for (int side = LEFT; side <= RIGHT; side++) {
		lowest = fminf(lowest, skeleton->heel[side].y - 0.040f);
		lowest = fminf(lowest, skeleton->toe[side].y - 0.030f);
		lowest = fminf(lowest, skeleton->knee[side].y - 0.054f);
		lowest = fminf(lowest, skeleton->hand[side].y - 0.034f);
		lowest = fminf(lowest, skeleton->elbow[side].y - 0.042f);
	}
	return lowest;
}

typedef struct {
	float x, y;
	// The pixels to a metre there, and how near the viewer it is, metres.
	float scale;
	float near;
} Place;

static Place place(const View *view, Vec at)
{
	const float across = at.x * cosf(view->yaw) + at.z * sinf(view->yaw);
	const float ahead = at.z * cosf(view->yaw) - at.x * sinf(view->yaw);
	const float high = at.y * cosf(view->pitch) - ahead * sinf(view->pitch);
	const float near = at.y * sinf(view->pitch) + ahead * cosf(view->pitch);
	const float scale = view->scale / (1.0f - near * 0.07f);
	return (Place){ view->x + across * scale, view->y - high * scale, scale, near };
}

void view_place(const View *view, Vec at, float *x, float *y)
{
	const Place on = place(view, at);
	*x = on.x;
	*y = on.y;
}

enum {
	PART_DISCS = 5,
	GROUP_PARTS = 5,
	GROUPS = 6,
	SHADOWS = 9,
};

typedef struct {
	DrawDisc discs[PART_DISCS];
	uint32_t count;
	uint32_t argb;
	float near;
} Part;

// What is drawn as one, its outline first: a limb, the trunk, the head.
typedef struct {
	Part parts[GROUP_PARTS];
	uint32_t count;
	float near;
} Group;

typedef struct {
	Vec at;
	float r;
} Ball;

// `nearer` settles which of two parts at one depth is drawn over the other.
static void add_part(Group *group, const View *view, const Ball *balls, uint32_t count, uint32_t argb, float nearer)
{
	Part *const part = &group->parts[group->count++];
	*part = (Part){ .count = count, .argb = argb };
	for (uint32_t i = 0; i < count; i++) {
		const Place on = place(view, balls[i].at);
		part->discs[i] = (DrawDisc){ on.x, on.y, balls[i].r * on.scale };
		part->near += on.near / (float)count;
	}
	group->near += part->near;
	part->near += nearer;
}

// Draws the group's last part right over the one at `under`, which it is worn on.
static void wear(Group *group, uint32_t under)
{
	group->parts[group->count - 1].near = group->parts[under].near + 0.004f;
}

static void make_arm(Group *group, const View *view, const Skeleton *skeleton, const Look *look, int side)
{
	const Vec shoulder = skeleton->shoulder[side];
	const Vec elbow = skeleton->elbow[side];
	const Vec wrist = skeleton->wrist[side];
	const Vec hand = skeleton->hand[side];
	add_part(group, view, (const Ball[]){ { shoulder, 0.052f }, { elbow, 0.040f } }, 2, look->skin, 0.0f);
	add_part(group, view, (const Ball[]){ { elbow, 0.040f }, { vec_mix(elbow, wrist, 0.30f), 0.041f }, { wrist, 0.027f } },
		3, look->skin, 0.0f);
	add_part(group, view, (const Ball[]){ { vec_mix(wrist, hand, 0.35f), 0.030f }, { hand, 0.034f } }, 2, look->skin,
		0.005f);
	add_part(group, view, (const Ball[]){ { shoulder, 0.064f }, { vec_mix(shoulder, elbow, 0.48f), 0.055f } }, 2,
		look->shirt, 0.0f);
	wear(group, 0);
}

static void make_leg(Group *group, const View *view, const Skeleton *skeleton, const Look *look, int side)
{
	const Vec hip = skeleton->hip[side];
	const Vec knee = skeleton->knee[side];
	const Vec ankle = skeleton->ankle[side];
	const Vec shin = vec_unit(vec_sub(ankle, knee), UPWARD);
	// The calf stands out behind the shin, away from the knee's front.
	const Vec middle = vec_mix(hip, ankle, 0.5f);
	const Vec front = vec_square(vec_along(vec_sub(knee, middle), skeleton->hips.forward, 0.05f), shin,
		skeleton->hips.forward);
	const Vec calf = vec_along(vec_mix(knee, ankle, 0.30f), front, -0.018f);
	add_part(group, view, (const Ball[]){ { hip, 0.082f }, { knee, 0.054f } }, 2, look->skin, 0.0f);
	add_part(group, view, (const Ball[]){ { knee, 0.052f }, { calf, 0.053f }, { ankle, 0.034f } }, 3, look->skin, 0.0f);
	add_part(group, view, (const Ball[]){ { skeleton->heel[side], 0.040f }, { skeleton->toe[side], 0.030f },
		{ ankle, 0.038f } }, 3, look->shoes, 0.01f);
	add_part(group, view, (const Ball[]){ { hip, 0.090f }, { vec_mix(hip, knee, 0.62f), 0.076f } }, 2, look->shorts, 0.0f);
	wear(group, 0);
}

static void make_trunk(Group *group, const View *view, const Skeleton *skeleton, const Look *look)
{
	const Basis *const chest = &skeleton->chest;
	const Vec ribs = vec_along(skeleton->chest_at, chest->up, -0.115f);
	const float full = 0.092f + 0.010f * skeleton->breath;
	add_part(group, view, (const Ball[]){ { skeleton->hip[LEFT], 0.088f }, { skeleton->hip[RIGHT], 0.088f },
		{ vec_along(skeleton->waist, skeleton->hips.up, -0.06f), 0.112f } }, 3, look->shorts, 0.0f);
	add_part(group, view, (const Ball[]){ { vec_along(skeleton->chest_at, chest->up, 0.02f), 0.050f },
		{ vec_along(skeleton->neck, skeleton->head.up, 0.085f), 0.044f } }, 2, look->skin, 0.0f);
	add_part(group, view, (const Ball[]){ { vec_along(skeleton->chest_at, chest->right, -0.130f), 0.072f },
		{ vec_along(skeleton->chest_at, chest->right, 0.130f), 0.072f }, { vec_along(ribs, chest->right, -0.055f), full },
		{ vec_along(ribs, chest->right, 0.055f), full }, { skeleton->waist, 0.106f } }, 5, look->shirt, 0.01f);
}

static void make_head(Group *group, const View *view, const Skeleton *skeleton, const Look *look)
{
	const Basis *const head = &skeleton->head;
	const Vec skull = skeleton->skull;
	const Vec chin = vec_along(vec_along(skull, head->up, -0.062f), head->forward, 0.030f);
	const Vec brow = vec_along(vec_along(skull, head->up, 0.004f), head->forward, 0.018f);
	const Vec crown = vec_along(vec_along(skull, head->up, 0.022f), head->forward, -0.016f);
	const Vec nape = vec_along(vec_along(skull, head->up, -0.020f), head->forward, -0.034f);
	add_part(group, view, (const Ball[]){ { crown, 0.098f }, { nape, 0.080f } }, 2, look->hair, 0.0f);
	add_part(group, view, (const Ball[]){ { brow, 0.086f }, { chin, 0.058f } }, 2, look->skin, 0.0f);
}

static void draw_group(DrawList *list, Group *group, float farthest)
{
	// Far parts first.
	for (uint32_t i = 1; i < group->count; i++) {
		const Part part = group->parts[i];
		uint32_t at = i;
		for (; at > 0 && group->parts[at - 1].near > part.near; at--)
			group->parts[at] = group->parts[at - 1];
		group->parts[at] = part;
	}
	// A dark edge all round tells a limb from what is behind it.
	for (uint32_t i = 0; i < group->count; i++) {
		DrawDisc wider[PART_DISCS];
		for (uint32_t disc = 0; disc < group->parts[i].count; disc++) {
			wider[disc] = group->parts[i].discs[disc];
			wider[disc].r += 2.0f;
		}
		draw_hull(list, wider, group->parts[i].count, 0x8C0A0E16, 0.0f);
	}
	// What is behind the figure's middle lies in a little shade.
	const float shade = group->near < farthest ? 0.80f : 1.0f;
	for (uint32_t i = 0; i < group->count; i++)
		draw_hull(list, group->parts[i].discs, group->parts[i].count, argb_light(group->parts[i].argb, shade), 0.34f);
}

static void draw_shadow(DrawList *list, const View *view, const Skeleton *skeleton)
{
	const Vec over[SHADOWS] = { skeleton->hips_at, skeleton->chest_at, skeleton->skull, skeleton->knee[LEFT],
		skeleton->knee[RIGHT], skeleton->toe[LEFT], skeleton->toe[RIGHT], skeleton->wrist[LEFT], skeleton->wrist[RIGHT] };
	static const float wide[SHADOWS] = { 0.30f, 0.32f, 0.20f, 0.20f, 0.20f, 0.17f, 0.17f, 0.14f, 0.14f };
	for (uint32_t i = 0; i < SHADOWS; i++) {
		// The higher something is, the wider and fainter its shadow.
		const float high = fmaxf(over[i].y, 0.0f);
		const float strong = 0.42f / (1.0f + 2.4f * high);
		const Place on = place(view, vec(over[i].x, 0.0f, over[i].z));
		draw_glow(list, on.x, on.y, (wide[i] + 0.10f * high) * on.scale, 0.30f + sinf(view->pitch) * 0.5f,
			argb_fade(0xFF000000, strong));
	}
}

void figure_draw(DrawList *list, const Pose *pose, const View *view, const Look *look)
{
	Skeleton skeleton;
	figure_solve(pose, &skeleton);
	figure_draw_solved(list, &skeleton, view, look);
}

void figure_draw_solved(DrawList *list, const Skeleton *skeleton, const View *view, const Look *look)
{
	draw_shadow(list, view, skeleton);
	static Group groups[GROUPS];
	memset(groups, 0, sizeof groups);
	make_trunk(&groups[0], view, skeleton, look);
	make_head(&groups[1], view, skeleton, look);
	make_leg(&groups[2], view, skeleton, look, LEFT);
	make_leg(&groups[3], view, skeleton, look, RIGHT);
	make_arm(&groups[4], view, skeleton, look, LEFT);
	make_arm(&groups[5], view, skeleton, look, RIGHT);
	uint32_t order[GROUPS];
	for (uint32_t i = 0; i < GROUPS; i++) {
		groups[i].near /= (float)groups[i].count;
		uint32_t at = i;
		for (; at > 0 && groups[order[at - 1]].near > groups[i].near; at--)
			order[at] = order[at - 1];
		order[at] = i;
	}
	const float middle = groups[0].near - 0.09f;
	for (uint32_t i = 0; i < GROUPS; i++)
		draw_group(list, &groups[order[i]], order[i] >= 2 ? middle : -100.0f);
}
