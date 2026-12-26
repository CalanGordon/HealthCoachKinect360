// Holds what the net looks at (src/glance.c) to what it is said to be: the player alone, as if from straight before them, however
// high the sensor stands and however it is tilted, their joints where they are. Then the net itself (src/net.c): what it says must be
// what the same sums give that are done plainly here, one number after the other, for nets of every kind; and what PyTorch made of the
// pictures beside it. And which way somebody is believed to face (src/facing.c), whatever single pictures say.

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "../src/figure.h"
#include "../src/follow.h"
#include "../src/glance.h"
#include "../src/glance_data.h"
#include "../src/moves.h"
#include "../src/net.h"
#include "../src/scene.h"
#include "../tools/sample.h"

static uint32_t passed;
static uint32_t failed;

static void check(bool good, const char *what)
{
	passed += good;
	failed += !good;
	if (!good)
		printf("FAIL: %s\n", what);
}

static const float CELL = (float)GLANCE_MM / 1000.0f / GLANCE_WIDE;

// Somebody at a point of a move before a sensor, looked at.
static bool look(const Scene *scene, MoveId move, float t, GlanceView *view, Vec joint[JOINTS])
{
	static Outline outline;
	static uint16_t mm[DEPTH_ROWS * DEPTH_COLUMNS];
	static bool player[DEPTH_ROWS * DEPTH_COLUMNS];
	Pose pose;
	Skeleton figure;
	Skeleton placed;
	move_pose(move, t, LEFT, &pose);
	figure_solve(&pose, &figure);
	scene_place(scene, &figure, &placed);
	follow_joints(&placed, joint);
	scene_see(scene, &placed, mm, player);
	outline_given(&outline, mm, scene_up(scene), scene->high, FLOOR_SEEN, player);
	return glance_look(&outline, view);
}

static uint32_t cell_of(const GlanceView *view, Vec at)
{
	const float column = (at.x - view->middle.x) / CELL + GLANCE_WIDE / 2;
	const float row = (view->middle.y - at.y) / CELL + GLANCE_WIDE / 2;
	return column < 0.0f || row < 0.0f || column >= GLANCE_WIDE || row >= GLANCE_WIDE ? GLANCE_CELLS
		: (uint32_t)row * GLANCE_WIDE + (uint32_t)column;
}

static void print(const GlanceView *view)
{
	for (uint32_t row = 0; row < GLANCE_WIDE; row += 2) {
		for (uint32_t column = 0; column < GLANCE_WIDE; column++) {
			const uint32_t cell = row * GLANCE_WIDE + column;
			putchar(view->plane[0][cell] > 0.0f ? "9876543210"[(int)(4.99f - 9.0f * fminf(fmaxf(view->plane[1][cell], -0.5f), 0.5f))]
				: view->plane[2][cell] > 0.75f ? '#' : view->plane[2][cell] > 0.25f ? '~' : '.');
		}
		putchar('\n');
	}
}

static void test_look(void)
{
	static const struct {
		const char *name;
		float high, down, away;
	} sensors[] = { { "as usual", 0.9f, 0.06f, 2.6f }, { "low, looking up", 0.60f, -0.12f, 1.8f },
		{ "high, looking down", 1.6f, 0.25f, 2.6f } };
	static GlanceView views[3];
	for (uint32_t i = 0; i < 3; i++) {
		Scene scene;
		scene_usual(&scene);
		scene.high = sensors[i].high;
		scene.down = sensors[i].down;
		scene.away = sensors[i].away;
		Vec joint[JOINTS];
		check(look(&scene, MOVE_SQUAT, 0.5f, &views[i], joint), "somebody is there to be looked at");
		printf("%s: middle %.2f %.2f %.2f, extras", sensors[i].name, views[i].middle.x, views[i].middle.y, views[i].middle.z);
		for (uint32_t k = 0; k < GLANCE_EXTRAS; k++)
			printf(" %.2f", views[i].extra[k]);
		printf("\n");
		print(&views[i]);
		// The head and the chest are behind the skin that is seen of them, by about as much as they are thick.
		static const uint32_t seen[] = { JOINT_HEAD, JOINT_CHEST, JOINT_KNEE, JOINT_KNEE + 1 };
		for (uint32_t k = 0; k < 4; k++) {
			const uint32_t cell = cell_of(&views[i], joint[seen[k]]);
			check(cell < GLANCE_CELLS && views[i].plane[0][cell] > 0.0f, "skin is seen before a joint");
			const float before = cell < GLANCE_CELLS ? views[i].plane[1][cell] - (joint[seen[k]].z - views[i].middle.z) : 9.0f;
			check(before > 0.0f && before < 0.16f, "a joint is a little behind the skin");
		}
	}
	// The same person looks the same from another height, where both see the same of them.
	uint32_t both = 0;
	float apart = 0.0f;
	for (uint32_t cell = 0; cell < GLANCE_CELLS; cell++) {
		const float across = ((float)(cell % GLANCE_WIDE) + 0.5f - GLANCE_WIDE / 2) * CELL;
		const float down = ((float)(cell / GLANCE_WIDE) + 0.5f - GLANCE_WIDE / 2) * CELL;
		const uint32_t there = cell_of(&views[2], vec(views[0].middle.x + across, views[0].middle.y - down, 0.0f));
		if (there >= GLANCE_CELLS || views[0].plane[0][cell] < 0.5f || views[2].plane[0][there] < 0.5f)
			continue;
		both++;
		apart += fabsf(views[0].plane[1][cell] + views[0].middle.z - views[2].plane[1][there] - views[2].middle.z);
	}
	printf("in %u cells as usual and from high up, %.3f m apart\n", both, both ? apart / (float)both : 0.0f);
	check(both > 100 && apart / (float)both < 0.05f, "it looks the same from another height");
}

