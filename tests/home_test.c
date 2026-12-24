// Tests whether src/player.c finds the player in homes that are furnished at random: shelves, armchairs, tables, lamps, plants and
// open doors, anywhere but where the player is. In every other home they come in, in the others they stand there from the first
// picture on with a controller in their hands. src/scene.c draws what a sensor would see, and knows which places are the player.
//
//	home_test [how many homes] [the first one's number]

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include "../src/figure.h"
#include "../src/follow.h"
#include "../src/moves.h"
#include "../src/player.h"
#include "../src/put.h"
#include "../src/scene.h"

enum { PROCESSES = 4, HOMES_MOST = 2000, SHOWN_MOST = 6, PIECES_MOST = 5 };

static const float PICTURE_SECONDS = 1.0f / 30.0f;
static const float PI = 3.14159265f;
// Of 100 homes, those in which the player must be found once they have come in, or moved; and at once, if they stand there.
static const float LATER_LEAST = 98.0f;
static const float AT_ONCE_LEAST = 97.0f;

// How a piece ends above: nothing more, a back at one side of it, or something wider on top, a lamp's shade say.
typedef enum { FLAT, BACK, CROWN } Top;

// What stands about: its width, depth and height, metres, from the least to the most; and what is above that, how deep and wide
// and up to how high.
typedef struct {
	const char *what;
	float wide[2], deep[2], high[2];
	Top top;
	float top_deep[2], top_high[2];
} Piece;

static const Piece pieces[] = {
	{ "a shelf", { 0.5f, 1.2f }, { 0.25f, 0.45f }, { 1.1f, 2.1f }, FLAT, { 0.0f, 0.0f }, { 0.0f, 0.0f } },
	{ "a narrow shelf", { 0.3f, 0.5f }, { 0.3f, 0.4f }, { 1.4f, 2.0f }, FLAT, { 0.0f, 0.0f }, { 0.0f, 0.0f } },
	{ "an armchair", { 0.7f, 0.95f }, { 0.7f, 0.9f }, { 0.38f, 0.48f }, BACK, { 0.15f, 0.25f }, { 0.8f, 1.1f } },
	{ "a chair", { 0.40f, 0.48f }, { 0.40f, 0.48f }, { 0.44f, 0.48f }, BACK, { 0.04f, 0.06f }, { 0.8f, 1.05f } },
	{ "a chair", { 0.40f, 0.48f }, { 0.40f, 0.48f }, { 0.44f, 0.48f }, BACK, { 0.04f, 0.06f }, { 0.8f, 1.05f } },
	{ "a low table", { 0.6f, 1.2f }, { 0.4f, 0.7f }, { 0.35f, 0.48f }, FLAT, { 0.0f, 0.0f }, { 0.0f, 0.0f } },
	{ "a table", { 0.8f, 1.6f }, { 0.7f, 0.9f }, { 0.72f, 0.78f }, FLAT, { 0.0f, 0.0f }, { 0.0f, 0.0f } },
	{ "a chest of drawers", { 0.6f, 1.2f }, { 0.4f, 0.5f }, { 0.7f, 1.1f }, FLAT, { 0.0f, 0.0f }, { 0.0f, 0.0f } },
	{ "a lamp", { 0.05f, 0.08f }, { 0.05f, 0.08f }, { 1.2f, 1.4f }, CROWN, { 0.35f, 0.45f }, { 1.5f, 1.75f } },
	{ "a plant", { 0.25f, 0.4f }, { 0.25f, 0.4f }, { 0.25f, 0.4f }, CROWN, { 0.4f, 0.9f }, { 0.9f, 1.8f } },
	{ "a bed", { 0.9f, 1.8f }, { 1.9f, 2.1f }, { 0.45f, 0.6f }, FLAT, { 0.0f, 0.0f }, { 0.0f, 0.0f } },
	{ "an open door", { 0.04f, 0.05f }, { 0.75f, 0.85f }, { 1.98f, 2.03f }, FLAT, { 0.0f, 0.0f }, { 0.0f, 0.0f } },
	{ "an open door", { 0.75f, 0.85f }, { 0.04f, 0.05f }, { 1.98f, 2.03f }, FLAT, { 0.0f, 0.0f }, { 0.0f, 0.0f } },
};

