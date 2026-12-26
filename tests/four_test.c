// Holds the four-at-a-time code (src/four.h, src/touch.c) against the same said plainly, one number after the other, on
// GitHub's machine. There the compiler's own vectors stand in for the console's instructions.

#include <math.h>
#include <stdio.h>
#include <string.h>
#ifdef FOUR_CHECKED
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "../src/app_log.h"
#include "../src/four.h"
#include "../src/touch.h"

enum { ROUNDS = 2000 };

static uint32_t seed = 12345;

// 0 to under 1.
static float chance(void)
{
	seed = seed * 1664525u + 1013904223u;
	return (float)(seed >> 8) / 16777216.0f;
}

static float between(float least, float most)
{
	return least + (most - least) * chance();
}

// Whether two numbers are the same but for the last bits.
static bool like(float a, float b)
{
	return fabsf(a - b) <= 2e-6f * fmaxf(fabsf(a), fabsf(b));
}

static void test_numbers(void)
{
	bool plain = true;
	bool picks = true;
	bool overs = true;
	bool wholes = true;
	bool sums = true;
	bool bounds = true;
	bool singles = true;
	for (uint32_t round = 0; round < ROUNDS; round++) {
		_Alignas(16) float n[4][4];
		for (uint32_t i = 0; i < 16; i++) {
			const float large = powf(10.0f, floorf(between(-3.0f, 4.0f)));
			n[i / 4][i % 4] = i % 5 == 0 ? floorf(between(-9.0f, 9.0f)) : between(-1.0f, 1.0f) * large;
		}
		n[1][round % 4] = n[0][round % 4];
		const Four a = four_load(n[0]);
		const Four b = four_load(n[1]);
		const Four c = four_load(n[2]);
		const Four d = four_load(n[3]);
		_Alignas(16) float got[9][4];
		four_store(a, got[0]);
		four_store(four_least(a, b), got[1]);
		four_store(four_most(a, b), got[2]);
		four_store(four_size(a), got[3]);
		four_store(four_each(a, 2), got[4]);
		four_store(four_all(n[1][3]), got[5]);
		const FourBits more = four_more(a, b);
		four_store(four_pick(more, a, b), got[6]);
		four_store(four_only(a, more), got[7]);
		four_store(four_but(a, more), got[8]);
		_Alignas(16) uint32_t bits[4][4];
		four_store_bits(more, bits[0]);
		four_store_bits(four_pick_bits(more, four_load_bits(bits[0]), four_more(b, a)), bits[1]);
		four_store_bits(four_same((FourBits)a, (FourBits)b), bits[3]);
		bool any = false;
		for (uint32_t i = 0; i < 4; i++) {
			const float x = n[0][i];
			const float y = n[1][i];
			plain = plain && got[0][i] == x && got[1][i] == fminf(x, y) && got[2][i] == fmaxf(x, y) && got[3][i] == fabsf(x) &&
				got[4][i] == n[0][2] && got[5][i] == n[1][3];
			picks = picks && bits[0][i] == (x > y ? UINT32_MAX : 0) && got[6][i] == (x > y ? x : y) &&
				got[7][i] == (x > y ? x : 0.0f) && got[8][i] == (x > y ? 0.0f : x) && bits[1][i] == (x != y ? UINT32_MAX : 0) &&
				bits[3][i] == (memcmp(&n[0][i], &n[1][i], sizeof x) ? 0 : UINT32_MAX);
			any = any || x > y;
		}
		picks = picks && four_any(more) == any;
		four_store(four_over(four_size(a) + four_all(0.001f)), got[0]);
		four_store(four_over_root(four_size(a) + four_all(1e-10f)), got[1]);
		four_store_bits(four_whole(four_size(a)), bits[2]);
		four_store(four_from_whole(four_load_bits(bits[2])), got[2]);
		four_store(four_first(a, b), got[3]);
		four_store(four_last(a, b), got[4]);
		four_store(four_sums(a, b, c, d), got[5]);
		four_store(four_leasts(a, b, c, d), got[6]);
		four_store(four_mosts(a, b, c, d), got[7]);
		four_store(four_slid(a, b, 3), got[8]);
		for (uint32_t i = 0; i < 4; i++) {
			const float size = fabsf(n[0][i]);
			overs = overs && like(got[0][i], 1.0f / (size + 0.001f)) && like(got[1][i], 1.0f / sqrtf(size + 1e-10f));
			wholes = wholes && bits[2][i] == (uint32_t)size && got[2][i] == floorf(size);
			sums = sums && got[3][i] == n[i % 2][i / 2] && got[4][i] == n[i % 2][2 + i / 2] &&
				got[8][i] == n[(3 + i) / 4][(3 + i) % 4] && fabsf(got[5][i] - (n[i][0] + n[i][1] + n[i][2] + n[i][3])) <=
					1e-6f * (fabsf(n[i][0]) + fabsf(n[i][1]) + fabsf(n[i][2]) + fabsf(n[i][3]));
			bounds = bounds && got[6][i] == fminf(fminf(n[i][0], n[i][1]), fminf(n[i][2], n[i][3])) &&
				got[7][i] == fmaxf(fmaxf(n[i][0], n[i][1]), fmaxf(n[i][2], n[i][3]));
		}
		// One from anywhere, and four from so many bytes on.
		four_store(four_each(four_load_one(&n[round % 16 / 4][round % 4]), 0), got[0]);
		four_store(four_load_on(n[0], four_unknown(16 * (round % 4))), got[1]);
		four_store(four_each(b, 0), got[2]);
		four_store(four_each(b, 1), got[3]);
		four_store(four_each(b, 3), got[4]);
		for (uint32_t i = 0; i < 4; i++)
			singles = singles && got[0][i] == n[round % 16 / 4][round % 4] && got[1][i] == n[round % 4][i] && got[2][i] == n[1][0] &&
				got[3][i] == n[1][1] && got[4][i] == n[1][3];
	}
	app_check("four: the lesser, the greater, the size, one of them and one for all", plain);
	app_check("four: what is more or the same, and picking by that", picks);
	app_check("four: one over a number, and over its root", overs);
	app_check("four: whole numbers and back", wholes);
	app_check("four: in turn, slid over, and added up", sums);
	app_check("four: the least of each and the most", bounds);
	app_check("four: one from anywhere, four from farther on, and each of them for all", singles);
}