// Which way somebody faces by where their joints are.
static void test_facing(void)
{
	static const struct {
		MoveId move;
		float t;
	} poses[] = { { MOVE_SQUAT, 0.0f }, { MOVE_SQUAT, 0.5f }, { MOVE_LUNGE, 0.25f }, { MOVE_FOLD, 0.5f }, { MOVE_HIGH_KNEES, 0.2f } };
	float worst = 0.0f;
	for (uint32_t i = 0; i < sizeof poses / sizeof *poses; i++) {
		for (int degrees = -165; degrees <= 180; degrees += 15) {
			Scene scene;
			scene_usual(&scene);
			scene.turned = (float)degrees * 3.14159265f / 180.0f;
			Pose pose;
			Skeleton figure;
			Skeleton placed;
			Vec joint[JOINTS];
			move_pose(poses[i].move, poses[i].t, LEFT, &pose);
			figure_solve(&pose, &figure);
			scene_place(&scene, &figure, &placed);
			follow_joints(&placed, joint);
			float turned = 9.0f;
			check(glance_facing(joint, &turned), "somebody on their feet faces some way");
			worst = fmaxf(worst, fabsf(remainderf(turned - scene.turned, 2.0f * 3.14159265f)));
		}
	}
	printf("facing by the joints is off by %.1f degrees at most\n", (double)(worst * 180.0f / 3.14159265f));
	check(worst < 0.2f, "their joints tell which way they face");
}

static void test_sample(void)
{
	static GlanceView view;
	static Sample sample;
	Scene scene;
	scene_usual(&scene);
	Vec joint[JOINTS];
	(void)look(&scene, MOVE_LUNGE, 0.25f, &view, joint);
	sample_look(&view, &sample);
	sample_tell(&view, joint, NULL, &sample);
	bool same = true;
	for (uint32_t cell = 0; cell < GLANCE_CELLS; cell++)
		same = same && fabsf((float)sample.seen[cell] / 255.0f - view.plane[0][cell]) < 0.003f &&
			fabsf((float)sample.nearer[cell] / 127.0f - view.plane[1][cell]) < 0.005f;
	check(same, "a sample holds what was looked at");
	check(fabsf(sample.joint[JOINT_HEAD][1] + view.middle.y - joint[JOINT_HEAD].y) < 1e-4f && sample.known[JOINT_HEAD] == 1.0f,
		"and where the joints are");
}

// The net ---------------------------------------------------------------------------------------------------------------

enum {
	// Numbers between two layers, bytes of a file, and layers of a net that is made up here.
	NUMBERS = 70000,
	FILE_BYTES = 1000000,
	MADE_LAYERS = 9,
	SAYS = GLANCE_TURNS + 1 + GLANCE_SIDES * JOINTS * 4,
	ALL_PLANES = 1,
	EACH_PLANE = 2,
	FULL = 3,
};

static uint32_t seed = 1;

static uint32_t any(uint32_t below)
{
	seed ^= seed << 13;
	seed ^= seed >> 17;
	seed ^= seed << 5;
	return (uint32_t)((uint64_t)seed * below >> 32);
}

// 0 to 1.
static float chance(void)
{
	return (float)any(1 << 20) / (1 << 20);
}

static uint32_t taken(const uint8_t **at, uint32_t bytes)
{
	uint32_t value = 0;
	while (bytes--)
		value = value << 8 | *(*at)++;
	return value;
}

static float taken_float(const uint8_t *at)
{
	const uint32_t bits = taken(&at, 4);
	float value;
	memcpy(&value, &bits, sizeof value);
	return value;
}

// What a net's file says of a picture, by the words of src/net.h and nothing else. Between two layers it is [row][column][plane].
static void run_plainly(const uint8_t *file, const NetShape *shape, const float *planes, const float *extras, float *says)
{
	static float in[NUMBERS], out[NUMBERS];
	const uint32_t cells = shape->wide * shape->wide;
	for (uint32_t i = 0; i < cells * shape->planes; i++)
		in[i] = planes[i % shape->planes * cells + i / shape->planes];
	const uint8_t *at = file + 8;
	uint32_t count = 0;
	bool fulls = false;
	for (uint32_t layers = taken(&at, 4); layers > 0; layers--) {
		const uint32_t kind = taken(&at, 1);
		const int size = (int)taken(&at, 1);
		const int step = (int)taken(&at, 1);
		const uint32_t after = taken(&at, 1);
		const uint32_t planes_in = taken(&at, 2);
		const uint32_t planes_out = taken(&at, 2);
		const int wide_in = (int)taken(&at, 2);
		const int wide_out = (int)taken(&at, 2);
		const uint8_t *const scale = at;
		const uint8_t *const added = scale + 4 * planes_out;
		const int8_t *const weights = (const int8_t *)added + 4 * planes_out;
		const uint32_t each = kind == EACH_PLANE ? 1 : planes_in;
		if (kind == FULL && !fulls)
			memcpy(&in[count], extras, shape->extras * sizeof *extras);
		fulls = kind == FULL;
		count = 0;
		for (int row = 0; row < wide_out; row++) {
			for (int column = 0; column < wide_out; column++) {
				for (uint32_t plane = 0; plane < planes_out; plane++) {
					const int8_t *weight = weights + plane * (uint32_t)(size * size) * each;
					double sum = 0.0;
					for (int y = row * step - size / 2; y <= row * step + size / 2; y++) {
						for (int x = column * step - size / 2; x <= column * step + size / 2; x++, weight += each) {
							if (y < 0 || x < 0 || y >= wide_in || x >= wide_in)
								continue;
							const float *const from = &in[(uint32_t)(y * wide_in + x) * planes_in + (kind == EACH_PLANE ? plane : 0)];
							for (uint32_t i = 0; i < each; i++)
								sum += (double)from[i] * weight[i];
						}
					}
					const float said = (float)(sum * taken_float(scale + 4 * plane) + taken_float(added + 4 * plane));
					out[count++] = after && said < 0.0f ? 0.0f : said;
				}
			}
		}
		memcpy(in, out, count * sizeof *in);
		at = (const uint8_t *)weights + (planes_out * (uint32_t)(size * size) * each + 3) / 4 * 4;
	}
	memcpy(says, in, count * sizeof *says);
}

typedef struct {
	uint32_t kind, size, step, after, out;
} Made;

typedef struct {
	uint8_t *at;
} Writer;

