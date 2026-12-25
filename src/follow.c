#include "follow.h"

#include <math.h>
#include <string.h>

enum {
	CONES = 15,
	// The head, the three of the trunk and the bar between the shoulders come first; then two for each arm and three
	// for each leg.
	ARM_CONES = 5,
	LEG_CONES = 9,
	// A point looks for its cone again after so many rounds.
	SEARCH_EVERY = 3,
	// The places along a cone that are held against the picture.
	ALONG = 4,
	ROUNDS_FIRST = 60,
	ROUNDS = 30,
	ROUNDS_AGAIN = 18,
	// The least of a player that is worth looking at, and for how many pictures one that is gone is waited for.
	COUNT_LEAST = 40,
	LOST_MOST = 15,
	// Gone for more than so many, and where their limbs are isn't known any more.
	LOST_SOME = 3,
	// A size read off in so many pictures is known; and a figure followed for so many since it was begun lies the right way round.
	SIZED_LEAST = 15,
	SETTLED_LEAST = 15,
	// For so many after the head was out of the picture no size is read off.
	HEAD_OUT_PICTURES = 90,
	REST_LEAST = 8,
	REST_MAX = 96,
	NOWHERE = UINT16_MAX,
};

// The top of the head of a person of size 1, metres.
static const float TOP = 1.757f;
// Nobody moves a joint faster than this, metres a second; and whoever becomes the player so far from the last one, metres, is
// another.
static const float FASTEST = 10.0f;
static const float ELSEWHERE = 0.7f;
// So much better another way to hold a limb must be before it is taken.
static const float BETTER_BY = 0.15f;
// How far aside a shin may stand from the way its thigh and the hips would have it, metres on a person of 1.75 m: anyway,
// farther than the coach's own by so much, and where there is no coach to go by, who may sit cross-legged.
static const float ASIDE_LEAST = 0.15f;
static const float ASIDE_MORE = 0.10f;
static const float ASIDE_MOST = 0.36f;
// What share of the way to where it is without effort a part goes a round that can't be seen.
static const float RELAX = 0.10f;
static const float HIPS_RELAX = 0.05f;
// How far the joints that are seen may be from a pose of the coach's, as a rule, for the player to be doing the same.
static const float LIKE_MOST = 0.20f;
// In a posture a way of 1 counts as so many metres, about as far as it moves what is at its end.
static const float LEAN = 0.25f;
// A figure that fits as badly as this isn't where the player is; and for so long, it is lost.
static const float NOWHERE_FROM = 0.5f;
static const float LOST_FROM = 0.6f;
// And as badly as this it doesn't say where the player's limbs are.
static const float FITS_MOST = 0.35f;
// Whoever is seen no lower than this, metres, above a floor that is known, stands on legs that the sensor can't see. Their
// feet stay where they were until the hips are so far from there, metres on a person of 1.75 m: less where they stand
// upright, with their hips at least so high.
static const float LEGS_UNSEEN = 0.30f;
static const float FEET_STAY = 0.35f;
static const float FEET_STAY_UPRIGHT = 0.12f;
static const float HIPS_UPRIGHT = 0.88f;
// So much of the player hidden, and the picture is no good look at them.
static const float HIDDEN_MUCH = 0.35f;

// A part of the figure: from `a`, or a share of the way from it to `a_to`, to `b`, likewise, and how thick at each end. The
// feet begin behind the ankle, at the heel.
typedef struct {
	uint8_t a, a_to;
	float a_share;
	uint8_t b, b_to;
	float b_share;
	float a_r, b_r;
} Cone;

static const Cone cones[CONES] = {
	{ JOINT_HEAD, JOINT_HEAD, 0.0f, JOINT_CHEST, JOINT_HEAD, 0.40f, 0.098f, 0.055f },
	{ JOINT_CHEST, JOINT_WAIST, 0.30f, JOINT_HIPS, JOINT_WAIST, 0.25f, 0.104f, 0.112f },
	{ JOINT_CHEST, JOINT_SHOULDER, 0.60f, JOINT_HIPS, JOINT_HIP, 0.80f, 0.085f, 0.095f },
	{ JOINT_CHEST, JOINT_SHOULDER + 1, 0.60f, JOINT_HIPS, JOINT_HIP + 1, 0.80f, 0.085f, 0.095f },
	{ JOINT_SHOULDER, JOINT_CHEST, 0.20f, JOINT_SHOULDER + 1, JOINT_CHEST, 0.20f, 0.068f, 0.068f },
	{ JOINT_SHOULDER, JOINT_SHOULDER, 0.0f, JOINT_ELBOW, JOINT_ELBOW, 0.0f, 0.060f, 0.042f },
	{ JOINT_ELBOW, JOINT_ELBOW, 0.0f, JOINT_HAND, JOINT_HAND, 0.0f, 0.042f, 0.032f },
	{ JOINT_SHOULDER + 1, JOINT_SHOULDER + 1, 0.0f, JOINT_ELBOW + 1, JOINT_ELBOW + 1, 0.0f, 0.060f, 0.042f },
	{ JOINT_ELBOW + 1, JOINT_ELBOW + 1, 0.0f, JOINT_HAND + 1, JOINT_HAND + 1, 0.0f, 0.042f, 0.032f },
	{ JOINT_HIP, JOINT_HIP, 0.0f, JOINT_KNEE, JOINT_KNEE, 0.0f, 0.088f, 0.056f },
	{ JOINT_KNEE, JOINT_KNEE, 0.0f, JOINT_ANKLE, JOINT_ANKLE, 0.0f, 0.054f, 0.037f },
	{ JOINT_ANKLE, JOINT_TOE, -0.35f, JOINT_TOE, JOINT_TOE, 0.0f, 0.040f, 0.031f },
	{ JOINT_HIP + 1, JOINT_HIP + 1, 0.0f, JOINT_KNEE + 1, JOINT_KNEE + 1, 0.0f, 0.088f, 0.056f },
	{ JOINT_KNEE + 1, JOINT_KNEE + 1, 0.0f, JOINT_ANKLE + 1, JOINT_ANKLE + 1, 0.0f, 0.054f, 0.037f },
	{ JOINT_ANKLE + 1, JOINT_TOE + 1, -0.35f, JOINT_TOE + 1, JOINT_TOE + 1, 0.0f, 0.040f, 0.031f },
};

// The part of the body that each cone is of; none for what no cone explains.
static const uint8_t cone_part[CONES + 1] = { PART_HEAD, PART_TRUNK, PART_TRUNK, PART_TRUNK, PART_TRUNK, PART_ARM, PART_ARM,
	PART_ARM + 1, PART_ARM + 1, PART_LEG, PART_LEG, PART_LEG, PART_LEG + 1, PART_LEG + 1, PART_LEG + 1, PART_NONE };

// How many points each cone gets, and what no cone explains.
static const uint8_t quotas[CONES + 1] = { 20, 22, 18, 18, 12, 16, 22, 16, 22, 18, 18, 10, 18, 18, 10, 56 };

// How near and far two joints may be to each other, metres on a person of 1.75 m, and what share of putting that right
// is the first one's. Of the limbs' that are for the left, there is one more for the right.
typedef struct {
	uint8_t a, b;
	float least, most;
	float share;
} Bone;

static const Bone bones[] = {
	{ JOINT_HIPS, JOINT_WAIST, 0.135f, 0.145f, 0.5f },
	{ JOINT_WAIST, JOINT_CHEST, 0.310f, 0.330f, 0.5f },
	{ JOINT_HIPS, JOINT_CHEST, 0.400f, 0.465f, 0.5f },
	{ JOINT_CHEST, JOINT_HEAD, 0.200f, 0.240f, 0.3f },
	{ JOINT_WAIST, JOINT_HEAD, 0.460f, 0.570f, 0.3f },
	{ JOINT_HIP, JOINT_HIP + 1, 0.180f, 0.200f, 0.5f },
	{ JOINT_SHOULDER, JOINT_SHOULDER + 1, 0.345f, 0.385f, 0.5f },
};

static const Bone limb_bones[] = {
	{ JOINT_HIPS, JOINT_HIP, 0.098f, 0.108f, 0.4f },
	{ JOINT_WAIST, JOINT_HIP, 0.190f, 0.215f, 0.4f },
	{ JOINT_CHEST, JOINT_SHOULDER, 0.170f, 0.195f, 0.4f },
	{ JOINT_WAIST, JOINT_SHOULDER, 0.340f, 0.390f, 0.4f },
	{ JOINT_HEAD, JOINT_SHOULDER, 0.220f, 0.350f, 0.5f },
	{ JOINT_SHOULDER, JOINT_ELBOW, 0.270f, 0.290f, 0.3f },
	{ JOINT_ELBOW, JOINT_HAND, 0.310f, 0.335f, 0.3f },
	{ JOINT_SHOULDER, JOINT_HAND, 0.120f, 0.620f, 0.3f },
	{ JOINT_HIP, JOINT_KNEE, 0.405f, 0.435f, 0.3f },
	{ JOINT_KNEE, JOINT_ANKLE, 0.395f, 0.425f, 0.3f },
	{ JOINT_HIP, JOINT_ANKLE, 0.180f, 0.850f, 0.3f },
	{ JOINT_ANKLE, JOINT_TOE, 0.135f, 0.155f, 0.2f },
	{ JOINT_KNEE, JOINT_TOE, 0.400f, 0.550f, 0.2f },
};