static void test_smalls(void)
{
	bool same = true;
	for (uint32_t round = 0; round < ROUNDS; round++) {
		_Alignas(16) int8_t n[16];
		for (uint32_t i = 0; i < 16; i++)
			n[i] = (int8_t)((int)between(0.0f, 256.0f) - 128);
		n[round % 16] = round % 2 ? -128 : 127;
		Four got[4];
		four_from_small(n, got);
		_Alignas(16) float to[4][4];
		for (uint32_t i = 0; i < 4; i++)
			four_store(got[i], to[i]);
		for (uint32_t i = 0; i < 16; i++)
			same = same && to[i / 4][i % 4] == (float)n[i];
	}
	app_check("four: sixteen numbers of 8 bits with their signs", same);
}

static void test_eights(void)
{
	bool same = true;
	bool halves = true;
	bool whole = true;
	for (uint32_t round = 0; round < ROUNDS; round++) {
		// Two of eight, one after the other.
		_Alignas(16) uint16_t n[16];
		uint32_t total = 0;
		for (uint32_t i = 0; i < 16; i++) {
			n[i] = i >= 8 && chance() < 0.2f ? n[i - 8] : (uint16_t)between(0.0f, 65536.0f);
			total += i < 8 ? n[i] : 0;
		}
		const uint16_t *const a = n;
		const uint16_t *const b = &n[8];
		const Eight one = eight_load(a);
		const Eight other = eight_load(b);
		const Eight alike = eight_same(one, other);
		_Alignas(16) uint16_t got[8][8];
		eight_store(eight_least(one, other), got[0]);
		eight_store(eight_most(one, other), got[1]);
		eight_store(eight_more(one, other), got[2]);
		eight_store(eight_pick(eight_more(one, other), one, eight_all(7)), got[3]);
		eight_store(alike, got[4]);
		eight_store(eight_load_loose(&n[round % 9]), got[5]);
		eight_store(eight_slid(one, other, 3), got[6]);
		_Alignas(16) uint32_t wide[4][4];
		four_store_bits(eight_first(one), wide[0]);
		four_store_bits(eight_last(one), wide[1]);
		four_store_bits(eight_first_which(alike), wide[2]);
		four_store_bits(eight_last_which(alike), wide[3]);
		// What is above the lower halves is left away.
		eight_store(eight_of(four_load_bits(wide[0]) | four_load_bits(wide[2]) << 16, four_load_bits(wide[1])), got[7]);
		bool any = false;
		for (uint32_t i = 0; i < 8; i++) {
			const uint16_t is = a[i] == b[i] ? UINT16_MAX : 0;
			any = any || is;
			same = same && got[0][i] == (a[i] < b[i] ? a[i] : b[i]) && got[1][i] == (a[i] < b[i] ? b[i] : a[i]) &&
				got[2][i] == (a[i] > b[i] ? UINT16_MAX : 0) && got[3][i] == (a[i] > b[i] ? a[i] : 7) && got[4][i] == is;
			halves = halves && wide[i / 4][i % 4] == a[i] && wide[2 + i / 4][i % 4] == (is ? UINT32_MAX : 0) && got[7][i] == a[i];
			whole = whole && got[5][i] == n[round % 9 + i] && got[6][i] == n[3 + i];
		}
		whole = whole && eight_any(alike) == any && eight_total(one) == total && !eight_any(eight_all(0)) &&
			four_total(four_whether(true)) == (uint32_t)-4;
	}
	app_check("four: eight small whole numbers", same);
	app_check("four: eight of them from twice four, and back", halves);
	app_check("four: eight from anywhere, slid over, added up, and whether there are any", whole);
}