static void give(Writer *writer, uint32_t value, uint32_t bytes)
{
	while (bytes--)
		*writer->at++ = (uint8_t)(value >> 8 * bytes);
}

static void give_float(Writer *writer, float value)
{
	uint32_t bits;
	memcpy(&bits, &value, sizeof bits);
	give(writer, bits, 4);
}

// A net of such layers with weights by chance, so large that what comes out stays about as large as what goes in. Returns its file's
// length.
static uint32_t make_net(const Made *made, uint32_t layers, const NetShape *shape, uint8_t *file)
{
	Writer writer = { file };
	give(&writer, 0x474C4E31, 4);
	give(&writer, 0, 4);
	give(&writer, layers, 4);
	uint32_t wide = shape->wide;
	uint32_t planes = shape->planes;
	bool fulls = false;
	for (uint32_t i = 0; i < layers; i++) {
		const bool full = made[i].kind == FULL;
		const uint32_t in = full && !fulls ? wide * wide * planes + shape->extras : planes;
		const uint32_t wide_in = full ? 1 : wide;
		const uint32_t wide_out = (wide_in + made[i].step - 1) / made[i].step;
		fulls = full;
		give(&writer, made[i].kind, 1);
		give(&writer, made[i].size, 1);
		give(&writer, made[i].step, 1);
		give(&writer, made[i].after, 1);
		give(&writer, in, 2);
		give(&writer, made[i].out, 2);
		give(&writer, wide_in, 2);
		give(&writer, wide_out, 2);
		const uint32_t each = made[i].size * made[i].size * (made[i].kind == EACH_PLANE ? 1 : in);
		for (uint32_t k = 0; k < made[i].out; k++)
			give_float(&writer, (0.5f + chance()) / 50.0f / sqrtf((float)each));
		for (uint32_t k = 0; k < made[i].out; k++)
			give_float(&writer, 0.4f * chance() - 0.2f);
		const uint32_t count = each * made[i].out;
		for (uint32_t k = 0; k < (count + 3) / 4 * 4; k++)
			give(&writer, k < count ? any(255) - 127 : 0, 1);
		wide = wide_out;
		planes = made[i].out;
	}
	const uint32_t bytes = (uint32_t)(writer.at - file);
	writer.at = file + 4;
	give(&writer, bytes, 4);
	return bytes;
}

static _Alignas(16) float shown[GLANCE_CELLS * 6];
static _Alignas(16) float extras[16];

// Pictures with much that is empty, as those are that it looks at.
static void show_something(void)
{
	const uint32_t empty = any(4);
	for (uint32_t i = 0; i < sizeof shown / sizeof *shown; i++)
		shown[i] = i / 40 % 4 < empty || chance() < 0.2f ? 0.0f : 2.0f * chance() - 1.0f;
	for (uint32_t i = 0; i < sizeof extras / sizeof *extras; i++)
		extras[i] = 2.0f * chance() - 1.0f;
}

// By how much what it says is off at most, for the size of what is said.
static float held_to_plain(const uint8_t *file, const NetShape *shape)
{
	static float says[NUMBERS], plain[NUMBERS];
	show_something();
	memset(says, 0, sizeof says);
	net_run(shown, extras, says);
	run_plainly(file, shape, shown, extras, plain);
	float worst = 0.0f;
	for (uint32_t i = 0; i < shape->says; i++)
		worst = fmaxf(worst, fabsf(says[i] - plain[i]) / (1.0f + fabsf(plain[i])));
	return worst;
}

static uint8_t file[FILE_BYTES];

static uint32_t weights_of(const Made *made, uint32_t layers, const NetShape *shape)
{
	uint32_t wide = shape->wide;
	uint32_t planes = shape->planes;
	uint32_t weights = 0;
	bool fulls = false;
	for (uint32_t i = 0; i < layers; i++) {
		const uint32_t in = made[i].kind == FULL && !fulls ? wide * wide * planes + shape->extras : planes;
		weights += made[i].size * made[i].size * (made[i].kind == EACH_PLANE ? 1 : in) * made[i].out;
		fulls = made[i].kind == FULL;
		wide = (wide + made[i].step - 1) / made[i].step;
		planes = made[i].out;
	}
	return weights;
}

// Nets of any shape that is allowed, until there has been every kind of layer with every size and step, and with planes for each number
// of vectors that src/net.c works on together.
static void test_nets(void)
{
	uint32_t seen[2][3][2] = { 0 };
	uint32_t sixteens[2][9] = { 0 };
	float worst = 0.0f;
	uint32_t nets = 0;
	seed = 77;
	for (; nets < 70; nets++) {
		const NetShape shape = { 1 + any(6), 64 >> any(3), 4 * any(4), 1 + any(400) };
		Made made[MADE_LAYERS];
		uint32_t layers;
		// So many weights are too many.
		do {
			uint32_t wide = shape.wide;
			uint32_t planes = shape.planes;
			layers = 0;
			for (const uint32_t count = 1 + any(6); layers < count; layers++) {
				Made *const one = &made[layers];
				*one = (Made){ any(3) ? ALL_PLANES : EACH_PLANE, 1 + 2 * any(3), wide > 16 ? 1 + (any(4) > 0) : 1 + any(2), any(4) > 0, 0 };
				wide = (wide + one->step - 1) / one->step;
				const uint32_t most = 65536 / (wide * wide) < 130 ? 65536 / (wide * wide) : 130;
				one->out = any(2) ? 1 + any(most) : 16 * (1 + any(most / 16));
				// What is of each plane by itself must fit as it is.
				if (one->kind == EACH_PLANE && planes <= most && !(layers == 0 && shape.wide == 64 && planes > 16))
					one->out = planes;
				else
					one->kind = ALL_PLANES;
				planes = one->out;
			}
			for (uint32_t fulls = any(3); fulls > 0; fulls--)
				made[layers++] = (Made){ FULL, 1, 1, any(2), 1 + any(300) };
			made[layers++] = (Made){ FULL, 1, 1, 0, shape.says };
		} while (weights_of(made, layers, &shape) > 300000);
		const uint32_t bytes = make_net(made, layers, &shape, file);
		const char *const wrong = net_open(file, bytes, &shape);
		check(!wrong, "a net that is allowed is read");
		if (wrong) {
			printf("refused: %s;", wrong);
			for (uint32_t i = 0; i < layers; i++)
				printf(" %ux%u %u/%u to %u", made[i].kind, made[i].size, made[i].step, made[i].after, made[i].out);
			printf("\n");
			continue;
		}
		const float off = held_to_plain(file, &shape);
		check(off < 1e-4f, "a net says what the same sums say that are done plainly");
		worst = fmaxf(worst, off);
		if (off >= 1e-4f) {
			printf("off by %f:", (double)off);
			for (uint32_t i = 0; i < layers; i++)
				printf(" %ux%u %u/%u to %u", made[i].kind, made[i].size, made[i].step, made[i].after, made[i].out);
			printf("\n");
		}
		for (uint32_t i = 0; i < layers && made[i].kind != FULL; i++) {
			seen[made[i].kind - 1][made[i].size / 2][made[i].step - 1]++;
			sixteens[made[i].kind - 1][(made[i].out - 1) / 16]++;
		}
	}
	uint32_t least = UINT32_MAX;
	for (uint32_t i = 0; i < 12; i++)
		least = seen[i / 6][i / 2 % 3][i % 2] < least ? seen[i / 6][i / 2 % 3][i % 2] : least;
	for (uint32_t i = 0; i < 16; i++)
		least = sixteens[i / 8][i % 8] < least ? sixteens[i / 8][i % 8] : least;
	printf("%u nets by chance, off by %.7f at most; every sort of layer in at least %u of them\n", nets, (double)worst, least);
	check(least > 0, "nets with every sort of layer were tried");
}