typedef struct {
	Scene scene;
	float x, z;
	// Which side they come in from or step to, -1 or 1; and whether they are there from the first picture on.
	float side;
	bool there;
	char furniture[200];
} Home;

// What came of a stretch of time in it.
typedef struct {
	uint32_t pictures, found, places, missed, wrong;
	float off;
} Sum;

typedef struct {
	bool done, there, later, at_once;
	// Whether anything was taken for the player before anybody was there, and what that was.
	bool ghost;
	char taken[320];
	char text[560];
	char map[DEPTH_ROWS / 2][DEPTH_COLUMNS / 2 + 1];
} Outcome;

static uint32_t seed;
static Outcome *outcomes;
static Player player;
static PlayerView view;
static uint16_t mm[OUTLINE_PLACES];
static bool theirs[OUTLINE_PLACES];

static uint32_t roll(void)
{
	seed ^= seed << 13;
	seed ^= seed >> 17;
	seed ^= seed << 5;
	return seed;
}

static float between(float least, float most)
{
	return least + (most - least) * (float)(roll() >> 8) / 16777216.0f;
}

static float ease(float t)
{
	return t <= 0.0f ? 0.0f : t >= 1.0f ? 1.0f : t * t * (3.0f - 2.0f * t);
}

// Whether a box stands clear of a piece of the floor.
static bool clear_of(const SceneBox *box, float x0, float x1, float z0, float z1)
{
	return box->high.x < x0 || box->low.x > x1 || box->high.z < z0 || box->low.z > z1;
}

// Whether a piece may stand there: not where the player is or comes along, not before them unless it is low, nor in another.
static bool has_room(const Home *home, const SceneBox *box)
{
	if (!clear_of(box, home->x - 0.90f, home->x + 0.90f, home->z - 0.65f, home->z + 0.60f))
		return false;
	const float far = home->x + 2.6f * home->side;
	if (!home->there && !clear_of(box, fminf(home->x, far), fmaxf(home->x, far), home->z - 0.45f, home->z + 0.45f))
		return false;
	for (uint32_t i = 0; i < home->scene.boxes; i++) {
		const SceneBox *const other = &home->scene.box[i];
		if (!clear_of(box, other->low.x, other->high.x, other->low.z, other->high.z))
			return false;
	}
	if (box->low.z > home->z)
		return true;
	// Its edges as the sensor sees them, at the player's distance.
	const float left = fminf(box->low.x / box->low.z, box->low.x / box->high.z) * home->z;
	const float right = fmaxf(box->high.x / box->low.z, box->high.x / box->high.z) * home->z;
	return right < home->x - 0.95f || left > home->x + 0.95f || (box->high.y < 0.5f && box->high.z < home->z - 0.8f);
}

static void furnish(Home *home)
{
	const uint32_t wanted = 1 + roll() % PIECES_MOST;
	uint32_t placed = 0;
	size_t used = 0;
	for (uint32_t tries = 0; tries < 200 && placed < wanted && home->scene.boxes + 2 <= SCENE_BOXES; tries++) {
		const Piece *const piece = &pieces[roll() % (sizeof pieces / sizeof pieces[0])];
		const float wide = 0.5f * between(piece->wide[0], piece->wide[1]);
		const float deep = 0.5f * between(piece->deep[0], piece->deep[1]);
		const float high = between(piece->high[0], piece->high[1]);
		const float above = between(piece->top_high[0], piece->top_high[1]);
		const float thick = between(piece->top_deep[0], piece->top_deep[1]);
		// What is wider above takes that much of the floor.
		const float half_x = piece->top == CROWN ? fmaxf(wide, 0.5f * thick) : wide;
		const float half_z = piece->top == CROWN ? fmaxf(deep, 0.5f * thick) : deep;
		const float x = between(-2.3f, 2.3f);
		const float z = between(1.0f + half_z, home->scene.wall - half_z);
		const uint32_t side = roll() % 3;
		const SceneBox all = { vec(x - half_x, 0.0f, z - half_z), vec(x + half_x, fmaxf(high, above), z + half_z) };
		if (!has_room(home, &all))
			continue;
		home->scene.box[home->scene.boxes++] = (SceneBox){ vec(x - wide, 0.0f, z - deep), vec(x + wide, high, z + deep) };
		if (piece->top == CROWN) {
			home->scene.box[home->scene.boxes++] = (SceneBox){ vec(x - 0.5f * thick, high, z - 0.5f * thick),
				vec(x + 0.5f * thick, above, z + 0.5f * thick) };
		} else if (piece->top == BACK) {
			const Vec low = vec(side == 1 ? x + wide - thick : x - wide, high, side == 0 ? z + deep - thick : z - deep);
			home->scene.box[home->scene.boxes++] = (SceneBox){ low, vec(side == 2 ? x - wide + thick : x + wide, above, z + deep) };
		}
		placed++;
		used = put_more(home->furniture, sizeof home->furniture, used, "%s%s at %.1f, %.1f", used ? "; " : "", piece->what, (double)x,
			(double)z);
	}
}