// A cone where it is now: from `from` along `along`, 1 over its length squared, and its thickness there and beyond.
typedef struct {
	Vec from, along;
	float per;
	float r, more;
} Laid;

typedef struct {
	Vec sum;
	float weight;
} Pull;

static float within(float value, float least, float most)
{
	return value < least ? least : value > most ? most : value;
}

const char *follow_joint_name(uint32_t joint)
{
	static const char *const names[JOINTS] = { "hips", "waist", "chest", "head", "shoulder left", "shoulder right",
		"elbow left", "elbow right", "hand left", "hand right", "hip left", "hip right", "knee left", "knee right",
		"ankle left", "ankle right", "toe left", "toe right" };
	return joint < JOINTS ? names[joint] : "?";
}

void follow_joints(const Skeleton *skeleton, Vec joint[JOINTS])
{
	joint[JOINT_HIPS] = skeleton->hips_at;
	joint[JOINT_WAIST] = skeleton->waist;
	joint[JOINT_CHEST] = skeleton->chest_at;
	joint[JOINT_HEAD] = skeleton->skull;
	for (int side = LEFT; side <= RIGHT; side++) {
		joint[JOINT_SHOULDER + side] = skeleton->shoulder[side];
		joint[JOINT_ELBOW + side] = skeleton->elbow[side];
		joint[JOINT_HAND + side] = skeleton->hand[side];
		joint[JOINT_HIP + side] = skeleton->hip[side];
		joint[JOINT_KNEE + side] = skeleton->knee[side];
		joint[JOINT_ANKLE + side] = skeleton->ankle[side];
		joint[JOINT_TOE + side] = skeleton->toe[side];
	}
}

static Basis basis_of(Vec left, Vec right, Vec from, Vec to)
{
	Basis basis;
	basis.right = vec_unit(vec_sub(right, left), vec(1.0f, 0.0f, 0.0f));
	basis.up = vec_square(vec_sub(to, from), basis.right, vec(0.0f, 1.0f, 0.0f));
	basis.forward = vec_cross(basis.right, basis.up);
	return basis;
}

void follow_skeleton(const Body *body, Skeleton *skeleton)
{
	const Vec *const joint = body->joint;
	const float size = body->size;
	*skeleton = (Skeleton){ .hips_at = joint[JOINT_HIPS], .waist = joint[JOINT_WAIST], .chest_at = joint[JOINT_CHEST],
		.skull = joint[JOINT_HEAD] };
	skeleton->hips = basis_of(joint[JOINT_HIP], joint[JOINT_HIP + 1], joint[JOINT_HIPS], joint[JOINT_WAIST]);
	skeleton->chest = basis_of(joint[JOINT_SHOULDER], joint[JOINT_SHOULDER + 1], joint[JOINT_WAIST], joint[JOINT_CHEST]);
	skeleton->neck = vec_along(joint[JOINT_CHEST], skeleton->chest.up, 0.070f * size);
	skeleton->head.up = vec_unit(vec_sub(skeleton->skull, skeleton->neck), skeleton->chest.up);
	skeleton->head.forward = vec_square(skeleton->chest.forward, skeleton->head.up, skeleton->chest.forward);
	skeleton->head.right = vec_cross(skeleton->head.up, skeleton->head.forward);
	for (int side = LEFT; side <= RIGHT; side++) {
		skeleton->shoulder[side] = joint[JOINT_SHOULDER + side];
		skeleton->elbow[side] = joint[JOINT_ELBOW + side];
		skeleton->hand[side] = joint[JOINT_HAND + side];
		skeleton->wrist[side] = vec_mix(skeleton->elbow[side], skeleton->hand[side], 0.80f);
		skeleton->hip[side] = joint[JOINT_HIP + side];
		skeleton->knee[side] = joint[JOINT_KNEE + side];
		skeleton->ankle[side] = joint[JOINT_ANKLE + side];
		skeleton->toe[side] = joint[JOINT_TOE + side];
		// The heel, by how figure.c builds a foot on its ankle: the toes lie 22 degrees off the sole.
		const Vec shin = vec_sub(skeleton->ankle[side], skeleton->knee[side]);
		const Vec way = vec_unit(vec_sub(skeleton->toe[side], skeleton->ankle[side]), skeleton->hips.forward);
		const Vec down = vec_square(shin, way, vec(0.0f, -1.0f, 0.0f));
		const Vec toward = vec_along(vec_scale(way, 0.926f), down, -0.377f);
		const Vec sole = vec_along(vec_scale(way, 0.377f), down, 0.926f);
		skeleton->heel[side] = vec_along(vec_along(skeleton->ankle[side], sole, 0.045f * size), toward, -0.035f * size);
	}
}

static void lay(const Vec joint[JOINTS], float size, Laid laid[CONES])
{
	for (uint32_t i = 0; i < CONES; i++) {
		const Cone *const cone = &cones[i];
		const Vec from = vec_mix(joint[cone->a], joint[cone->a_to], cone->a_share);
		const Vec to = vec_mix(joint[cone->b], joint[cone->b_to], cone->b_share);
		laid[i].from = from;
		laid[i].along = vec_sub(to, from);
		laid[i].per = 1.0f / (vec_dot(laid[i].along, laid[i].along) + 1e-6f);
		laid[i].r = cone->a_r * size;
		laid[i].more = (cone->b_r - cone->a_r) * size;
	}
}

// How far a point of the player's skin is from the cone's, metres; `t` is the place along the cone it belongs to, and
// `pull` how that place would have to move. `way` is the sensor's way to the point: skin that is seen lies before the
// cone's axis, so where the axis is before the skin it has to go behind it.
static inline float touch(const Laid *cone, Vec point, Vec way, float *t, Vec *pull)
{
	const Vec from = vec_sub(point, cone->from);
	float at = vec_dot(from, cone->along) * cone->per;
	at = at < 0.0f ? 0.0f : at > 1.0f ? 1.0f : at;
	const Vec out = vec_along(from, cone->along, -at);
	const float r = cone->r + cone->more * at;
	const float length = sqrtf(vec_dot(out, out) + 1e-10f);
	*t = at;
	if (vec_dot(out, way) > 0.2f * length) {
		*pull = vec_along(out, way, r);
		return sqrtf(vec_dot(*pull, *pull));
	}
	*pull = vec_scale(out, (length - r) / length);
	return fabsf(length - r);
}

static inline Vec point_at(const Points *points, uint32_t i)
{
	return vec(points->x[i], points->y[i], points->z[i]);
}

static void give(Pull pulls[JOINTS], uint32_t cone, float t, Vec pull, float weight)
{
	const Cone *const to = &cones[cone];
	const float shares[4] = { (1.0f - t) * (1.0f - to->a_share), (1.0f - t) * to->a_share, t * (1.0f - to->b_share),
		t * to->b_share };
	const uint8_t joints[4] = { to->a, to->a_to, to->b, to->b_to };
	for (uint32_t i = 0; i < 4; i++) {
		if (shares[i] <= 0.0f)
			continue;
		pulls[joints[i]].sum = vec_along(pulls[joints[i]].sum, pull, weight * shares[i]);
		pulls[joints[i]].weight += weight * shares[i];
	}
}

// What every point asks of the joints. One that is farther than `stray` from its cone asks nothing; beyond `sigma` it
// asks ever less.
static void gather(Points *points, const Laid laid[CONES], bool search, float sigma, float stray, Pull pulls[JOINTS])
{
	const float per = 1.0f / (6.0f * sigma * sigma);
	for (uint32_t i = 0; i < points->count; i++) {
		const Vec point = point_at(points, i);
		uint32_t best = points->cone[i];
		float t;
		Vec pull;
		float off = touch(&laid[best], point, points->way[i], &t, &pull);
		if (search) {
			const uint32_t before = best;
			for (uint32_t cone = 0; cone < CONES; cone++) {
				float other_t;
				Vec other_pull;
				if (cone == before)
					continue;
				const float other = touch(&laid[cone], point, points->way[i], &other_t, &other_pull);
				if (other < off) {
					off = other;
					t = other_t;
					pull = other_pull;
					best = cone;
				}
			}
			points->cone[i] = (uint8_t)best;
		}
		if (off > stray)
			continue;
		const float less = 1.0f / (1.0f + off * off * per);
		give(pulls, best, t, pull, less * less);
	}
}

static void hold(const Bone *bone, uint32_t side, float size, Vec joint[JOINTS])
{
	const uint32_t a = bone->a >= JOINT_SHOULDER ? bone->a + side : bone->a;
	const uint32_t b = bone->b >= JOINT_SHOULDER ? bone->b + side : bone->b;
	const Vec way = vec_sub(joint[b], joint[a]);
	const float length = sqrtf(vec_dot(way, way) + 1e-10f);
	const float least = bone->least * size;
	const float most = bone->most * size;
	if (length >= least && length <= most)
		return;
	const float by = (length - (length < least ? least : most)) / length;
	joint[a] = vec_along(joint[a], way, by * bone->share);
	joint[b] = vec_along(joint[b], way, -by * (1.0f - bone->share));
}