// Whatever else is in a file, it is refused, or does no harm.
static void test_broken_nets(void)
{
	static const Made made[] = { { ALL_PLANES, 5, 2, 1, 16 }, { EACH_PLANE, 3, 2, 1, 16 }, { ALL_PLANES, 3, 2, 1, 20 },
		{ FULL, 1, 1, 1, 30 }, { FULL, 1, 1, 0, 11 } };
	static float says[NUMBERS];
	const NetShape shape = { 3, 64, 8, 11 };
	const uint32_t bytes = make_net(made, 5, &shape, file);
	check(!net_open(file, bytes, &shape), "a small net is read");
	check(net_open(file, bytes - 4, &shape) != NULL, "a file that is cut short is refused");
	check(net_open(file, 0, &shape) != NULL && net_open(file, 11, &shape) != NULL, "so is one with next to nothing in it");
	NetShape other = shape;
	other.says = 12;
	check(net_open(file, bytes, &other) != NULL, "and one that says something else");
	other = shape;
	other.wide = 32;
	check(net_open(file, bytes, &other) != NULL, "one that is made for smaller pictures");
	other = shape;
	other.planes = 4;
	check(net_open(file, bytes, &other) != NULL, "one that is made for fewer planes");
	other = shape;
	other.extras = 4;
	check(net_open(file, bytes, &other) != NULL, "and one that is made for more numbers besides");
	memset(says, 0, sizeof says);
	says[0] = 5.0f;
	net_run(shown, extras, says);
	check(says[0] == 5.0f && net_sums() == 0, "then there is no net, and it says nothing");
	uint32_t refused = 0;
	seed = 5;
	for (uint32_t i = 0; i < 3000; i++) {
		static uint8_t broken[FILE_BYTES];
		memcpy(broken, file, bytes);
		// The first layer's head and the second's, a byte or two of them; and now and then any byte.
		static const uint32_t heads[] = { 0, 12, 12 + 12 + 128 + 1200 };
		for (uint32_t k = 1 + any(2); k > 0; k--)
			broken[any(5) ? heads[any(3)] + any(12) : any(bytes)] = (uint8_t)(any(3) ? any(8) : any(256));
		if (net_open(broken, bytes, &shape))
			refused++;
		else
			net_run(shown, extras, says);
	}
	printf("%u of 3000 broken files were refused\n", refused);
	check(refused > 2000, "a broken file is refused");
}

// The app's own.
static void test_own_net(void)
{
	static GlanceView view;
	static Glance told, said, again;
	const char *const wrong = glance_open();
	if (wrong)
		printf("the net can't be read: %s\n", wrong);
	check(!wrong, "the app's net is read");
	const uint32_t sums = net_sums();
	check(sums > 0 && sums < 13000000, "it isn't more work than the console can do");
	check(sizeof(Sample) == 12632, "the picture stored beside it is a sample");
	glance_stored(&view, &told);
	glance_think(&view, &said);
	const float apart = glance_apart(&said, &told);
	printf("the net: %u multiply-adds; what it says of the stored picture is %.6f off\n", sums, (double)apart);
	check(apart < 1e-3f, "it says of the stored picture what it said where it learnt");
	float sum = 0.0f;
	for (uint32_t i = 0; i < GLANCE_TURNS; i++)
		sum += said.turn[i];
	check(fabsf(sum - 1.0f) < 1e-4f, "it faces some way, all in all");
	// Wherever the middle of them is, the joints are from there.
	view.middle = vec(1.0f, 2.0f, -3.0f);
	glance_think(&view, &again);
	check(vec_length(vec_sub(vec_sub(again.joint[2][JOINT_TOE], said.joint[2][JOINT_TOE]), view.middle)) < 1e-4f,
		"the joints are from the middle of the player");
	// Refused, it says nothing, until that is taken back.
	glance_refuse("tried");
	const char *const why = glance_open();
	static Glance none;
	glance_think(&view, &none);
	bool any = false;
	for (uint32_t i = 0; i < JOINTS; i++)
		any = any || none.off[0][i] < 8.0f || none.off[2][i] < 8.0f;
	check(why && strcmp(why, "tried") == 0 && !any, "a net that is refused says nothing");
	glance_refuse(NULL);
	glance_think(&view, &none);
	check(!glance_open() && glance_apart(&none, &again) == 0.0f, "until that is taken back");
	struct timespec began, ended;
	clock_gettime(CLOCK_MONOTONIC, &began);
	for (uint32_t i = 0; i < 20; i++)
		glance_think(&view, &again);
	clock_gettime(CLOCK_MONOTONIC, &ended);
	printf("a glance takes %.2f ms here\n",
		((double)(ended.tv_sec - began.tv_sec) * 1e3 + (double)(ended.tv_nsec - began.tv_nsec) / 1e6) / 20.0);
}