static void make_home(uint32_t number, Home *home)
{
	seed = number * 2654435761u + 77u;
	seed += !seed;
	for (uint32_t i = 0; i < 8; i++)
		(void)roll();
	memset(home, 0, sizeof *home);
	Scene *const scene = &home->scene;
	scene_usual(scene);
	home->there = number % 2;
	home->side = roll() % 2 ? 1.0f : -1.0f;
	home->x = between(-0.35f, 0.35f);
	scene->tall = between(0.86f, 1.10f);
	scene->stout = between(0.90f, 1.25f);
	scene->trunk = between(0.96f, 1.04f);
	scene->arms = between(0.96f, 1.04f);
	scene->legs = between(0.96f, 1.04f);
	// The whole of them must be in the picture: 22.8 degrees above and below its middle.
	for (uint32_t tries = 0; tries < 1000; tries++) {
		home->z = between(2.1f, 3.1f);
		scene->high = between(0.45f, 1.3f);
		scene->down = between(-0.11f, 0.13f);
		if (atan2f(1.80f * scene->tall - scene->high, home->z) + scene->down < 0.38f && atan2f(scene->high, home->z - 0.15f) - scene->down < 0.38f)
			break;
	}
	scene->away = home->z;
	scene->wall = between(fmaxf(3.2f, home->z + 0.7f), 5.2f);
	scene->reaches = roll() % 3 ? 0.0f : 4.0f;
	furnish(home);
}

static void march(float seconds, Pose *pose)
{
	move_pose(MOVE_MARCH, seconds / 1.1f - floorf(seconds / 1.1f), LEFT, pose);
}

// What they do: come in, or stand there and step aside and back; then squats.
static void act(Home *home, float seconds, Pose *pose)
{
	enum { SQUATS_FROM = 4 };
	Scene *const scene = &home->scene;
	pose_stand(pose);
	scene->aside = home->x;
	scene->turned = 0.0f;
	if (home->there) {
		scene->holds = seconds < 2.0f;
		for (int side = LEFT; scene->holds && side <= RIGHT; side++) {
			const float out = side == LEFT ? -1.0f : 1.0f;
			pose->arm[side] = (Limb){ .planted = true, .a = vec(0.07f * out, 1.03f, 0.33f), .b = vec(0.9f * out, -0.5f, -0.4f) };
		}
		const float share = ease((seconds - 2.2f) / 0.8f) - ease((seconds - 3.1f) / 0.8f);
		scene->aside = home->x + 0.40f * home->side * share;
		if (share > 0.0f && share < 1.0f)
			march(seconds, pose);
	} else {
		scene->nobody = seconds < 1.2f;
		const float share = ease((seconds - 1.2f) / 1.6f);
		scene->aside = home->x + 2.4f * home->side * (1.0f - share);
		scene->turned = -0.5f * PI * home->side * (1.0f - ease((seconds - 2.5f) / 0.5f));
		if (share < 1.0f)
			march(seconds, pose);
	}
	if (seconds > (float)SQUATS_FROM) {
		const float rounds = (seconds - (float)SQUATS_FROM) / move_get(MOVE_SQUAT)->seconds;
		move_pose(MOVE_SQUAT, rounds - floorf(rounds), LEFT, pose);
	}
}