// How far a shin leaves the plane its knee can bend it in, metres to the player's right, and that way.
static float shin_aside(const Vec joint[JOINTS], uint32_t side, Vec right, Vec *across)
{
	const Vec knee = joint[JOINT_KNEE + side];
	*across = vec_square(right, vec_unit(vec_sub(knee, joint[JOINT_HIP + side]), vec(0.0f, -1.0f, 0.0f)), right);
	return vec_dot(vec_sub(joint[JOINT_ANKLE + side], knee), *across);
}

static void move_shin(Vec joint[JOINTS], uint32_t side, Vec across, float by)
{
	joint[JOINT_ANKLE + side] = vec_along(joint[JOINT_ANKLE + side], across, by);
	joint[JOINT_TOE + side] = vec_along(joint[JOINT_TOE + side], across, by);
}

// The chest's own directions, and the hips'.
static Basis chest_of(const Vec joint[JOINTS])
{
	return basis_of(joint[JOINT_SHOULDER], joint[JOINT_SHOULDER + 1], joint[JOINT_WAIST], joint[JOINT_CHEST]);
}

static Basis hips_of(const Vec joint[JOINTS])
{
	return basis_of(joint[JOINT_HIP], joint[JOINT_HIP + 1], joint[JOINT_HIPS], joint[JOINT_WAIST]);
}

static Vec as_seen_by(const Basis *basis, Vec way)
{
	return vec(vec_dot(way, basis->right), vec_dot(way, basis->up), vec_dot(way, basis->forward));
}

static Vec out_of(const Basis *basis, Vec way)
{
	return vec_along(vec_along(vec_scale(basis->right, way.x), basis->up, way.y), basis->forward, way.z);
}

// The joints of the limbs that hang from another, which is the one two before each: those of the arms, then the legs'.
static bool hangs(uint32_t joint)
{
	return (joint >= JOINT_ELBOW && joint < JOINT_HIP) || joint >= JOINT_KNEE;
}

uint32_t posture_joint(uint32_t part)
{
	return part < POSTURE_ARMS ? JOINTS : part < POSTURE_LEGS ? JOINT_ELBOW + part - POSTURE_ARMS : JOINT_KNEE + part - POSTURE_LEGS;
}

void posture_of(const Vec joint[JOINTS], float size, Posture *posture)
{
	const float per = 1.0f / size;
	const Basis chest = chest_of(joint);
	const Basis hips = hips_of(joint);
	// Which way is up for the hips is told by the whole trunk here: the waist is so near them that a centimetre there would
	// move the feet by six.
	const Basis trunk = basis_of(joint[JOINT_HIP], joint[JOINT_HIP + 1], joint[JOINT_HIPS], joint[JOINT_CHEST]);
	Vec *const part = posture->part;
	part[POSTURE_HIGH] = vec_scale(vec(joint[JOINT_HIPS].y, joint[JOINT_CHEST].y, joint[JOINT_HEAD].y), per);
	part[POSTURE_CHEST] = vec_scale(vec(chest.right.y, chest.up.y, chest.forward.y), LEAN);
	part[POSTURE_HIPS] = vec_scale(vec(trunk.right.y, trunk.up.y, trunk.forward.y), LEAN);
	part[POSTURE_TWIST] = vec_scale(as_seen_by(&chest, vec_sub(joint[JOINT_HIP + 1], joint[JOINT_HIP])), per);
	part[POSTURE_HEAD] = vec_scale(as_seen_by(&chest, vec_sub(joint[JOINT_HEAD], joint[JOINT_CHEST])), per);
	for (uint32_t i = POSTURE_ARMS; i < POSTURE_PARTS; i++) {
		const bool arm = i < POSTURE_LEGS;
		const Vec way = vec_sub(joint[posture_joint(i)], joint[arm ? JOINT_CHEST : JOINT_HIPS]);
		part[i] = vec_scale(as_seen_by(arm ? &chest : &trunk, way), per);
	}
	for (uint32_t i = JOINT_ELBOW; i < JOINTS; i++) {
		if (hangs(i))
			posture->hung[i] = vec_scale(as_seen_by(i < JOINT_HIP ? &chest : &hips, vec_sub(joint[i], joint[i - 2])), per);
	}
}

// Takes down the coach's poses as their own chests and hips see them.
static void look_at_coach(Follower *follower, const Skeleton *tries, uint32_t count)
{
	follower->like = NULL;
	follower->shown_count = count < SHOWN_MAX ? count : SHOWN_MAX;
	float aside = 0.0f;
	for (uint32_t i = 0; i < follower->shown_count; i++) {
		Vec joint[JOINTS];
		follow_joints(&tries[i], joint);
		posture_of(joint, 1.0f, &follower->shown[i]);
		const Basis hips = hips_of(joint);
		for (uint32_t side = LEFT; side <= RIGHT; side++) {
			Vec across;
			aside = fmaxf(aside, fabsf(shin_aside(joint, side, hips.right, &across)));
		}
	}
	follower->aside = count ? within(aside + ASIDE_MORE, ASIDE_LEAST, ASIDE_MOST) : ASIDE_MOST;
}

// Which of the coach's poses the player's is most like, if it is like one: by how high the trunk is and by the limbs that are
// seen.
static void find_like(Follower *follower, const Vec joint[JOINTS])
{
	Posture ours;
	posture_of(joint, follower->body.size, &ours);
	float least = LIKE_MOST * LIKE_MOST;
	follower->like = NULL;
	for (uint32_t i = 0; i < follower->shown_count; i++) {
		const Vec *const theirs = follower->shown[i].part;
		const Vec higher = vec_sub(ours.part[POSTURE_HIGH], theirs[POSTURE_HIGH]);
		float sum = vec_dot(higher, higher);
		uint32_t seen = 3;
		for (uint32_t k = POSTURE_ARMS; k < POSTURE_PARTS; k++) {
			if (follower->held[posture_joint(k)] < 3.0f)
				continue;
			const Vec off = vec_sub(ours.part[k], theirs[k]);
			sum += vec_dot(off, off);
			seen++;
		}
		if (sum / (float)seen < least) {
			least = sum / (float)seen;
			follower->like = &follower->shown[i];
		}
	}
}

// What isn't seen goes where the coach has it, if the player does the same; else the hips go with the chest, and a shin
// straight on from its thigh or straight back. A little a round, so that whatever is seen is stronger.
static void relax(const Follower *follower, const Pull pulls[JOINTS], Vec joint[JOINTS])
{
	const Posture *const like = follower->like;
	const Basis chest = chest_of(joint);
	const Vec spine = vec_unit(vec_sub(joint[JOINT_CHEST], joint[JOINT_HIPS]), vec(0.0f, 1.0f, 0.0f));
	const Vec line = vec_sub(joint[JOINT_HIP + 1], joint[JOINT_HIP]);
	const Vec way = vec_square(like ? out_of(&chest, like->part[POSTURE_TWIST]) : chest.right, spine, line);
	const Vec off = vec_scale(vec_sub(vec_scale(way, vec_length(line)), line), 0.5f * HIPS_RELAX);
	joint[JOINT_HIP + 1] = vec_add(joint[JOINT_HIP + 1], off);
	joint[JOINT_HIP] = vec_sub(joint[JOINT_HIP], off);
	const Basis hips = hips_of(joint);
	for (uint32_t i = JOINT_ELBOW; i < JOINTS; i++) {
		const float unseen = 1.0f - 0.5f * pulls[i].weight;
		if (!hangs(i) || unseen <= 0.0f)
			continue;
		if (like) {
			const Vec hung = out_of(i < JOINT_HIP ? &chest : &hips, like->hung[i]);
			Vec there = vec_along(joint[i - 2], hung, follower->body.size);
			there.y = fmaxf(there.y, 0.03f);
			joint[i] = vec_mix(joint[i], there, RELAX * unseen);
		} else if (i == JOINT_ANKLE || i == JOINT_ANKLE + 1) {
			Vec across;
			const float aside = shin_aside(joint, i - JOINT_ANKLE, hips.right, &across);
			move_shin(joint, i - JOINT_ANKLE, across, -RELAX * unseen * aside);
		}
	}
}

// Bones as long as they are, knees that bend one way only and hardly aside, feet that point forward, and nothing under the
// floor.
static void hold_together(Vec joint[JOINTS], float size, float aside_most)
{
	for (uint32_t i = 0; i < sizeof bones / sizeof bones[0]; i++)
		hold(&bones[i], 0, size, joint);
	const Basis hips = basis_of(joint[JOINT_HIP], joint[JOINT_HIP + 1], joint[JOINT_HIPS], joint[JOINT_CHEST]);
	for (uint32_t side = LEFT; side <= RIGHT; side++) {
		for (uint32_t i = 0; i < sizeof limb_bones / sizeof limb_bones[0]; i++)
			hold(&limb_bones[i], side, size, joint);
		const Vec hip = joint[JOINT_HIP + side];
		const Vec whole = vec_sub(joint[JOINT_ANKLE + side], hip);
		const Vec knee = vec_sub(joint[JOINT_KNEE + side], hip);
		const float at = vec_dot(knee, whole) / (vec_dot(whole, whole) + 1e-6f);
		const float ahead = vec_dot(vec_along(knee, whole, -at), hips.forward);
		if (ahead < 0.0f)
			joint[JOINT_KNEE + side] = vec_along(joint[JOINT_KNEE + side], hips.forward, -0.7f * ahead);
		Vec across;
		const float aside = shin_aside(joint, side, hips.right, &across);
		if (fabsf(aside) > aside_most * size)
			move_shin(joint, side, across, -0.7f * (aside - copysignf(aside_most * size, aside)));
		// A foot goes the way the shin's front faces.
		const Vec shin = vec_unit(vec_sub(joint[JOINT_ANKLE + side], joint[JOINT_KNEE + side]), vec(0.0f, -1.0f, 0.0f));
		const Vec front = vec_square(vec_along(vec_along(knee, whole, -at), hips.forward, 0.05f), shin, hips.forward);
		const float toes = vec_dot(vec_sub(joint[JOINT_TOE + side], joint[JOINT_ANKLE + side]), front);
		if (toes < 0.02f * size)
			joint[JOINT_TOE + side] = vec_along(joint[JOINT_TOE + side], front, 0.02f * size - toes);
	}
	for (uint32_t i = 0; i < JOINTS; i++)
		joint[i].y = fmaxf(joint[i].y, 0.03f);
}