// data/glance_tries.bin has the lowest byte of a number first.
static void read_low_first(float *numbers, uint32_t count)
{
	for (uint32_t i = 0; i < count; i++) {
		uint8_t at[4];
		memcpy(at, &numbers[i], sizeof at);
		const uint32_t bits = (uint32_t)at[3] << 24 | (uint32_t)at[2] << 16 | (uint32_t)at[1] << 8 | at[0];
		memcpy(&numbers[i], &bits, sizeof bits);
	}
}

// Pictures of that, each with what PyTorch had the net say of it.
static void test_tries(void)
{
	FILE *const from = fopen("data/glance_tries.bin", "rb");
	if (!from) {
		printf("no data/glance_tries.bin\n");
		return;
	}
	static Sample sample;
	static _Alignas(16) float says[SAYS];
	static float told[SAYS], plain[SAYS];
	uint32_t tries = 0;
	float worst = 0.0f;
	float worst_plain = 0.0f;
	const NetShape shape = { GLANCE_PLANES, GLANCE_WIDE, GLANCE_EXTRAS, SAYS };
	check(!net_open(glance_data, glance_data_bytes(), &shape), "the app's net is read again");
	while (fread(&sample, sizeof sample, 1, from) == 1 && fread(told, sizeof told, 1, from) == 1) {
		for (uint32_t cell = 0; cell < GLANCE_CELLS; cell++) {
			shown[cell] = (float)sample.seen[cell] / 255.0f;
			shown[GLANCE_CELLS + cell] = (float)sample.nearer[cell] / 127.0f;
			shown[2 * GLANCE_CELLS + cell] = (float)sample.unsaid[cell] / 255.0f;
		}
		memcpy(extras, sample.extra, sizeof sample.extra);
		read_low_first(extras, GLANCE_EXTRAS);
		read_low_first(told, SAYS);
		net_run(shown, extras, says);
		run_plainly(glance_data, &shape, shown, extras, plain);
		for (uint32_t i = 0; i < SAYS; i++) {
			worst = fmaxf(worst, fabsf(says[i] - told[i]));
			worst_plain = fmaxf(worst_plain, fabsf(says[i] - plain[i]));
		}
		tries++;
	}
	fclose(from);
	printf("%u pictures: off by %.6f at most from what PyTorch made of them, by %.6f from the plain sums\n", tries, (double)worst,
		(double)worst_plain);
	check(tries > 0 && worst < 1e-3f, "the net says what it said where it learnt");
	check(worst_plain < 1e-4f, "and what the plain sums say");
}

// Which way they face --------------------------------------------------------------------------------------------------

static const float DEGREE = 3.14159265f / 180.0f;

static float apart(float a, float b)
{
	return fabsf(remainderf(a - b, 360.0f * DEGREE));
}

// About as often as not within one of 0, and seldom beyond two.
static float around_nothing(void)
{
	float sum = -6.0f;
	for (uint32_t i = 0; i < 12; i++)
		sum += chance();
	return sum;
}

// What a net might say of somebody who faces a way: that it is likely to be about there, or as likely anywhere.
static void say_way(float turned, Glance *glance)
{
	const float wide = 0.35f + 0.3f * chance();
	float sum = 0.0f;
	for (uint32_t i = 0; i < GLANCE_TURNS; i++) {
		const float off = apart(turned, (float)i * 30.0f * DEGREE) / wide;
		glance->turn[i] = 0.004f * chance() + expf(-0.5f * off * off);
		sum += glance->turn[i];
	}
	for (uint32_t i = 0; i < GLANCE_TURNS; i++)
		glance->turn[i] /= sum;
}

// What it says of somebody who could as well face the one way as the other one: so much for the first, all in all, and the rest for the
// second.
static void say_two_ways(float turned, float other, float share, Glance *glance)
{
	static Glance second;
	say_way(turned, glance);
	say_way(other, &second);
	for (uint32_t i = 0; i < GLANCE_TURNS; i++)
		glance->turn[i] = share * glance->turn[i] + (1.0f - share) * second.turn[i];
}

// Somebody watched for some time.
typedef struct {
	Facing facing;
	// How far the net's word for it is off in single pictures, radians; and one picture of so many says that they face the other way, or
	// an other one.
	float noise;
	uint32_t wrong_of;
	float wrong_by;
	// Seconds from one picture to the next.
	float passed;
	// Where they are, metres.
	Vec at;
	// How far off it was at most, and how fast it moved, radians a picture, but for when it was another way at once.
	float worst, fastest;
	uint32_t leaps;
	float least_sure;
} Watched;

static void begin(Watched *watched, float noise)
{
	*watched = (Watched){ .noise = noise, .passed = 1.0f / 30.0f, .least_sure = 1.0f };
	facing_start(&watched->facing);
}

static void take_glance(Watched *watched, float turned, const Glance *glance, bool counts)
{
	const float before = watched->facing.turned;
	facing_take(&watched->facing, glance, watched->passed);
	const float moved = apart(watched->facing.turned, before);
	if (moved > 90.0f * DEGREE)
		watched->leaps++;
	else
		watched->fastest = fmaxf(watched->fastest, moved);
	if (!counts)
		return;
	watched->worst = fmaxf(watched->worst, apart(watched->facing.turned, turned));
	watched->least_sure = fminf(watched->least_sure, watched->facing.sure);
}

static void picture_that_says(Watched *watched, float turned, float says, bool counts)
{
	static Glance glance;
	say_way(says + watched->noise * around_nothing(), &glance);
	take_glance(watched, turned, &glance, counts);
}

static void picture(Watched *watched, float turned, bool counts)
{
	const bool wrong = watched->wrong_of && any(watched->wrong_of) == 0;
	picture_that_says(watched, turned, turned + (wrong ? watched->wrong_by : 0.0f), counts);
}