static void draw_map(Outcome *outcome)
{
	const Outline *const outline = &player.outline;
	for (uint32_t row = 0; row < DEPTH_ROWS / 2; row++) {
		for (uint32_t column = 0; column < DEPTH_COLUMNS / 2; column++) {
			const uint32_t place = row * 2 * DEPTH_COLUMNS + column * 2;
			outcome->map[row][column] = theirs[place] ? (outline->player[place] ? '#' : outline->group[place] ? 'M' : 'm')
				: outline->player[place] ? 'w' : !mm[place] ? ' ' : outline->group[place] ? '+' : '.';
		}
	}
}

static bool holds(const Sum *sum)
{
	const float places = (float)(sum->places ? sum->places : 1);
	return sum->found * 20 >= sum->pictures * 19 && (float)sum->missed <= 0.15f * places && (float)sum->wrong <= 0.10f * places &&
		sum->off <= 0.15f * (float)sum->found;
}

static size_t put_sum(const char *when, const Sum *sum, char *text, size_t bytes)
{
	const float places = (float)(sum->places ? sum->places : 1);
	return put(text, bytes, "%s missed %.0f, wrong %.0f, found %.0f of 100, joints %.0f cm; ", when, (double)(100.0f * (float)sum->missed / places),
		(double)(100.0f * (float)sum->wrong / places), (double)(100.0f * (float)sum->found / (float)(sum->pictures ? sum->pictures : 1)),
		(double)(100.0f * sum->off / (float)(sum->found ? sum->found : 1)));
}

static void live_in(uint32_t number, Outcome *outcome)
{
	static Home home;
	make_home(number, &home);
	player_start(&player);
	Sum at_once = { .pictures = 0 };
	Sum later = { .pictures = 0 };
	for (uint32_t i = 0; (float)i * PICTURE_SECONDS < 6.0f; i++) {
		const float seconds = (float)i * PICTURE_SECONDS;
		Pose pose;
		Skeleton figure;
		static Skeleton placed;
		act(&home, seconds, &pose);
		figure_solve(&pose, &figure);
		scene_place(&home.scene, &figure, &placed);
		home.scene.seed = number * 1000u + i + 1u;
		scene_see(&home.scene, &placed, mm, theirs);
		if (i == 0)
			player_set(&player, &(PlayerTask){ .move = MOVE_SQUAT, .side = LEFT, .turn = 1, .counting = true });
		player_take(&player, mm, scene_up(&home.scene), PICTURE_SECONDS, &view);
		if (!outcome->ghost && home.scene.nobody && player.outline.seen) {
			const Outline *const seen = &player.outline;
			outcome->ghost = true;
			(void)put(outcome->taken, sizeof outcome->taken, "home %u, picture %u: %.2f m2 at %.1f, %.1f, %.2f wide, %.2f to %.2f m high; "
				"wall at %.1f%s; %s", (unsigned)number, (unsigned)i, (double)seen->area, (double)seen->middle.x, (double)-seen->middle.z,
				(double)(seen->most.x - seen->least.x), (double)seen->low, (double)seen->top, (double)home.scene.wall,
				home.scene.reaches > 0.0f ? ", sees 4 m" : "", home.furniture);
		}
		Sum *const sum = seconds > 4.0f ? &later : seconds > 0.5f && seconds < 2.0f && home.there ? &at_once : NULL;
		if (!sum)
			continue;
		Vec truth[JOINTS];
		follow_joints(&placed, truth);
		sum->pictures++;
		sum->found += view.body.found;
		for (uint32_t joint = 0; view.body.found && joint < JOINTS; joint++)
			sum->off += vec_length(vec_sub(view.body.joint[joint], truth[joint])) / JOINTS;
		for (uint32_t place = 0; place < OUTLINE_PLACES; place++) {
			sum->places += theirs[place];
			sum->missed += theirs[place] && !player.outline.player[place];
			sum->wrong += player.outline.player[place] && !theirs[place];
		}
		// The picture to be shown is of the first stretch that went wrong.
		if (i == 45 || (i == 150 && (!home.there || holds(&at_once))))
			draw_map(outcome);
	}
	outcome->there = home.there;
	outcome->at_once = home.there && holds(&at_once);
	outcome->later = holds(&later);
	char first[120] = "";
	char then[120];
	if (home.there)
		(void)put_sum("at once", &at_once, first, sizeof first);
	(void)put_sum("later", &later, then, sizeof then);
	(void)put(outcome->text, sizeof outcome->text, "home %u: %s%sthey are %.2f tall at %.1f, %.1f; lens %.2f m high, %.2f down, wall at %.1f%s; %s",
		(unsigned)number, first, then, (double)home.scene.tall, (double)home.x, (double)home.z, (double)home.scene.high,
		(double)home.scene.down, (double)home.scene.wall, home.scene.reaches > 0.0f ? ", sees 4 m" : "", home.furniture);
	outcome->done = true;
}