// The way of the lens's own directions in the room.
static Vec from_lens(const Outline *outline, Vec way)
{
	return vec(vec_dot(way, outline->right), vec_dot(way, outline->up), -vec_dot(way, outline->away));
}

// How wrongly a place of a cone's axis stands in the picture, 0 to 1, and how it would have to move: back, where it is
// before the skin that is seen; sideways to the player, where the sensor has looked through it. Something else that is
// nearer than it hides it, and then nothing is known.
static float misplaced(const Follower *follower, const Outline *outline, Vec at, float r, Vec *move)
{
	float column;
	float row;
	float far;
	*move = vec(0.0f, 0.0f, 0.0f);
	if (!outline_seen_at(outline, at, &column, &row, &far))
		return 0.0f;
	const uint32_t place = (uint32_t)(row + 0.5f) * DEPTH_COLUMNS + (uint32_t)(column + 0.5f);
	const float measured = (float)outline->mm[place] / 1000.0f;
	if (outline->player[place]) {
		const float before = measured + 0.4f * r - far;
		if (before <= 0.0f)
			return 0.0f;
		const Vec ray = vec_scale(vec_sub(at, vec(0.0f, outline->high, 0.0f)), 1.0f / far);
		*move = vec_scale(ray, fminf(before + 0.3f * r, 0.25f));
		return fminf(before / 0.10f, 1.0f);
	}
	const uint32_t nearest = follower->nearest[place];
	if (nearest == NOWHERE)
		return 0.0f;
	const float across = column - (float)(nearest % DEPTH_COLUMNS);
	const float down = row - (float)(nearest / DEPTH_COLUMNS);
	const float apart = sqrtf(across * across + down * down);
	if (measured > 0.0f ? measured < far - r + 0.07f : apart < 2.5f)
		return 0.0f;
	float x0;
	float x1;
	float unused;
	depth_place(0.0f, 0.0f, far * 1000.0f, &x0, &unused, &unused);
	depth_place(1.0f, 0.0f, far * 1000.0f, &x1, &unused, &unused);
	const float cell = x0 - x1;
	const float most = fminf(1.0f, 0.25f / (apart * cell + 1e-6f));
	*move = from_lens(outline, vec(across * cell * most, down * cell * most, 0.0f));
	return fminf(apart / 3.0f, 1.0f);
}

// Moves the joints out of where the sensor has seen that nothing is; or, without `joint`, only says how wrongly the
// cones from `first` to `last` stand, 0 to 1.
static float keep_out(const Follower *follower, const Outline *outline, const Laid laid[CONES], uint32_t first, uint32_t last,
	Vec *joint)
{
	Pull pulls[JOINTS] = { { .weight = 0.0f } };
	float wrong = 0.0f;
	for (uint32_t cone = first; cone <= last; cone++) {
		for (uint32_t i = 0; i < ALONG; i++) {
			const float t = 0.1f + 0.3f * (float)i;
			const Vec at = vec_along(laid[cone].from, laid[cone].along, t);
			Vec move;
			wrong += misplaced(follower, outline, at, laid[cone].r + laid[cone].more * t, &move);
			if (joint)
				give(pulls, cone, t, move, 1.0f);
		}
	}
	for (uint32_t i = 0; joint && i < JOINTS; i++) {
		if (pulls[i].weight > 0.0f)
			joint[i] = vec_along(joint[i], pulls[i].sum, 0.7f / pulls[i].weight);
	}
	return wrong / (float)((last - first + 1) * ALONG);
}

// By how much two cones are nearer to each other than two limbs can be, metres, or 0; with the places along them that
// are nearest, and the way from the second to the first.
static float overlap(const Laid *one, const Laid *other, float *s, float *t, Vec *way)
{
	const Vec from = vec_sub(one->from, other->from);
	const float both = vec_dot(one->along, other->along);
	const float mine = vec_dot(one->along, from);
	const float theirs = vec_dot(other->along, from);
	const float whole = 1.0f / (one->per * other->per) - both * both;
	*s = whole > 1e-5f ? within((both * theirs - mine / other->per) / whole, 0.0f, 1.0f) : 0.5f;
	*t = within((both * *s + theirs) * other->per, 0.0f, 1.0f);
	*s = within((both * *t - mine) * one->per, 0.0f, 1.0f);
	const Vec apart = vec_sub(vec_along(from, one->along, *s), vec_scale(other->along, *t));
	// Skin gives way, and nobody is as round as a cone.
	const float least = 0.7f * (one->r + one->more * *s + other->r + other->more * *t);
	const float length = vec_length(apart);
	*way = vec_unit(apart, vec(0.0f, 0.0f, 1.0f));
	return length < least ? least - length : 0.0f;
}

// Two legs can't be in one place: from the knees down they are pushed apart, else one lies in the other where only one
// is seen.
static void part_legs(Vec joint[JOINTS], float size)
{
	Laid laid[CONES];
	lay(joint, size, laid);
	Pull pulls[JOINTS] = { { .weight = 0.0f } };
	bool any = false;
	for (uint32_t i = LEG_CONES + 1; i <= LEG_CONES + 2; i++) {
		for (uint32_t k = LEG_CONES + 4; k <= LEG_CONES + 5; k++) {
			float s;
			float t;
			Vec way;
			const float by = overlap(&laid[i], &laid[k], &s, &t, &way);
			if (by <= 0.0f)
				continue;
			give(pulls, i, s, vec_scale(way, 0.5f * by), 1.0f);
			give(pulls, k, t, vec_scale(way, -0.5f * by), 1.0f);
			any = true;
		}
	}
	for (uint32_t i = 0; any && i < JOINTS; i++) {
		if (pulls[i].weight > 0.0f)
			joint[i] = vec_along(joint[i], pulls[i].sum, 1.0f / pulls[i].weight);
	}
}

// How much of a limb lies in the other one of its kind, 0 to 1.
static float lies_in_other(const Laid laid[CONES], uint32_t first, uint32_t cones_each, uint32_t side)
{
	const uint32_t others = side == LEFT ? first + cones_each : first - cones_each;
	float most = 0.0f;
	for (uint32_t i = 1; i < cones_each; i++) {
		for (uint32_t k = 1; k < cones_each; k++) {
			float s;
			float t;
			Vec way;
			const float by = overlap(&laid[first + i], &laid[others + k], &s, &t, &way);
			most = fmaxf(most, by / (0.7f * (laid[first + i].r + laid[others + k].r)));
		}
	}
	return fminf(most, 1.0f);
}

static bool legs_unseen(const Outline *outline)
{
	return outline->low > LEGS_UNSEEN && !outline->low_cut && outline->floor != FLOOR_SUPPOSED;
}

// Puts the feet of somebody whose legs can't be seen under their hips, unless they were near enough already.
static void place_feet(Follower *follower, const Vec joint[JOINTS])
{
	const float size = follower->body.size;
	const Vec line = vec_sub(joint[JOINT_SHOULDER + RIGHT], joint[JOINT_SHOULDER + LEFT]);
	const Vec right = vec_unit(vec(line.x, 0.0f, line.z), vec(1.0f, 0.0f, 0.0f));
	const Vec hips = joint[JOINT_HIPS];
	const Vec between = vec_mix(follower->foot[LEFT], follower->foot[RIGHT], 0.5f);
	const float apart = hypotf(follower->foot[RIGHT].x - follower->foot[LEFT].x, follower->foot[RIGHT].z - follower->foot[LEFT].z);
	const float stay = (hips.y > HIPS_UPRIGHT * size ? FEET_STAY_UPRIGHT : FEET_STAY) * size;
	const bool there = hypotf(between.x - hips.x, between.z - hips.z) < stay && apart > 0.10f * size && apart < 0.9f * size;
	if (there)
		return;
	for (int side = LEFT; side <= RIGHT; side++) {
		follower->foot[side] = vec_along(hips, right, (side == LEFT ? -0.11f : 0.11f) * size);
		follower->foot[side].y = 0.085f * size;
	}
	follower->ahead = vec(-right.z, 0.0f, right.x);
}