static void tell_watched(const char *name, const Watched *watched)
{
	printf("%s: off by %.0f degrees at most, %.0f degrees a picture, %u leaps, sure by %.2f at least\n", name,
		(double)(watched->worst / DEGREE), (double)(watched->fastest / DEGREE), watched->leaps, (double)watched->least_sure);
}

// How many pictures it takes until it is believed that they face a way, give or take 30 degrees.
static uint32_t until(Watched *watched, float turned)
{
	uint32_t pictures = 0;
	while (pictures < 100 && apart(watched->facing.turned, turned) > 30.0f * DEGREE) {
		picture(watched, turned, false);
		pictures++;
	}
	return pictures;
}

// Arms down in a long loose top, the feet hidden: the net says 31 to 41 in a hundred for the front and 26 to 43 for the back, now more
// for the one and now more for the other, for a whole minute.
static void test_either(float noise)
{
	static Watched watched;
	static Glance glance;
	begin(&watched, noise);
	for (uint32_t round = 0; round < 3; round++) {
		// At first nothing is known of them; then they have been seen to turn round; and at last back again.
		const float turned = round == 1 ? 180.0f * DEGREE : 0.0f;
		for (uint32_t k = 0; k < 30 && round > 0; k++)
			picture(&watched, turned + (round == 1 ? 1.0f : -1.0f) * fminf((float)k * 12.0f - 180.0f, 0.0f) * DEGREE, false);
		for (uint32_t k = 0; k < 1800; k++) {
			const float share = 0.47f + 0.09f * sinf((float)k / 70.0f) + 0.03f * around_nothing();
			say_two_ways(noise * around_nothing(), 180.0f * DEGREE + noise * around_nothing(), share, &glance);
			take_glance(&watched, turned, &glance, k > 0);
		}
		tell_watched(round == 0 ? "who could face either way, for a minute" : round == 1 ? "the same, once they have turned round"
			: "the same, once they have turned back", &watched);
		check(watched.worst < 30.0f * DEGREE, "whoever looks the same from before and behind isn't turned round by that");
	}
}

// Somebody who is believed to look away, though the net can't tell them from one who looks this way, and the figure that looks away fits them
// badly for half a second, as it does at the bottom of a squat. And somebody who does look away, whom it fits as badly for as long.
static void test_doubt(float noise)
{
	static Watched watched;
	static Glance glance;
	begin(&watched, noise);
	for (uint32_t k = 0; k < 60; k++)
		picture(&watched, fminf((float)k * 6.0f, 180.0f) * DEGREE, false);
	for (uint32_t k = 0; k < 90; k++) {
		say_two_ways(noise * around_nothing(), 180.0f * DEGREE + noise * around_nothing(), 0.5f, &glance);
		if (k >= 30 && k < 45)
			facing_doubt(&watched.facing, watched.passed);
		take_glance(&watched, 0.0f, &glance, k >= 60);
	}
	tell_watched("who looks this way, and was believed to look away", &watched);
	check(watched.worst < 45.0f * DEGREE, "whom the figure that looks away doesn't fit looks this way");
	begin(&watched, noise);
	for (uint32_t k = 0; k < 120; k++) {
		if (k >= 70 && k < 85)
			facing_doubt(&watched.facing, watched.passed);
		picture(&watched, fminf((float)k * 6.0f, 180.0f) * DEGREE, k >= 100);
	}
	tell_watched("who looks away, and whom it fits badly for a moment", &watched);
	check(watched.worst < 45.0f * DEGREE, "whoever looks away is believed to again");
}

// On the spot, half a turn in so many pictures, a third of a second; there and back, to either side.
static void test_turns(float noise, uint32_t takes, float passed)
{
	static Watched watched;
	uint32_t slowest = 0;
	uint32_t all = 0;
	begin(&watched, noise);
	watched.passed = passed;
	for (uint32_t i = 0; i < 40; i++) {
		const float from = i % 2 ? 180.0f : 0.0f;
		const float to = i % 4 < 2 ? from + 180.0f : from - 180.0f;
		for (uint32_t k = 0; k < 30 + any(30); k++)
			picture(&watched, from * DEGREE, k > takes);
		for (uint32_t k = 1; k <= takes; k++)
			picture(&watched, (from + (to - from) * (float)k / (float)takes) * DEGREE, false);
		const uint32_t pictures = until(&watched, to * DEGREE);
		slowest = pictures > slowest ? pictures : slowest;
		all += pictures;
	}
	tell_watched("turning on the spot", &watched);
	printf("a quick half turn is believed %u pictures of %.0f ms after it at the latest, %.1f as a rule\n", slowest,
		(double)(passed * 1e3f), (double)all / 40.0);
	check(slowest <= takes && watched.worst < 30.0f * DEGREE, "a quick turn is believed within a third of a second");
}

// The net takes somebody who is seen from before for one who is seen from behind, and is sure of it, for as long as they stand as they
// do: from the first picture on, or all at once. Whoever is seen to turn round has turned round, though.
static void test_mistaken(float noise)
{
	static Watched watched;
	for (uint32_t turned = 0; turned <= 30; turned += 30) {
		begin(&watched, noise);
		for (uint32_t k = 0; k < 180; k++)
			picture_that_says(&watched, (float)turned * DEGREE, (180.0f - (float)turned) * DEGREE, k > 3);
		tell_watched("taken for one from behind for six seconds, from the first picture on", &watched);
		check(watched.worst < 45.0f * DEGREE, "whoever looks at the television from the first is not said to look away");
		begin(&watched, noise);
		for (uint32_t k = 0; k < 6000; k++)
			picture_that_says(&watched, (float)turned * DEGREE, (k / 60 % 10 == 9 ? 180.0f - (float)turned : (float)turned) * DEGREE, k > 3);
		tell_watched("the same for two seconds of every twenty", &watched);
		check(watched.worst < 45.0f * DEGREE, "nor is whoever hasn't turned");
	}
	begin(&watched, noise);
	uint32_t pictures = 0;
	while (pictures < 18000 && apart(watched.facing.turned, 180.0f * DEGREE) > 45.0f * DEGREE) {
		picture(&watched, 180.0f * DEGREE, false);
		pictures++;
	}
	printf("whoever faces away from the first picture on is believed to after %.0f s\n", (double)((float)pictures * watched.passed));
	check(pictures > 180 && pictures < 600, "who always looks away is believed to, but not at once");
}