static void test_sixteens(void)
{
	bool moved = true;
	bool same = true;
	for (uint32_t round = 0; round < ROUNDS; round++) {
		// Two of sixteen, one after the other.
		_Alignas(16) uint8_t n[32];
		for (uint32_t i = 0; i < 32; i++)
			n[i] = i >= 16 && chance() < 0.2f ? n[i - 16] : (uint8_t)between(0.0f, 256.0f);
		const uint8_t *const a = n;
		const uint8_t *const b = &n[16];
		const Sixteen one = sixteen_load(a);
		const Sixteen other = sixteen_load(b);
		const Sixteen more = sixteen_more(one, other);
		_Alignas(16) uint16_t wide[4][8];
		eight_store(sixteen_first(one), wide[0]);
		eight_store(sixteen_last(one), wide[1]);
		eight_store(sixteen_first_which(more), wide[2]);
		eight_store(sixteen_last_which(more), wide[3]);
		_Alignas(16) uint8_t got[8][16];
		sixteen_store(sixteen_of(sixteen_first(one) + eight_all(512), sixteen_last(other)), got[0]);
		sixteen_store(sixteen_slid(one, other, 15), got[1]);
		sixteen_store(sixteen_slid(one, other, 1) | sixteen_all(1), got[2]);
		sixteen_store(sixteen_most(one, other), got[3]);
		sixteen_store(more, got[4]);
		sixteen_store(sixteen_same(one, other), got[5]);
		sixteen_store(sixteen_pick(more, one, sixteen_all(7)), got[6]);
		sixteen_store(sixteen_look_up(one, other & sixteen_all(15)), got[7]);
		for (uint32_t i = 0; i < 16; i++) {
			const bool is_more = a[i] > b[i];
			moved = moved && wide[i / 8][i % 8] == a[i] && wide[2 + i / 8][i % 8] == (is_more ? UINT16_MAX : 0) &&
				got[0][i] == (i < 8 ? a[i] : b[i]) && got[1][i] == n[15 + i] && got[2][i] == (n[1 + i] | 1) &&
				got[7][i] == a[b[i] % 16];
			same = same && got[3][i] == (is_more ? a[i] : b[i]) && got[4][i] == (is_more ? UINT8_MAX : 0) &&
				got[5][i] == (a[i] == b[i] ? UINT8_MAX : 0) && got[6][i] == (is_more ? a[i] : 7);
		}
		// One of them is enough.
		_Alignas(16) uint8_t few[16] = { 0 };
		few[round % 16] = (uint8_t)(1u << round % 8);
		same = same && sixteen_any(sixteen_load(few)) && !sixteen_any(sixteen_all(0));
	}
	app_check("four: sixteen bytes", same);
	app_check("four: sixteen from twice eight and back, slid over, and looked up", moved);
}

// How far a point of the player's skin is from the cone's, metres; `t` is the place along the cone it belongs to, and
// `pull` how that place would have to move. Skin that is seen lies before the cone's axis, so where the axis is before the
// skin it has to go behind it.
static float touch(const TouchCone *cone, Vec point, Vec way, float *t, Vec *pull)
{
	const Vec from = vec_sub(point, cone->from);
	*t = fminf(fmaxf(vec_dot(from, cone->along) * cone->per, 0.0f), 1.0f);
	const Vec out = vec_along(from, cone->along, -*t);
	const float r = cone->r + cone->more * *t;
	const float length = sqrtf(vec_dot(out, out) + 1e-10f);
	if (vec_dot(out, way) > 0.2f * length) {
		*pull = vec_along(out, way, r);
		return vec_length(*pull);
	}
	*pull = vec_scale(out, (length - r) / length);
	return fabsf(length - r);
}

static const float HIGH = 0.9f;