// Draws ankles and toes that nothing is seen of to where the player's feet must be.
static void stand_on_feet(const Follower *follower, const Vec joint[JOINTS], Pull pulls[JOINTS])
{
	const float size = follower->body.size;
	for (uint32_t side = LEFT; side <= RIGHT; side++) {
		if (pulls[JOINT_ANKLE + side].weight + pulls[JOINT_TOE + side].weight > 2.0f)
			continue;
		Vec toe = vec_along(follower->foot[side], follower->ahead, 0.14f * size);
		toe.y = 0.04f * size;
		pulls[JOINT_ANKLE + side] = (Pull){ vec_scale(vec_sub(follower->foot[side], joint[JOINT_ANKLE + side]), 4.0f), 4.0f };
		pulls[JOINT_TOE + side] = (Pull){ vec_scale(vec_sub(toe, joint[JOINT_TOE + side]), 4.0f), 4.0f };
	}
}

// Pulls the figure onto the points.
static void fit(Follower *follower, const Outline *outline, Vec joint[JOINTS], uint32_t rounds, float loose)
{
	const float size = follower->body.size;
	Points *const points = &follower->points;
	const bool unseen = legs_unseen(outline);
	if (unseen)
		place_feet(follower, joint);
	Vec last[JOINTS];
	memset(last, 0, sizeof last);
	for (uint32_t round = 0; round < rounds; round++) {
		const float left = 1.0f - (float)round / (float)rounds;
		Laid laid[CONES];
		lay(joint, size, laid);
		Pull pulls[JOINTS] = { { .weight = 0.0f } };
		gather(points, laid, round % SEARCH_EVERY == 0, 0.030f + loose * left, 0.09f + 3.0f * loose * left, pulls);
		for (uint32_t i = 0; i < JOINTS; i++)
			follower->held[i] = pulls[i].weight;
		if (unseen)
			stand_on_feet(follower, joint, pulls);
		for (uint32_t i = 0; i < JOINTS; i++) {
			last[i] = vec_along(vec_scale(pulls[i].sum, 1.0f / (pulls[i].weight + 0.7f)), last[i], 0.5f);
			joint[i] = vec_add(joint[i], last[i]);
		}
		relax(follower, pulls, joint);
		if (round % 2 == 0) {
			lay(joint, size, laid);
			(void)keep_out(follower, outline, laid, 0, CONES - 1, joint);
			part_legs(joint, size);
		}
		hold_together(joint, size, follower->aside);
	}
	for (uint32_t i = 0; i < 4; i++)
		hold_together(joint, size, follower->aside);
}

static float nearest_cone(const Laid laid[CONES], Vec point, Vec way, uint32_t first, uint32_t last, uint32_t *which)
{
	float best = 1e9f;
	for (uint32_t cone = first; cone <= last; cone++) {
		float t;
		Vec pull;
		const float off = touch(&laid[cone], point, way, &t, &pull);
		if (off < best) {
			best = off;
			*which = cone;
		}
	}
	return best;
}

// How badly a pose fits all that is seen of the player, and how much of it stands where nothing is.
static float judge(const Follower *follower, const Outline *outline, const Vec joint[JOINTS])
{
	const Points *const sample = &follower->sample;
	Laid laid[CONES];
	lay(joint, follower->body.size, laid);
	float sum = 0.0f;
	for (uint32_t i = 0; i < sample->count; i++) {
		uint32_t which;
		const float off = nearest_cone(laid, point_at(sample, i), sample->way[i], 0, CONES - 1, &which) / 0.10f;
		sum += fminf(off * off, 1.0f);
	}
	return sum / (float)(sample->count ? sample->count : 1) +
		0.8f * keep_out(follower, outline, laid, 0, CONES - 1, NULL);
}

// Whether the sensor says nothing of a place where it has seen the room before; or, of somebody who would hang in the air
// otherwise, of one where it is only not known to be silent.
static bool silent(const Outline *outline, uint32_t place)
{
	return !outline->mm[place] && outline->room[place] != OUTLINE_SILENT && (outline->room[place] || legs_unseen(outline));
}

// Whether something may stand there that swallows the sensor's light, black trousers say: nothing is said of it, nor of what is
// around it.
static bool may_be_dark(const Outline *outline, uint32_t place)
{
	const uint32_t column = place % DEPTH_COLUMNS;
	const uint32_t row = place / DEPTH_COLUMNS;
	if (!silent(outline, place) || column == 0 || column == DEPTH_COLUMNS - 1 || row == 0 || row == DEPTH_ROWS - 1)
		return false;
	const uint32_t beside[4] = { place - 1, place + 1, place - DEPTH_COLUMNS, place + DEPTH_COLUMNS };
	uint32_t dark = 0;
	for (uint32_t i = 0; i < 4; i++)
		dark += outline->player[beside[i]] || silent(outline, beside[i]);
	return dark >= 3;
}

// For each place of the picture the nearest that is the player's, or may be, by handing it on from neighbour to neighbour.
static void find_nearest(Follower *follower, const Outline *outline)
{
	static const int32_t before[4][2] = { { -1, 0 }, { 0, -1 }, { -1, -1 }, { 1, -1 } };
	uint16_t *const nearest = follower->nearest;
	for (uint32_t place = 0; place < OUTLINE_PLACES; place++)
		nearest[place] = outline->player[place] || may_be_dark(outline, place) ? (uint16_t)place : NOWHERE;
	for (int32_t pass = 1; pass >= -1; pass -= 2) {
		for (int32_t i = 0; i < OUTLINE_PLACES; i++) {
			const int32_t place = pass > 0 ? i : OUTLINE_PLACES - 1 - i;
			const int32_t column = place % DEPTH_COLUMNS;
			const int32_t row = place / DEPTH_COLUMNS;
			int32_t best = INT32_MAX;
			if (nearest[place] != NOWHERE) {
				const int32_t across = nearest[place] % DEPTH_COLUMNS - column;
				const int32_t down = nearest[place] / DEPTH_COLUMNS - row;
				best = across * across + down * down;
			}
			for (uint32_t k = 0; k < 4 && best > 0; k++) {
				const int32_t x = column + pass * before[k][0];
				const int32_t y = row + pass * before[k][1];
				if (x < 0 || y < 0 || x >= DEPTH_COLUMNS || y >= DEPTH_ROWS)
					continue;
				const uint16_t theirs = nearest[y * DEPTH_COLUMNS + x];
				if (theirs == NOWHERE)
					continue;
				const int32_t across = theirs % DEPTH_COLUMNS - column;
				const int32_t down = theirs / DEPTH_COLUMNS - row;
				if (across * across + down * down < best) {
					best = across * across + down * down;
					nearest[place] = theirs;
				}
			}
		}
	}
}

static void add_point(Points *points, const Outline *outline, uint32_t place, uint32_t cone)
{
	if (points->count >= POINTS_MAX)
		return;
	const uint32_t i = points->count++;
	points->x[i] = outline->x[place];
	points->y[i] = outline->y[place];
	points->z[i] = outline->z[place];
	points->way[i] = vec_unit(vec_sub(point_at(points, i), vec(0.0f, outline->high, 0.0f)), vec(0.0f, 0.0f, -1.0f));
	points->cone[i] = (uint8_t)cone;
}

// The points to go by: some for every cone, so that the thin ones aren't forgotten over the trunk, and what no cone
// explains above all.
static void choose_points(Follower *follower, const Outline *outline, const Vec joint[JOINTS])
{
	enum { SAMPLE = 240 };
	Laid laid[CONES];
	lay(joint, follower->body.size, laid);
	uint32_t of[CONES + 1] = { 0 };
	const Vec eye = vec(0.0f, outline->high, 0.0f);
	for (uint32_t place = 0; place < OUTLINE_PLACES; place++) {
		if (!outline->player[place])
			continue;
		const Vec at = vec(outline->x[place], outline->y[place], outline->z[place]);
		uint32_t which = 0;
		const float off = nearest_cone(laid, at, vec_unit(vec_sub(at, eye), vec(0.0f, 0.0f, -1.0f)), 0, CONES - 1, &which);
		follower->label[place] = (uint8_t)(off > 0.07f ? CONES : which);
		of[follower->label[place]]++;
	}
	follower->points.count = 0;
	follower->sample.count = 0;
	uint32_t gone[CONES + 1] = { 0 };
	uint32_t all = 0;
	const uint32_t every = outline->count / SAMPLE + 1;
	for (uint32_t place = 0; place < OUTLINE_PLACES; place++) {
		if (!outline->player[place])
			continue;
		const uint32_t cone = follower->label[place];
		const uint32_t many = quotas[cone] < of[cone] ? quotas[cone] : of[cone];
		if ((gone[cone]++ * many + follower->pictures * 7) % of[cone] < many)
			add_point(&follower->points, outline, place, cone < CONES ? cone : 0);
		if (all++ % every == follower->pictures % every)
			add_point(&follower->sample, outline, place, 0);
	}
}

// The person of a height who stands upright where the player is, their arms hanging or a controller held before them.
static void stand(const Follower *follower, const Outline *outline, bool holds, Vec joint[JOINTS])
{
	Pose pose;
	Skeleton skeleton;
	pose_stand(&pose);
	for (int side = LEFT; holds && side <= RIGHT; side++) {
		const float out = side == LEFT ? -1.0f : 1.0f;
		pose.arm[side] = (Limb){ .planted = true, .a = vec(0.08f * out, 1.0f, 0.30f), .b = vec(1.0f * out, -0.5f, -0.5f) };
	}
	figure_solve(&pose, &skeleton);
	follow_joints(&skeleton, joint);
	for (uint32_t i = 0; i < JOINTS; i++) {
		joint[i] = vec_scale(joint[i], follower->body.size);
		joint[i].x += outline->middle.x;
		// What is seen is the player's front.
		joint[i].z += outline->middle.z - 0.07f;
	}
}