// They go so fast to the right, as whoever faces the sensor has it, and so fast towards that, metres a second, and are seen so.
static void picture_walking(Watched *watched, float right, float nearer, float turned, bool counts)
{
	watched->at = vec_add(watched->at, vec(right * watched->passed, 0.0f, nearer * watched->passed));
	facing_walk(&watched->facing, watched->at, watched->passed);
	picture(watched, turned, counts);
}

// The glances alone can't tell whoever goes away with their back to the sensor and turns round to it from one who goes backwards and turns
// away, if the net may take before for behind; how they go does.
static void test_walk(float noise)
{
	static Watched watched;
	static const float speeds[] = { 0.7f, 0.9f, 1.3f };
	uint32_t slowest = 0;
	for (uint32_t i = 0; i < 12; i++) {
		const float speed = speeds[i % 3];
		const float to = i % 2 ? 360.0f : 0.0f;
		const uint32_t takes = 12 + i * 3;
		begin(&watched, noise);
		for (float gone = 0.0f; gone < 1.2f; gone += speed * watched.passed)
			picture_walking(&watched, 0.0f, -speed, 180.0f * DEGREE, false);
		for (uint32_t k = 1; k <= takes; k++)
			picture_walking(&watched, 0.0f, 0.0f, (180.0f + (to - 180.0f) * (float)k / (float)takes) * DEGREE, false);
		const uint32_t pictures = until(&watched, 0.0f);
		slowest = pictures > slowest ? pictures : slowest;
		for (uint32_t k = 0; k < 900; k++)
			picture_walking(&watched, 0.0f, 0.0f, 0.0f, true);
		check(watched.worst < 45.0f * DEGREE, "whoever goes away from the television and turns round faces it, and goes on to");
	}
	printf("whoever comes from the television and turns round to it is seen to face it after %u pictures at the latest\n", slowest);
	check(slowest <= 15, "that is known within half a second");
	// Told to step back, once and again.
	begin(&watched, noise);
	for (uint32_t k = 0; k < 90; k++)
		picture_walking(&watched, 0.0f, 0.0f, 0.0f, k > 5);
	for (uint32_t i = 0; i < 3; i++) {
		for (uint32_t k = 0; k < 30; k++)
			picture_walking(&watched, 0.0f, -0.5f, 0.0f, true);
		for (uint32_t k = 0; k < 60; k++)
			picture_walking(&watched, 0.0f, 0.0f, 0.0f, true);
	}
	tell_watched("stepping back by half a metre, three times", &watched);
	check(watched.worst < 45.0f * DEGREE, "whoever steps back hasn't turned round");
	// From side to side, as with skaters, and forwards and back, as in a lunge.
	begin(&watched, noise);
	for (uint32_t k = 0; k < 1800; k++)
		picture_walking(&watched, 1.2f * cosf((float)k * 0.14f), 0.7f * sinf((float)k * 0.09f), 0.0f, k > 5);
	tell_watched("skating from side to side for a minute", &watched);
	check(watched.worst < 45.0f * DEGREE, "nor does an exercise turn anybody round");
	// In from the side, and round to the sensor.
	for (uint32_t i = 0; i < 2; i++) {
		const float way = i ? -1.0f : 1.0f;
		begin(&watched, noise);
		for (uint32_t k = 0; k < 60; k++)
			picture_walking(&watched, way * 0.9f, 0.0f, way * 90.0f * DEGREE, k > 20);
		for (uint32_t k = 1; k <= 20; k++)
			picture_walking(&watched, 0.0f, 0.0f, way * (90.0f - 4.5f * (float)k) * DEGREE, false);
		check(until(&watched, 0.0f) <= 15, "whoever comes in from the side and turns to the sensor faces it");
		for (uint32_t k = 0; k < 600; k++)
			picture_walking(&watched, 0.0f, 0.0f, 0.0f, true);
		tell_watched("coming in from the side", &watched);
		check(watched.worst < 45.0f * DEGREE, "and looks where they went until then");
	}
}