int main(int argc, char **argv)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	const uint32_t homes = argc > 1 ? (uint32_t)strtoul(argv[1], NULL, 10) : 100;
	const uint32_t first = argc > 2 ? (uint32_t)strtoul(argv[2], NULL, 10) : 1;
	if (!homes || homes > HOMES_MOST) {
		fputs("how many homes?\n", stderr);
		return 2;
	}
	outcomes = mmap(NULL, sizeof(Outcome) * homes, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (outcomes == MAP_FAILED) {
		perror("mmap");
		return 1;
	}
	for (uint32_t process = 0; process < PROCESSES; process++) {
		const pid_t pid = fork();
		if (pid < 0) {
			perror("fork");
			return 1;
		}
		if (pid == 0) {
			for (uint32_t i = process; i < homes; i += PROCESSES)
				live_in(first + i, &outcomes[i]);
			_exit(0);
		}
	}
	while (wait(NULL) > 0)
		;
	uint32_t there = 0;
	uint32_t at_once = 0;
	uint32_t later[2] = { 0, 0 };
	uint32_t ghosts = 0;
	uint32_t done = 0;
	uint32_t shown = 0;
	for (uint32_t i = 0; i < homes; i++) {
		const Outcome *const outcome = &outcomes[i];
		done += outcome->done;
		there += outcome->there;
		at_once += outcome->at_once;
		later[outcome->there] += outcome->later;
		ghosts += outcome->ghost;
		if (outcome->ghost)
			printf("  taken for somebody in %s\n", outcome->taken);
		if (!outcome->done || (outcome->later && (outcome->at_once || !outcome->there)))
			continue;
		printf("  %s\n", outcome->text);
		for (uint32_t row = 0; shown < SHOWN_MOST && row < DEPTH_ROWS / 2; row++)
			printf("  |%s|\n", outcome->map[row]);
		shown++;
	}
	const uint32_t come = homes - there;
	const float later_share = 100.0f * (float)(later[0] + later[1]) / (float)homes;
	const float once_share = 100.0f * (float)at_once / (float)(there ? there : 1);
	printf("home: who comes in is found in %u of %u homes; who is there from the first in %u of %u at once, and in %u once they have moved\n",
		(unsigned)later[0], (unsigned)come, (unsigned)at_once, (unsigned)there, (unsigned)later[1]);
	printf("home: furniture was taken for somebody in %u of %u homes with nobody in them\n", (unsigned)ghosts, (unsigned)come);
	const bool all = done == homes;
	const bool enough = later_share >= LATER_LEAST;
	const bool soon = once_share >= AT_ONCE_LEAST;
	printf("%s: home: every home was gone through to its end\n", all ? "PASS" : "FAIL");
	printf("%s: home: the player is found in %.1f of 100 homes in the end, and must be in %.0f\n", enough ? "PASS" : "FAIL", (double)later_share,
		(double)LATER_LEAST);
	printf("%s: home: and at once in %.1f of 100, and must be in %.0f\n", soon ? "PASS" : "FAIL", (double)once_share, (double)AT_ONCE_LEAST);
	printf("checks: %d passed, %d failed\n", all + enough + soon, 3 - all - enough - soon);
	return !(all && enough && soon);
}