// How the player's or a pose's places are spread over the floor: the way of the longest line, radians, and how many
// times as long as wide.
typedef struct {
	float x, z;
	float xx, xz, zz;
	float n;
} Spread;

static void spread_add(Spread *spread, float x, float z)
{
	spread->x += x;
	spread->z += z;
	spread->xx += x * x;
	spread->xz += x * z;
	spread->zz += z * z;
	spread->n += 1.0f;
}

static float spread_way(const Spread *spread, float *longer)
{
	const float x = spread->x / spread->n;
	const float z = spread->z / spread->n;
	const float xx = spread->xx / spread->n - x * x;
	const float xz = spread->xz / spread->n - x * z;
	const float zz = spread->zz / spread->n - z * z;
	const float middle = 0.5f * (xx + zz);
	const float half = sqrtf(0.25f * (xx - zz) * (xx - zz) + xz * xz);
	*longer = sqrtf((middle + half) / fmaxf(middle - half, 1e-5f));
	return 0.5f * atan2f(2.0f * xz, xx - zz);
}

// Whether a pose is one on the feet, or sitting up.
static bool is_upright(const Vec joint[JOINTS])
{
	return chest_of(joint).up.y > 0.5f;
}

// A pose of the coach's figure, as big as the player and where they are; a lying one along the player's own length,
// or, `about`, the other way round. On their feet everybody looks at the coach, and from behind they would look much the same.
static void put_try(const Follower *follower, const Outline *outline, const Skeleton *pose, bool about, Vec joint[JOINTS])
{
	follow_joints(pose, joint);
	Spread theirs = { .n = 0.0f };
	Spread ours = { .n = 0.0f };
	for (uint32_t i = 0; i < JOINTS; i++)
		spread_add(&theirs, joint[i].x, joint[i].z);
	for (uint32_t i = 0; i < follower->sample.count; i++)
		spread_add(&ours, follower->sample.x[i], follower->sample.z[i]);
	float their_length;
	float our_length;
	const float their_way = spread_way(&theirs, &their_length);
	const float our_way = spread_way(&ours, &our_length);
	const bool upright = is_upright(joint);
	float turn = 0.0f;
	if (!upright && their_length > 2.0f && our_length > 2.0f)
		turn = our_way - their_way;
	if (!upright && about)
		turn += 3.14159265f;
	const float x = theirs.x / theirs.n;
	const float z = theirs.z / theirs.n;
	float nearest = -1e9f;
	for (uint32_t i = 0; i < JOINTS; i++) {
		const float across = (joint[i].x - x) * follower->body.size;
		const float along = (joint[i].z - z) * follower->body.size;
		joint[i].x = outline->middle.x + across * cosf(turn) - along * sinf(turn);
		joint[i].y *= follower->body.size;
		joint[i].z = outline->middle.z - 0.05f + across * sinf(turn) + along * cosf(turn);
		nearest = fmaxf(nearest, joint[i].z);
	}
	// Of somebody who lies head first towards the sensor it sees the one end only, and that is the nearer one.
	for (uint32_t i = 0; !upright && i < JOINTS; i++)
		joint[i].z += outline->most.z - 0.04f - nearest;
}

// Ways to hold an arm or a leg, as the chest or the hips have them: outward, up and forward, for the upper half and the
// lower.
typedef struct {
	Vec upper, lower;
} Way;

static const Way arm_ways[] = {
	{ { 0.12f, -1.0f, 0.0f }, { 0.04f, -1.0f, 0.16f } },
	{ { 0.15f, -0.9f, 0.2f }, { -0.1f, 0.1f, 1.0f } },
	{ { 0.3f, -0.6f, 0.6f }, { -0.3f, 0.9f, 0.4f } },
	{ { 0.1f, -0.1f, 1.0f }, { 0.0f, 0.0f, 1.0f } },
	{ { 1.0f, 0.0f, 0.1f }, { 1.0f, 0.0f, 0.1f } },
	{ { 1.0f, 0.1f, -0.1f }, { -0.8f, 0.6f, 0.0f } },
	{ { 0.8f, -0.6f, -0.2f }, { -0.7f, -0.7f, 0.3f } },
	{ { 0.25f, 1.0f, 0.05f }, { 0.0f, 1.0f, 0.05f } },
	{ { 0.7f, 0.7f, 0.05f }, { 0.6f, 0.8f, 0.05f } },
	{ { 0.15f, -0.8f, -0.6f }, { 0.0f, -0.3f, 0.9f } },
};

static const Way leg_ways[] = {
	{ { 0.02f, -1.0f, 0.02f }, { 0.0f, -1.0f, 0.0f } },
	{ { 0.02f, -0.3f, 0.95f }, { 0.0f, -1.0f, 0.0f } },
	{ { 0.02f, -0.75f, 0.65f }, { 0.0f, -1.0f, -0.3f } },
	{ { 0.02f, -1.0f, 0.1f }, { 0.0f, 0.1f, -1.0f } },
	{ { 0.02f, -0.8f, -0.6f }, { 0.0f, -0.8f, -0.6f } },
	{ { 0.5f, -0.86f, 0.0f }, { 0.5f, -0.86f, 0.0f } },
};

typedef struct {
	uint32_t root, middle, end;
	float upper, lower;
	uint32_t first, last;
	const Way *ways;
	uint32_t way_count;
} LimbKind;

static const LimbKind arm_kind = { JOINT_SHOULDER, JOINT_ELBOW, JOINT_HAND, 0.280f, 0.325f, ARM_CONES, ARM_CONES + 1, arm_ways,
	sizeof arm_ways / sizeof arm_ways[0] };
static const LimbKind leg_kind = { JOINT_HIP, JOINT_KNEE, JOINT_ANKLE, 0.420f, 0.410f, LEG_CONES, LEG_CONES + 2, leg_ways,
	sizeof leg_ways / sizeof leg_ways[0] };

static Vec in_basis(const Basis *basis, Vec way, float side)
{
	return vec_unit(vec_along(vec_along(vec_scale(basis->right, way.x * side), basis->up, way.y), basis->forward, way.z),
		basis->up);
}

// Stretches a limb from where it hangs to `end`, or as near as it reaches, its joint towards `bend`.
static void reach(const LimbKind *kind, uint32_t side, float size, Vec end, Vec bend, Vec joint[JOINTS])
{
	const Vec root = joint[kind->root + side];
	const float upper = kind->upper * size;
	const float lower = kind->lower * size;
	const Vec whole = vec_sub(end, root);
	const Vec way = vec_unit(whole, vec(0.0f, -1.0f, 0.0f));
	const float far = fminf(fmaxf(vec_length(whole), 0.12f * size), (upper + lower) * 0.998f);
	const float along = (upper * upper - lower * lower + far * far) / (2.0f * far);
	const float out = sqrtf(fmaxf(upper * upper - along * along, 0.0f));
	joint[kind->middle + side] = vec_along(vec_along(root, way, along), vec_square(bend, way, vec(0.0f, 0.0f, 1.0f)), out);
	joint[kind->end + side] = vec_along(root, way, far);
}

static void set_toe(const Basis *hips, uint32_t side, float size, Vec joint[JOINTS])
{
	const Vec shin = vec_unit(vec_sub(joint[JOINT_ANKLE + side], joint[JOINT_KNEE + side]), vec(0.0f, -1.0f, 0.0f));
	const Vec front = vec_square(hips->forward, shin, hips->up);
	joint[JOINT_TOE + side] = vec_along(vec_along(joint[JOINT_ANKLE + side], front, 0.135f * size), shin, 0.055f * size);
}

// What of the player the limb should explain and doesn't: how far those points are from its cones, how much of it stands
// where nothing is, and how much of it where the other one already is.
static float judge_limb(const Follower *follower, const Outline *outline, const LimbKind *kind, uint32_t side,
	const Vec joint[JOINTS], const uint16_t rest[REST_MAX], uint32_t count)
{
	const uint32_t cones_each = kind->last - kind->first + 1;
	const uint32_t first = kind->first + side * cones_each;
	Laid laid[CONES];
	lay(joint, follower->body.size, laid);
	float sum = 0.0f;
	for (uint32_t i = 0; i < count; i++) {
		uint32_t which;
		const Vec point = point_at(&follower->points, rest[i]);
		const float off = nearest_cone(laid, point, follower->points.way[rest[i]], first, first + cones_each - 1, &which);
		sum += fminf(off / 0.16f, 1.0f);
	}
	// A few points say little.
	return sum / (float)(count > REST_LEAST ? count : REST_LEAST) +
		keep_out(follower, outline, laid, first, first + cones_each - 1, NULL) +
		0.3f * lies_in_other(laid, first, cones_each, side);
}