static void test_belief(void)
{
	static Watched watched;
	seed = 9;
	const float noise = 12.0f * DEGREE;
	begin(&watched, noise);
	for (uint32_t i = 0; i < 1800; i++)
		picture(&watched, 0.0f, i > 5);
	tell_watched("facing the sensor for a minute", &watched);
	check(watched.worst < 20.0f * DEGREE && watched.least_sure > 0.7f, "whoever looks at the television is said to");
	begin(&watched, noise);
	for (uint32_t i = 0; i < 1800; i++)
		picture(&watched, 90.0f * DEGREE, i > 15);
	tell_watched("sideways for a minute", &watched);
	check(watched.worst < 20.0f * DEGREE && watched.least_sure > 0.7f, "so is whoever works out sideways");
	begin(&watched, noise);
	for (uint32_t i = 0; i < 1800; i++)
		picture(&watched, (float)i * 2.0f * DEGREE, i > 5);
	tell_watched("turning by 60 degrees a second", &watched);
	check(watched.worst < 40.0f * DEGREE && watched.leaps == 0 && watched.fastest < 10.0f * DEGREE,
		"a slow turn is followed, step by step");
	test_either(noise);
	test_doubt(noise);
	test_turns(noise, 10, 1.0f / 30.0f);
	// While the pictures come so slowly that only every second one is looked at.
	test_turns(noise, 5, 1.0f / 15.0f);
	// Unseen, as behind something or while the picture stood.
	uint32_t slowest = 0;
	for (uint32_t i = 0; i < 40; i++) {
		begin(&watched, noise);
		const float from = ((float)any(60) - 30.0f) * DEGREE;
		const float to = ((i % 2 ? 90.0f : -90.0f) + (float)any(40) - 20.0f) * DEGREE;
		for (uint32_t k = 0; k < 90; k++)
			picture(&watched, from, false);
		const uint32_t pictures = until(&watched, to);
		slowest = pictures > slowest ? pictures : slowest;
	}
	printf("a quarter turn all at once is believed after %u pictures at the latest\n", slowest);
	check(slowest <= 15, "a quarter turn that nobody saw is believed within half a second");
	test_mistaken(noise);
	test_walk(noise);
	// Front and back look much the same.
	for (uint32_t i = 0; i < 2; i++) {
		const float turned = i ? 180.0f * DEGREE : 0.0f;
		begin(&watched, noise);
		for (uint32_t k = 0; k < 60; k++)
			picture(&watched, turned * (float)k / 60.0f, false);
		watched.wrong_of = 4;
		watched.wrong_by = 180.0f * DEGREE;
		for (uint32_t k = 0; k < 18000; k++)
			picture(&watched, turned, k > 90);
		tell_watched(i ? "facing away, the front in every fourth picture" : "facing the sensor, the back in every fourth picture", &watched);
		check(watched.worst < 45.0f * DEGREE, "every fourth picture that is wrong turns nobody round");
	}
	begin(&watched, noise);
	watched.wrong_of = 6;
	watched.wrong_by = -90.0f * DEGREE;
	for (uint32_t k = 0; k < 18000; k++)
		picture(&watched, 90.0f * DEGREE, k > 90);
	tell_watched("sideways, the front in every sixth picture", &watched);
	// Of whoever is 75 degrees farther round the joints are still those that are said for the side.
	check(watched.worst < 75.0f * DEGREE, "nor does one of six that takes the side for the front");
	// And now and then for a while.
	begin(&watched, noise);
	for (uint32_t k = 0; k < 18000; k++)
		picture_that_says(&watched, 0.0f, k % 90 < 6 ? 180.0f * DEGREE : 0.0f, k > 90);
	tell_watched("facing the sensor, the back in six pictures on end every three seconds", &watched);
	check(watched.worst < 45.0f * DEGREE, "nor do six wrong ones on end");
	// One picture, however sure it is.
	begin(&watched, noise);
	for (uint32_t k = 0; k < 60; k++)
		picture(&watched, 0.0f, false);
	static Glance glance;
	memset(&glance, 0, sizeof glance);
	glance.turn[6] = 1.0f;
	const float before = watched.facing.turned;
	facing_take(&watched.facing, &glance, 1.0f / 30.0f);
	printf("one picture that is sure of the back: %.1f degrees, sure by %.2f\n", (double)(apart(watched.facing.turned, before) / DEGREE),
		(double)watched.facing.sure);
	check(apart(watched.facing.turned, before) < 5.0f * DEGREE, "one picture turns nobody round");
	// A net that says nothing changes nothing.
	for (uint32_t i = 0; i < GLANCE_TURNS; i++)
		glance.turn[i] = 1.0f / GLANCE_TURNS;
	for (uint32_t k = 0; k < 300; k++)
		facing_take(&watched.facing, &glance, 1.0f / 30.0f);
	printf("ten seconds without a word: %.1f degrees, sure by %.2f\n", (double)(watched.facing.turned / DEGREE),
		(double)watched.facing.sure);
	check(apart(watched.facing.turned, 0.0f) < 20.0f * DEGREE && watched.facing.sure < 0.7f, "without a word nobody is sure for long");
}

static void test_joints(void)
{
	static Glance glance;
	seed = 21;
	for (uint32_t side = 0; side < GLANCE_SIDES; side++) {
		for (uint32_t i = 0; i < JOINTS; i++) {
			glance.joint[side][i] = vec(chance(), chance(), chance());
			glance.off[side][i] = 0.03f + 0.3f * chance() * chance();
		}
	}
	Vec joint[JOINTS], before[JOINTS];
	float off[JOINTS], off_before[JOINTS];
	glance_joints(&glance, -180.0f * DEGREE, before, off_before);
	float farthest = 0.0f;
	bool sound = true;
	for (int degrees = -179; degrees <= 180; degrees++) {
		glance_joints(&glance, (float)degrees * DEGREE, joint, off);
		for (uint32_t i = 0; i < JOINTS; i++) {
			farthest = fmaxf(farthest, vec_length(vec_sub(joint[i], before[i])));
			farthest = fmaxf(farthest, fabsf(off[i] - off_before[i]));
			sound = sound && off[i] >= 0.03f && off[i] < 2.0f;
			before[i] = joint[i];
			off_before[i] = off[i];
		}
	}
	printf("a joint goes %.3f m at most for a degree\n", (double)farthest);
	check(farthest < 0.12f && sound, "no joint leaps as they turn");
	for (int side = 0; side < GLANCE_SIDES; side++) {
		glance_joints(&glance, (float)(side < 3 ? side : side - 4) * 90.0f * DEGREE, joint, off);
		const float away = vec_length(vec_sub(joint[JOINT_HAND], glance.joint[side][JOINT_HAND]));
		check(away < 1e-4f && fabsf(off[JOINT_HAND] - glance.off[side][JOINT_HAND]) < 1e-3f,
			"whoever faces one of the sides has the joints that are said for it");
	}
	// Between two sides more of the nearer, and of the surer.
	for (uint32_t i = 0; i < JOINTS; i++) {
		glance.joint[0][i] = vec(0.0f, 0.0f, 0.0f);
		glance.joint[1][i] = vec(1.0f, 0.0f, 0.0f);
		glance.off[0][i] = i % 2 ? 0.05f : 0.2f;
		glance.off[1][i] = 0.1f;
	}
	glance_joints(&glance, 45.0f * DEGREE, joint, off);
	check(joint[1].x < 0.3f && joint[0].x > 0.7f, "the surer side has more to say");
	check(off[1] > 0.1f, "where two sides don't agree nobody is sure");
	glance_joints(&glance, 20.0f * DEGREE, before, off);
	check(before[0].x < 0.5f && before[1].x < 0.1f, "and so has the nearer one");
}

int main(void)
{
	test_look();
	test_facing();
	test_sample();
	test_nets();
	test_broken_nets();
	test_own_net();
	test_tries();
	test_belief();
	test_joints();
	printf("glance_test: %u passed, %u failed\n", passed, failed);
	return failed ? 1 : 0;
}