// Somebody's limbs, or as good as: cones of a few decimetres about 2 m before the lens, one of them no longer than a point; and
// points on and about them.
static void make(TouchCone cones[TOUCH_CONES], TouchPoints *points, uint32_t count)
{
	for (uint32_t i = 0; i < TOUCH_CONES; i++) {
		TouchCone *const cone = &cones[i];
		cone->from = vec(between(-0.6f, 0.6f), between(0.1f, 1.6f), between(-2.2f, -1.8f));
		const float long_by = i == 7 ? 0.0f : 0.4f;
		cone->along = vec(between(-long_by, long_by), between(-long_by, long_by), between(-long_by, long_by));
		cone->r = between(0.03f, 0.1f);
		cone->more = between(-0.02f, 0.02f);
		cone->per = 1.0f / (vec_dot(cone->along, cone->along) + 1e-6f);
		cone->over = vec_scale(cone->along, cone->per);
	}
	points->count = count;
	for (uint32_t i = 0; i < count; i++) {
		const TouchCone *const near = &cones[(uint32_t)between(0.0f, TOUCH_CONES)];
		const Vec at = vec_along(near->from, near->along, between(-0.1f, 1.1f));
		points->x[i] = at.x + between(-0.12f, 0.12f);
		points->y[i] = at.y + between(-0.12f, 0.12f);
		points->z[i] = at.z + between(-0.12f, 0.12f);
	}
	touch_look(points, HIGH);
}

static Vec point_at(const TouchPoints *points, uint32_t i)
{
	return vec(points->x[i], points->y[i], points->z[i]);
}

static Vec way_to(const TouchPoints *points, uint32_t i)
{
	return vec_unit(vec_sub(point_at(points, i), vec(0.0f, HIGH, 0.0f)), vec(0.0f, 0.0f, -1.0f));
}

static float nearest_of(const TouchCone *cones, uint32_t first, uint32_t end, Vec point, Vec way)
{
	float best = 1000.0f;
	for (uint32_t i = first; i < end; i++) {
		float t;
		Vec pull;
		best = fminf(best, touch(&cones[i], point, way, &t, &pull));
	}
	return best;
}

static void test_nearest(void)
{
	static TouchPoints points;
	static TouchNearest nearest;
	TouchCone cones[TOUCH_CONES];
	bool ways = true;
	bool offs = true;
	bool which = true;
	bool some = true;
	bool numbered = true;
	for (uint32_t round = 0; round < ROUNDS / 10; round++) {
		make(cones, &points, round % (TOUCH_MOST + 1));
		touch_nearest(cones, &points, &nearest);
		const uint32_t first = round % TOUCH_CONES;
		const uint32_t end = first + round / 7 % (TOUCH_CONES + 1 - first);
		_Alignas(16) float off[TOUCH_ROOM];
		touch_nowhere(&points, off);
		touch_off(cones, first, end, &points, off);
		for (uint32_t i = 0; i < points.count; i++) {
			const Vec point = point_at(&points, i);
			const Vec way = way_to(&points, i);
			ways = ways && vec_length(vec_sub(way, vec(points.way_x[i], points.way_y[i], points.way_z[i]))) < 1e-5f;
			const float best = nearest_of(cones, 0, TOUCH_CONES, point, way);
			offs = offs && fabsf(nearest.off[i] - best) < 1e-5f;
			// Two may be as near as each other.
			which = which && nearest.cone[i] < TOUCH_CONES &&
				nearest_of(cones, nearest.cone[i], nearest.cone[i] + 1, point, way) < best + 1e-5f;
			some = some && fabsf(off[i] - nearest_of(cones, first, end, point, way)) < 1e-5f;
		}
	}
	// Whoever is farther off than anything, or nowhere, has a cone all the same: they are sorted by it.
	for (uint32_t i = 0; i < 3; i++) {
		make(cones, &points, 21);
		points.x[5 + i] = i == 0 ? 5000.0f : i == 1 ? -1e30f : NAN;
		memset(&nearest, 0xFF, sizeof nearest);
		touch_nearest(cones, &points, &nearest);
		for (uint32_t k = 0; k < points.count; k++)
			numbered = numbered && nearest.cone[k] < TOUCH_CONES;
	}
	app_check("touch: the way from the lens to a point", ways);
	app_check("touch: how far a point is from the nearest cone", offs);
	app_check("touch: which cone that is", which);
	app_check("touch: how far it is from the nearest of some", some);
	app_check("touch: whoever is nowhere has a cone all the same", numbered);
}

static bool same_pull(const TouchPull *one, const TouchPull *other)
{
	const float off = 2e-5f * (1.0f + other->weight);
	return vec_length(vec_sub(one->sum, other->sum)) < off && fabsf(one->weight - other->weight) < off;
}