// Looks whether another way to hold a limb explains better what the rest of the figure leaves over, and takes it.
static bool better_limb(const Follower *follower, const Outline *outline, const LimbKind *kind, uint32_t side,
	Vec joint[JOINTS])
{
	const float size = follower->body.size;
	const uint32_t cones_each = kind->last - kind->first + 1;
	const uint32_t first = kind->first + side * cones_each;
	const Points *const points = &follower->points;
	Laid laid[CONES];
	lay(joint, size, laid);
	uint16_t rest[REST_MAX];
	uint32_t count = 0;
	Vec sum = vec(0.0f, 0.0f, 0.0f);
	Vec end = joint[kind->root + side];
	float farthest = 0.0f;
	const float whole = (kind->upper + kind->lower) * size;
	for (uint32_t i = 0; i < points->count && count < REST_MAX; i++) {
		const Vec point = point_at(points, i);
		uint32_t which;
		if (first > 0 && nearest_cone(laid, point, points->way[i], 0, first - 1, &which) < 0.055f)
			continue;
		if (first + cones_each < CONES &&
			nearest_cone(laid, point, points->way[i], first + cones_each, CONES - 1, &which) < 0.055f)
			continue;
		const float away = vec_length(vec_sub(point, joint[kind->root + side]));
		if (away > whole * 1.25f)
			continue;
		rest[count++] = (uint16_t)i;
		sum = vec_add(sum, point);
		if (away > farthest) {
			farthest = away;
			end = vec_along(point, points->way[i], 0.03f);
		}
	}
	const float now = judge_limb(follower, outline, kind, side, joint, rest, count);
	if (now < BETTER_BY)
		return false;
	const bool arm = kind->root == JOINT_SHOULDER;
	const Basis body = arm ? chest_of(joint) : hips_of(joint);
	const float outward = side == LEFT ? -1.0f : 1.0f;
	const Vec root = joint[kind->root + side];
	const Vec middle = vec_sub(vec_scale(sum, 1.0f / (float)(count ? count : 1)), vec_mix(root, end, 0.5f));
	const Vec bends[3] = { middle, arm ? in_basis(&body, vec(0.6f, -0.8f, 0.0f), outward) : body.forward,
		arm ? in_basis(&body, vec(0.8f, 0.6f, 0.0f), outward) : body.forward };
	float best = now;
	Vec kept[JOINTS];
	// Without a point to reach for, only the ways there are.
	const uint32_t reaches = count >= 5 ? 3 : 0;
	const uint32_t ways = kind->way_count + reaches + follower->shown_count;
	for (uint32_t i = 0; i < ways; i++) {
		Vec other[JOINTS];
		memcpy(other, joint, sizeof other);
		if (i < kind->way_count) {
			const Way *const way = &kind->ways[i];
			const Vec bent = vec_along(root, in_basis(&body, way->upper, outward), kind->upper * size);
			other[kind->middle + side] = bent;
			other[kind->end + side] = vec_along(bent, in_basis(&body, way->lower, outward), kind->lower * size);
		} else if (i < kind->way_count + reaches) {
			reach(kind, side, size, end, bends[i - kind->way_count], other);
		} else {
			const Posture *const shown = &follower->shown[i - kind->way_count - reaches];
			const Vec bent = vec_along(root, out_of(&body, shown->hung[kind->middle + side]), size);
			other[kind->middle + side] = bent;
			other[kind->end + side] = vec_along(bent, out_of(&body, shown->hung[kind->end + side]), size);
		}
		if (!arm)
			set_toe(&body, side, size, other);
		const float worth = judge_limb(follower, outline, kind, side, other, rest, count);
		if (worth < best) {
			best = worth;
			memcpy(kept, other, sizeof kept);
		}
	}
	if (best > now - BETTER_BY)
		return false;
	memcpy(joint, kept, sizeof kept);
	return true;
}

static bool better_limbs(const Follower *follower, const Outline *outline, Vec joint[JOINTS])
{
	// Legs that can't be seen are where the feet stand. They would only be raised to what the arms and the head leave over.
	const bool legs = !legs_unseen(outline);
	bool better = false;
	for (uint32_t side = LEFT; side <= RIGHT; side++) {
		better = better_limb(follower, outline, &arm_kind, side, joint) || better;
		better = (legs && better_limb(follower, outline, &leg_kind, side, joint)) || better;
	}
	return better;
}

void follow_start(Follower *follower)
{
	memset(follower, 0, sizeof *follower);
	follower->body.size = 1.0f;
	follower->body.off = 1.0f;
	follower->usual = 0.10f;
	follower->lost = LOST_MOST;
}

// Fits a start and takes it over if it comes out better than what there is by `margin`.
static void take_if_better(Follower *follower, const Outline *outline, Vec start[JOINTS], uint32_t rounds, float loose,
	float margin, Vec best[JOINTS], float *off)
{
	fit(follower, outline, start, rounds, loose);
	const float worth = judge(follower, outline, start);
	if (worth < *off - margin) {
		*off = worth;
		memcpy(best, start, sizeof(Vec) * JOINTS);
	}
}

// The size of somebody upright, by the top of their head; false where the picture ends below it, or the floor is a guess.
static bool measure(const Outline *outline, float *size)
{
	if (outline->top_cut || outline->floor < FLOOR_BY_FEET)
		return false;
	*size = within((outline->top + 0.01f) / TOP, 0.70f, 1.20f);
	return true;
}

// Whether somebody has their back to the sensor who isn't lying down.
static bool turned_away(const Vec joint[JOINTS])
{
	return is_upright(joint) && chest_of(joint).forward.z < -0.3f;
}

// Which of the other ways to begin comes next, of `all`. Only whoever lies may do so one way round or the other.
static uint32_t next_turn(Follower *follower, uint32_t count, uint32_t all)
{
	const uint32_t turn = follower->turn++ % all;
	const bool upright = turn / 2 < count && turn / 2 < follower->shown_count &&
		follower->shown[turn / 2].part[POSTURE_CHEST].y > 0.5f * LEAN;
	return turn % 2 && upright ? follower->turn++ % all : turn;
}

// One of the other ways to begin: a pose of the coach's, one way round or the other, or, last of all, upright. What isn't seen
// of it is where that pose has it.
static void begin(Follower *follower, const Outline *outline, const Skeleton *tries, uint32_t count, uint32_t turn,
	Vec start[JOINTS])
{
	const uint32_t which = turn / 2;
	if (which < count)
		put_try(follower, outline, &tries[which], turn % 2, start);
	else
		stand(follower, outline, turn % 2, start);
	follower->like = which < follower->shown_count ? &follower->shown[which] : NULL;
}

// A player who hasn't been followed so far: upright, or in one of the poses given.
static void find(Follower *follower, const Outline *outline, const Skeleton *tries, uint32_t count)
{
	enum { EACH = 2 };
	Vec best[JOINTS];
	Vec start[JOINTS];
	float off = 10.0f;
	float size;
	// Whoever is only lost for a moment may be sitting or bending down in this picture.
	if (follower->sized < SIZED_LEAST && outline->top > 1.1f && measure(outline, &size))
		follower->body.size = size;
	begin(follower, outline, tries, count, count * 2, start);
	choose_points(follower, outline, start);
	take_if_better(follower, outline, start, ROUNDS_FIRST, 0.06f, 0.0f, best, &off);
	// Each takes as long as a whole picture does as a rule, so the others have their turn in the next ones. Two of them on end are
	// the two ways round of one that lies, and either may fit well enough by itself.
	for (uint32_t i = 0; i < EACH && count > 0 && (off > 0.25f || !is_upright(best)); i++) {
		begin(follower, outline, tries, count, next_turn(follower, count, count * 2), start);
		take_if_better(follower, outline, start, ROUNDS_FIRST, 0.06f, 0.0f, best, &off);
	}
	follower->like = NULL;
	if (better_limbs(follower, outline, best)) {
		memcpy(start, best, sizeof start);
		off = 10.0f;
		take_if_better(follower, outline, start, ROUNDS, 0.05f, 0.0f, best, &off);
	}
	memcpy(follower->joint, best, sizeof best);
	memset(follower->speed, 0, sizeof follower->speed);
	memset(follower->smooth_speed, 0, sizeof follower->smooth_speed);
	memcpy(follower->body.joint, best, sizeof best);
	follower->body.off = off;
	follower->body.found = off < LOST_FROM;
	follower->settled = 0;
	follower->pictures++;
}

// Standing upright with the hands down, a player's height can be read off. Whoever sat, or waved, when they were first seen was
// taken for much smaller or taller than they are, and has to get out of that: a figure that is too short hangs from the head and
// doesn't reach the floor, and one that is too tall stands with its knees bent.
static void learn_size(Follower *follower, const Outline *outline)
{
	const Vec *const joint = follower->joint;
	const float size = follower->body.size;
	const bool hands_down = joint[JOINT_HAND].y < joint[JOINT_CHEST].y && joint[JOINT_HAND + 1].y < joint[JOINT_CHEST].y;
	// Whoever stands with their head out of the picture is seen whole only while they bend.
	if (outline->top_cut && hands_down)
		follower->head_out = HEAD_OUT_PICTURES;
	else if (follower->head_out > 0)
		follower->head_out--;
	// Before a sensor that is lifted or turned they seem to shrink or to grow.
	float measured;
	if (follower->head_out > 0 || outline->turns || !measure(outline, &measured))
		return;
	const bool known = follower->sized >= SIZED_LEAST;
	const float short_by = fmaxf(measured - size, 0.0f);
	const float toes = 0.08f + (known ? short_by : TOP * short_by);
	const float tall = known ? size : fminf(measured, size);
	const float legs = (known ? 0.79f : 0.74f) * tall;
	const bool upright = joint[JOINT_HEAD].y - joint[JOINT_HIPS].y > 0.62f * tall &&
		joint[JOINT_HIP].y - joint[JOINT_ANKLE].y > legs && joint[JOINT_HIP + 1].y - joint[JOINT_ANKLE + 1].y > legs &&
		fminf(joint[JOINT_TOE].y, joint[JOINT_TOE + 1].y) < toes;
	const float slope = fminf(joint[JOINT_ANKLE].y - joint[JOINT_TOE].y, joint[JOINT_ANKLE + 1].y - joint[JOINT_TOE + 1].y);
	const bool on_toes = known && slope > 0.09f * size;
	if (!upright || !hands_down || on_toes)
		return;
	follower->body.size += 0.04f * (measured - size);
	follower->sized += fabsf(measured - size) < 0.03f;
}

// The One Euro filter of Casiez, Roussel and Vogel, CHI 2012: what moves slowly is smoothed much, what moves fast
// little.
static void smooth(Follower *follower, float passed)
{
	const float share_speed = 1.0f / (1.0f + 1.0f / (6.2831853f * 1.0f * passed));
	for (uint32_t i = 0; i < JOINTS; i++) {
		const Vec speed = vec_scale(vec_sub(follower->joint[i], follower->body.joint[i]), 1.0f / passed);
		follower->smooth_speed[i] = vec_mix(follower->smooth_speed[i], speed, share_speed);
		const float often = 1.5f + 3.0f * vec_length(follower->smooth_speed[i]);
		const float share = 1.0f / (1.0f + 1.0f / (6.2831853f * often * passed));
		follower->body.joint[i] = vec_mix(follower->body.joint[i], follower->joint[i], share);
		follower->body.seen[i] = follower->held[i] / (follower->held[i] + 2.0f);
	}
}

// Whether one lies on their back where the other lies on their front. From the side that is hard to see, but nobody does a
// plank looking at the ceiling.
static bool other_way_up(const Vec one[JOINTS], const Vec other[JOINTS])
{
	const Basis mine = basis_of(one[JOINT_HIP], one[JOINT_HIP + 1], one[JOINT_HIPS], one[JOINT_CHEST]);
	const Basis theirs = basis_of(other[JOINT_HIP], other[JOINT_HIP + 1], other[JOINT_HIPS], other[JOINT_CHEST]);
	return mine.forward.y * theirs.forward.y < -0.1f;
}

// Whether one lies with the head where the other has the feet, more or less.
static bool other_way_round(const Vec one[JOINTS], const Vec other[JOINTS])
{
	const Vec mine = vec_sub(one[JOINT_CHEST], one[JOINT_HIPS]);
	const Vec theirs = vec_sub(other[JOINT_CHEST], other[JOINT_HIPS]);
	return !is_upright(one) && !is_upright(other) && mine.x * theirs.x + mine.z * theirs.z < 0.0f;
}

// Holds one of the other ways to begin against the figure that was followed, and takes it if it is better. Returns whether it
// was. What isn't seen of it is drawn to the coach's pose that the figure was like, not to its own: that speaks against a start
// that has left and right the wrong way round.
static bool try_other(Follower *follower, const Outline *outline, const Skeleton *tries, uint32_t count, uint32_t turn,
	Vec best[JOINTS], float *off)
{
	Vec start[JOINTS];
	float held[JOINTS];
	memcpy(held, follower->held, sizeof held);
	const Posture *const like = follower->like;
	begin(follower, outline, tries, count, turn, start);
	follower->like = like;
	const float before = *off;
	const bool wrong = other_way_up(best, start) || (turned_away(best) && !turned_away(start));
	// Nobody turns round on the mat from one picture to the next; but which way round they went down is seen only then. Where
	// everything fits but an arm, half as much wrong is much better.
	const bool turns = follower->settled >= SETTLED_LEAST && other_way_round(best, start);
	const float margin = wrong ? -0.02f : fminf(0.02f + 0.2f * before, 0.5f * before) + (turns ? 0.06f : 0.0f);
	take_if_better(follower, outline, start, ROUNDS, 0.05f, margin, best, off);
	if (*off == before)
		memcpy(follower->held, held, sizeof held);
	return *off != before;
}

static void go_on(Follower *follower, const Outline *outline, const Skeleton *tries, uint32_t count, float passed)
{
	Vec best[JOINTS];
	for (uint32_t i = 0; i < JOINTS; i++) {
		const Vec step = vec_scale(follower->speed[i], 0.8f * passed);
		const float far = vec_length(step);
		best[i] = vec_along(follower->joint[i], step, far > 0.25f ? 0.25f / far : 1.0f);
	}
	choose_points(follower, outline, best);
	find_like(follower, best);
	fit(follower, outline, best, ROUNDS, 0.05f);
	if (better_limbs(follower, outline, best))
		fit(follower, outline, best, ROUNDS_AGAIN, 0.03f);
	float off = judge(follower, outline, best);
	// Another start a picture while it fits worse than this player's does as a rule, and now and then anyway; and whoever isn't
	// where they were at all most likely stands elsewhere.
	const bool badly = off > 1.5f * follower->usual + 0.03f;
	const bool nowhere = off > NOWHERE_FROM;
	follower->usual += (off < follower->usual ? 0.20f : 0.01f) * (off - follower->usual);
	bool jumped = nowhere && try_other(follower, outline, tries, count, count * 2, best, &off);
	if (badly || follower->pictures % 4 == 0) {
		const uint32_t turn = next_turn(follower, count, count > 0 ? count * 2 + 1 : 2);
		jumped = try_other(follower, outline, tries, count, turn, best, &off) || jumped;
	}
	follower->settled = jumped ? 0 : follower->settled + 1;
	follower->labelled = !jumped;
	for (uint32_t i = 0; i < JOINTS; i++) {
		// Where the figure was begun anew, or an arm put another way, nothing has moved.
		const Vec way = vec_sub(best[i], follower->joint[i]);
		const Vec speed = vec_scale(way, jumped || vec_length(way) > FASTEST * passed ? 0.0f : 1.0f / passed);
		follower->speed[i] = vec_mix(follower->speed[i], speed, 0.6f);
	}
	memcpy(follower->joint, best, sizeof best);
	follower->body.off += 0.3f * (off - follower->body.off);
	follower->body.found = follower->body.off < LOST_FROM;
	follower->pictures++;
}

bool follow_take(Follower *follower, const Outline *outline, const Skeleton *tries, uint32_t count, float passed)
{
	passed = fminf(fmaxf(passed, 0.010f), 0.200f);
	follower->labelled = false;
	// Whoever somebody walks past is still there, and does what can't be told.
	if (outline->hidden > HIDDEN_MUCH)
		return follower->body.found;
	if (!outline->seen || outline->count < COUNT_LEAST) {
		if (++follower->lost > LOST_MOST) {
			follower->body.found = false;
			follower->sized = 0;
		}
		return follower->body.found;
	}
	follower->lost = 0;
	// Whoever has only now become the player and stands elsewhere is another, of another size.
	if (outline->since == 0 && vec_length(vec_sub(outline->middle, follower->joint[JOINT_HIPS])) > ELSEWHERE) {
		follower->body.found = false;
		follower->body.size = 1.0f;
		follower->sized = 0;
		follower->head_out = 0;
	}
	find_nearest(follower, outline);
	look_at_coach(follower, tries, count);
	if (!follower->body.found) {
		find(follower, outline, tries, count);
		return follower->body.found;
	}
	go_on(follower, outline, tries, count, passed);
	if (outline->hidden <= 0.0f)
		learn_size(follower, outline);
	smooth(follower, passed);
	if (!legs_unseen(outline)) {
		follower->foot[LEFT] = follower->joint[JOINT_ANKLE + LEFT];
		follower->foot[RIGHT] = follower->joint[JOINT_ANKLE + RIGHT];
		const Vec line = vec_sub(follower->joint[JOINT_SHOULDER + RIGHT], follower->joint[JOINT_SHOULDER + LEFT]);
		follower->ahead = vec_unit(vec(-line.z, 0.0f, line.x), vec(0.0f, 0.0f, 1.0f));
	}
	return follower->body.found;
}

bool follow_is_trunk(const Follower *follower, uint32_t place)
{
	return follower->label[place] < ARM_CONES;
}

bool follow_fits(const Follower *follower)
{
	return follower->body.found && follower->lost <= LOST_SOME && follower->body.off <= FITS_MOST;
}

uint32_t follow_part(const Follower *follower, uint32_t place)
{
	return follower->labelled ? cone_part[follower->label[place]] : PART_NONE;
}

bool follow_hidden(const Follower *follower, const Outline *outline)
{
	return follower->body.found && outline->hidden > HIDDEN_MUCH;
}

uint32_t follow_limbs(const Follower *follower, OutlineLimb limbs[OUTLINE_LIMBS])
{
	_Static_assert((int)CONES == (int)OUTLINE_LIMBS, "a limb for each cone");
	if (!follow_fits(follower))
		return 0;
	Laid laid[CONES];
	lay(follower->joint, follower->body.size, laid);
	for (uint32_t i = 0; i < CONES; i++)
		limbs[i] = (OutlineLimb){ laid[i].from, vec_add(laid[i].from, laid[i].along), fmaxf(laid[i].r, laid[i].r + laid[i].more) };
	return CONES;
}