static void test_asking(void)
{
	static TouchPoints points;
	static TouchNearest nearest;
	static TouchSorted sorted;
	TouchCone cones[TOUCH_CONES];
	bool kept = true;
	bool same = true;
	uint32_t behind = 0;
	uint32_t astray = 0;
	for (uint32_t round = 0; round < ROUNDS / 10; round++) {
		make(cones, &points, round % (TOUCH_MOST + 1));
		touch_nearest(cones, &points, &nearest);
		touch_sort(&points, nearest.cone, &sorted);
		uint32_t of[TOUCH_CONES] = { 0 };
		for (uint32_t i = 0; i < points.count; i++) {
			const uint32_t cone = nearest.cone[i];
			const uint32_t at = sorted.begin[cone] + of[cone]++;
			kept = kept && at < sorted.begin[cone + 1] && sorted.points.x[at] == points.x[i] &&
				sorted.points.y[at] == points.y[i] && sorted.points.z[at] == points.z[i] &&
				sorted.points.way_z[at] == points.way_z[i];
		}
		// The cones have moved on since each point looked for its own.
		for (uint32_t i = 0; i < TOUCH_CONES; i++)
			cones[i].from = vec_add(cones[i].from, vec(between(-0.05f, 0.05f), between(-0.05f, 0.05f), between(-0.05f, 0.05f)));
		const float sigma = between(0.03f, 0.09f);
		const float stray = between(0.05f, 0.20f);
		float outside[TOUCH_CONES];
		for (uint32_t i = 0; i < TOUCH_CONES; i++)
			outside[i] = round % 2 ? between(0.0f, 1.0f) : 1.0f;
		TouchAsked asked[TOUCH_CONES];
		touch_ask(cones, &sorted, sigma, stray, outside, asked);
		TouchAsked plain[TOUCH_CONES];
		memset(plain, 0, sizeof plain);
		for (uint32_t i = 0; i < points.count; i++) {
			const uint32_t cone = nearest.cone[i];
			const Vec way = way_to(&points, i);
			float t;
			Vec pull;
			const float off = touch(&cones[cone], point_at(&points, i), way, &t, &pull);
			if (off > stray) {
				astray++;
				continue;
			}
			behind += vec_dot(pull, way) > off * 0.99f;
			const float less = 1.0f / (1.0f + off * off / (6.0f * sigma * sigma));
			const Vec out = vec_sub(point_at(&points, i), vec_along(cones[cone].from, cones[cone].along, t));
			const bool before = vec_dot(out, way) > 0.2f * vec_length(out);
			const float beside = before || vec_dot(out, pull) < 0.0f ? 0.0f : off;
			const float weight = less * less * fmaxf(1.0f - beside * (1.0f - outside[cone]) / 0.015f, outside[cone]);
			plain[cone].all.sum = vec_along(plain[cone].all.sum, pull, weight);
			plain[cone].all.weight += weight;
			plain[cone].end.sum = vec_along(plain[cone].end.sum, pull, weight * t);
			plain[cone].end.weight += weight * t;
		}
		for (uint32_t i = 0; i < TOUCH_CONES; i++)
			same = same && same_pull(&asked[i].all, &plain[i].all) && same_pull(&asked[i].end, &plain[i].end);
	}
	app_check("touch: every point is with its cone, in order", kept);
	app_check("touch: some points lie behind an axis, and some astray", behind > 100 && astray > 100);
	app_check("touch: what the points ask of the cones", same);
}

#ifdef FOUR_CHECKED
// Whether a program ends that loads four numbers from so many on: off 16 bytes it must, else those that are built so prove nothing.
static bool ends_at(uint32_t on)
{
	_Alignas(16) static float numbers[8];
	const volatile uint32_t at = on;
	const pid_t pid = fork();
	if (pid == 0) {
		four_store(four_load(&numbers[at]), numbers);
		_exit(0);
	}
	int said = 0;
	return pid > 0 && waitpid(pid, &said, 0) == pid && WIFSIGNALED(said);
}

static void test_checked(void)
{
	app_check("four: an address off 16 bytes ends the program, and no other", ends_at(1) && ends_at(2) && !ends_at(0) && !ends_at(4));
}
#endif

int main(void)
{
#ifdef FOUR_CHECKED
	test_checked();
#endif
	test_numbers();
	test_smalls();
	test_eights();
	test_sixteens();
	test_nearest();
	test_asking();
	app_log_checks();
	uint32_t passed;
	uint32_t failed;
	app_check_counts(&passed, &failed);
	return failed == 0 ? 0 : 1;
}
