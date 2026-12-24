// Tests the player's own colours, on GitHub's machine: src/align.c, which finds how the colour lens lies to the depth camera's,
// and src/skin.c, which gives the mirror its colours, with somebody drawn (src/film.c, src/scene.c) whose shirt is red on the
// one side and blue on the other, before a room in which all is green.
//
//	colour_test [how many sensors; with fewer than four, little else is tried]

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "../src/film.h"
#include "../src/player.h"
#include "../src/put.h"
#include "../src/skin.h"

enum {
	PROCESSES = 4,
	SENSORS_MOST = 200,
	// Before so many sensors the player is alone, before those after them others are about as well.
	ALONE = 32,
	RATE = 30,
	// A dot is seen right if none of its three parts is farther off than this.
	OFF_MOST = 40,
	TRIANGLES = 7000,
};

typedef struct {
	bool done, found;
	// After how many seconds the lens was found; how far off it is then and at the end, places of the colour picture; and the
	// most it was off at any time.
	float after, off, most;
	float margin, mirror_margin;
	// After how many looks at the end; and how far off the best guess is then, whether or not it is relied on.
	uint32_t looks;
	float guess;
	// The mirror's way round and the greens' diagonal are right; and by how much the one differs more than the other.
	bool right, diagonal;
	float unlike;
} Outcome;

static Film film;
static Player player;
static PlayerView view;
static Skin skin;
static SceneEye eye;
static uint8_t picture[COLOUR_BYTES];
static uint8_t truth[COLOUR_BYTES];
static uint32_t seed = 1;
// Whether following the player takes too long in every picture, as it may on the console.
static bool late_always;
// How long a picture takes to follow and then to colour, seconds: without a look at the lens, and with one.
static struct {
	double follow, colour;
	uint32_t pictures;
} took[2];
static Outcome *outcomes;
static unsigned passed;
static unsigned failed;

static void check(bool good, const char *what)
{
	passed += good;
	failed += !good;
	printf("%s: colours: %s\n", good ? "PASS" : "FAIL", what);
}

// 0 to 1, evenly.
static float roll(void)
{
	seed ^= seed << 13;
	seed ^= seed >> 17;
	seed ^= seed << 5;
	return (float)(seed >> 8) / 16777216.0f;
}

static float about(float middle, float most)
{
	return middle + most * (2.0f * roll() - 1.0f);
}

static void show(MoveId move)
{
	static uint32_t turn;
	film_show(&film, move, LEFT);
	const PlayerTask task = { .move = move, .side = LEFT, .turn = ++turn };
	player_set(&player, &task);
}

// Somebody else, before another sensor, who stands there.
static void start(void)
{
	film_start(&film);
	player_start(&player);
	skin_start(&skin);
	scene_eye_usual(&eye);
	memset(&view, 0, sizeof view);
	show(MOVE_NONE);
}

static double seconds_now(void)
{
	struct timespec now;
	(void)clock_gettime(CLOCK_THREAD_CPUTIME_ID, &now);
	return (double)now.tv_sec + (double)now.tv_nsec / 1e9;
}

// The next picture, with a colour picture from `late` seconds before it, or without one.
static void step(double late, bool coloured)
{
	static uint16_t mm[OUTLINE_PLACES];
	Skeleton placed;
	const double all = 1.0 / RATE;
	if (late > 0.0)
		film_step(&film, all - late, &placed);
	if (late > 0.0 && coloured)
		scene_colours(&film.scene, &placed, &eye, false, picture);
	film_next(&film, late > 0.0 ? late : all, mm, &placed);
	if (late <= 0.0 && coloured)
		scene_colours(&film.scene, &placed, &eye, false, picture);
	eye.seed++;
	const double began = seconds_now();
	player_take(&player, mm, scene_up(&film.scene), (float)all, &view);
	const double followed = seconds_now();
	const uint32_t looks = skin.align.looks;
	skin_take(&skin, &player.outline, coloured ? picture : NULL, (float)all, late_always, &view.mirror);
	if (coloured && skin.found) {
		const uint32_t looked = skin.align.looks != looks;
		took[looked].follow += followed - began;
		took[looked].colour += seconds_now() - followed;
		took[looked].pictures++;
	}
	// What an eye would see that stood where the depth camera does.
	SceneEye straight = eye;
	straight.lens = (ColourLens){ .size = 1.0f };
	straight.grain = 0.0f;
	straight.swapped = false;
	if (coloured && skin.own > 0.0f)
		scene_colours(&film.scene, &placed, &straight, false, truth);
}

// The lens is known from the start.
static void know(const ColourLens *lens)
{
	skin.next = *lens;
	skin.lens = *lens;
	skin.found = true;
}

static bool green(uint32_t rgb)
{
	const uint32_t most = (rgb >> 16 & 0xFF) > (rgb & 0xFF) ? rgb >> 16 & 0xFF : rgb & 0xFF;
	return (rgb >> 8 & 0xFF) * 5 > most * 6;
}

static uint32_t square(const uint8_t *of, uint32_t row, uint32_t column)
{
	const uint8_t *const above = of + (uint32_t)(2 * row * COLOUR_WIDTH) + 2 * column;
	const uint8_t *const below = above + COLOUR_WIDTH;
	return (uint32_t)above[1] << 16 | (uint32_t)(above[0] + below[1]) / 2 << 8 | below[0];
}

// Whether what the mirror was given is what should be there, as bright as the skin makes it.
static bool alike(uint32_t given, uint32_t rgb)
{
	bool all = true;
	for (uint32_t shift = 0; shift < 24; shift += 8) {
		const float part = fminf((float)(rgb >> shift & 0xFF) * skin.gain, 255.0f);
		all = all && fabsf((float)(given >> shift & 0xFF) - part) <= OFF_MOST * skin.gain;
	}
	return all;
}

static uint32_t mean_of(const uint32_t dots[4])
{
	uint32_t mean = 0;
	for (uint32_t shift = 0; shift < 24; shift += 8)
		mean |= ((dots[0] >> shift & 0xFF) + (dots[1] >> shift & 0xFF) + (dots[2] >> shift & 0xFF) + (dots[3] >> shift & 0xFF)) / 4
			<< shift;
	return mean;
}

typedef struct {
	uint32_t dots, right, corners, corners_right, points, green;
} Seen;

// Of this picture, as the mirror has it: the dots that lie deep among the player's, and the skin's corners there; and all of the
// skin that shows more than half.
static void look(Seen *seen)
{
	const Mirror *const mirror = &view.mirror;
	for (uint32_t row = 0; row < mirror->rows; row++) {
		for (uint32_t column = 0; column < mirror->columns; column++) {
			const uint32_t point = row * mirror->columns + column;
			const uint32_t place_row = row + mirror->first_row;
			const uint32_t place_column = column + mirror->first_column;
			const uint32_t place = place_row * DEPTH_COLUMNS + place_column;
			if (mirror->points[point].solid >= 128) {
				seen->points++;
				seen->green += green(mirror->rgb[point]);
			}
			if (skin.kind[place] != 3)
				continue;
			uint32_t there[4];
			for (uint32_t i = 0; i < 4; i++) {
				const uint32_t down = 2 * place_row + i / 2;
				const uint32_t across = 2 * place_column + i % 2;
				there[i] = square(truth, down, across);
				seen->dots++;
				seen->right += alike(mirror->dots[down * MIRROR_DOTS_ACROSS + across], there[i]);
			}
			seen->corners++;
			seen->corners_right += alike(mirror->rgb[point], mean_of(there));
		}
	}
}

static float of_100(uint32_t some, uint32_t all)
{
	return all ? 100.0f * (float)some / (float)all : 0.0f;
}

// How well the colours lie where they belong, with a lens that is known but for so many places it is off, and late pictures.
static void test_known(const char *how, float off, double late, float right_least, float green_most)
{
	enum { STANDS = RATE / 2, GOES_OVER = 4 * RATE, SHOWN = 3 * RATE };
	static const MoveId moves[] = { MOVE_NONE, MOVE_SQUAT, MOVE_SIDE_REACH, MOVE_MARCH, MOVE_JACKS, MOVE_PUSH_UP };
	Seen all = { .dots = 0 };
	char what[400];
	size_t used = put(what, sizeof what, "%s:", how);
	for (uint32_t i = 0; i < sizeof moves / sizeof moves[0]; i++) {
		start();
		ColourLens lens = eye.lens;
		lens.aside += off;
		know(&lens);
		Seen seen = { .dots = 0 };
		for (uint32_t k = 0; k < STANDS + GOES_OVER + SHOWN; k++) {
			if (k == STANDS)
				show(moves[i]);
			step(late, k >= STANDS + GOES_OVER);
			// The skin's own looks at the lens have no say here.
			know(&lens);
			if (k >= STANDS + GOES_OVER)
				look(&seen);
		}
		used = put_more(what, sizeof what, used, " %s %.1f right, %.1f green;", moves[i] ? move_key(moves[i]) : "standing",
			(double)of_100(seen.right, seen.dots), (double)of_100(seen.green, seen.points));
		all.dots += seen.dots;
		all.right += seen.right;
		all.corners += seen.corners;
		all.corners_right += seen.corners_right;
		all.points += seen.points;
		all.green += seen.green;
	}
	// A corner's colour is the mean of what lies about it, which two colours that meet there make a third.
	const float corners_least = right_least - 1.5f;
	const float right = of_100(all.right, all.dots);
	const float corners = of_100(all.corners_right, all.corners);
	const float greens = of_100(all.green, all.points);
	(void)put_more(what, sizeof what, used, " in all %.1f of 100 of %u dots right, at least %.1f; %.1f of the corners, at least "
		"%.1f; %.1f green, at most %.1f", (double)right, (unsigned)all.dots, (double)right_least, (double)corners,
		(double)corners_least, (double)greens, (double)green_most);
	check(all.dots > 1000000 && right >= right_least && corners >= corners_least && greens <= green_most, what);
}

// How far apart two lenses have the player's places, on average, places of the colour picture.
static float lenses_apart(const ColourLens *one, const ColourLens *other)
{
	float sum = 0.0f;
	uint32_t count = 0;
	for (uint32_t place = 0; place < OUTLINE_PLACES; place += 3) {
		if (!player.outline.player[place])
			continue;
		float x[2];
		float y[2];
		const float column = (float)(place % DEPTH_COLUMNS);
		const float row = (float)(place / DEPTH_COLUMNS);
		const float metres = (float)player.outline.mm[place] / 1000.0f;
		colour_seen(one, column, row, metres, &x[0], &y[0]);
		colour_seen(other, column, row, metres, &x[1], &y[1]);
		sum += hypotf(x[0] - x[1], y[0] - y[1]);
		count++;
	}
	return count ? sum / (float)count : 0.0f;
}

// What they do before one sensor after another; whoever does nothing only sways. Some of it is nearly the same on the left and
// on the right: then it can't be told which way round the lens has them, and nothing must be made of it.
static const MoveId tried[] = { MOVE_MARCH, MOVE_SIDE_REACH, MOVE_LUNGE, MOVE_STEP_TOUCH, MOVE_SQUAT, MOVE_NONE, MOVE_HIGH_KNEES,
	MOVE_SIDE_LEG, MOVE_JACKS, MOVE_BUTT_KICKS, MOVE_BOXING, MOVE_NONE, MOVE_ARM_CIRCLES, MOVE_CALF_RAISE, MOVE_BREATHE,
	MOVE_TWIST };

static MoveId move_before(uint32_t which)
{
	return tried[which % (sizeof tried / sizeof tried[0])];
}

// How somebody does a move who takes so many seconds for each.
static void doing(MoveId move, float seconds, float each, Skeleton *figure)
{
	Pose pose;
	move_pose(move, seconds / each - floorf(seconds / each), LEFT, &pose);
	figure_solve(&pose, figure);
}

// Puts somebody else into the room, whose colours change as well: they walk to and fro behind the player, near them or farther
// off, or train beside them, the same or something else.
static void others_about(uint32_t which, float seconds)
{
	enum { WALKS, TRAINS, WALKS_NEAR, DOES_THE_SAME, KINDS };
	static Skeleton other;
	Scene there = film.scene;
	Skeleton figure = film.now;
	film.scene.other = NULL;
	const uint32_t kind = which % KINDS;
	if (kind == WALKS || kind == WALKS_NEAR) {
		// Each way takes five seconds, of which they are out of sight for the last.
		const float way = floorf(seconds / 5.0f);
		const float x = -1.9f + 0.95f * (seconds - 5.0f * way);
		if (x > 1.9f)
			return;
		const float to_right = fmodf(way, 2.0f) < 1.0f ? 1.0f : -1.0f;
		doing(MOVE_MARCH, seconds, 1.1f, &figure);
		there.away += kind == WALKS ? 1.1f : 0.7f;
		there.aside = to_right * x;
		there.turned = to_right * 1.5708f;
	} else if (kind == TRAINS) {
		doing(MOVE_JACKS, seconds, 1.3f, &figure);
		there.aside -= 1.2f;
	} else {
		there.aside += 1.0f;
	}
	scene_place(&there, &figure, &other);
	film.scene.other = &other;
}

// Somebody before a sensor whose lenses lie somehow, in some clothes, room and light.
static void find(uint32_t which, Outcome *outcome)
{
	enum { STANDS = RATE, DOES = 12 * RATE };
	const double all = 1.0 / RATE;
	seed = 77 + which * 7919;
	for (uint32_t i = 0; i < 5; i++)
		(void)roll();
	start();
	eye.lens.mirrored = roll() < 0.5f;
	eye.lens.aside = about(eye.lens.aside, 13.0f);
	eye.lens.down = about(eye.lens.down, 7.0f);
	eye.lens.size = about(eye.lens.size, 0.02f);
	eye.wall = (SceneWall)(roll() * WALLS);
	eye.dress = (SceneDress)(roll() * DRESSES);
	eye.grain = 0.01f + 0.03f * roll();
	eye.warm = about(0.0f, 0.15f);
	eye.swapped = roll() < 0.5f;
	eye.shade = roll() < 0.33f ? 0.0f : 0.15f + 0.35f * roll();
	eye.lamp = vec(about(0.0f, 1.5f), 2.3f, about(-1.2f, 0.8f));
	film.scene.sofa = roll() < 0.3f;
	film.scene.aside = about(0.0f, 0.4f);
	film.scene.away = about(2.7f, 0.5f);
	film.scene.wall = film.scene.away + 0.8f + 0.8f * roll();
	if (which >= ALONE)
		film.scene.wall = film.scene.away + 2.4f;
	// The two pictures aren't of quite the same moment.
	const double late = about(0.008f, 0.024f);
	const float light = about(0.8f, 0.2f);
	float exposed = 1.0f;
	double ahead = 0.0;
	*outcome = (Outcome){ .found = false };
	for (uint32_t i = 0; i < STANDS + DOES; i++) {
		if (i == STANDS)
			show(move_before(which));
		if (move_before(which) == MOVE_NONE)
			film.scene.aside += 0.0008f * cosf((float)i * 0.04f);
		// The camera sets itself to the light every so often.
		if (roll() < 0.05f)
			exposed = fminf(fmaxf(exposed * about(1.0f, 0.2f), 0.5f), 1.2f);
		eye.light = exposed * light * (1.0f + 0.05f * sinf((float)i * 0.05f));
		eye.seed++;
		if (which >= ALONE)
			others_about(which, (float)i / RATE);
		static uint16_t mm[OUTLINE_PLACES];
		Skeleton placed;
		const bool wants = align_wants(&skin.align);
		if (wants && late > 0.0) {
			film_step(&film, all - ahead - late, &placed);
			scene_colours(&film.scene, &placed, &eye, false, picture);
		}
		film_next(&film, wants && late > 0.0 ? late : all - ahead, mm, &placed);
		ahead = 0.0;
		if (wants && late <= 0.0) {
			film_step(&film, -late, &placed);
			scene_colours(&film.scene, &placed, &eye, false, picture);
			ahead = -late;
		}
		player_take(&player, mm, scene_up(&film.scene), (float)all, &view);
		if (!align_look(&skin.align, &player.outline, picture, &skin.next) && !outcome->found)
			continue;
		if (!outcome->found)
			outcome->after = (float)i / RATE;
		outcome->found = true;
		outcome->off = lenses_apart(&skin.next, &eye.lens);
		outcome->most = fmaxf(outcome->most, outcome->off);
	}
	outcome->margin = align_margin(&skin.align);
	outcome->mirror_margin = align_mirror_margin(&skin.align);
	outcome->looks = skin.align.looks;
	ColourLens guess;
	outcome->guess = align_best(&skin.align, &guess) ? lenses_apart(&guess, &eye.lens) : -1.0f;
	outcome->right = outcome->found && skin.next.mirrored == eye.lens.mirrored;
	outcome->diagonal = align_swapped(&skin.align) == eye.swapped;
	outcome->unlike = skin.align.unlike[!eye.swapped] / fmaxf(skin.align.unlike[eye.swapped], 1.0f);
	outcome->done = true;
}

static void test_finding(uint32_t sensors)
{
	outcomes = mmap(NULL, sizeof(Outcome) * SENSORS_MOST, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (outcomes == MAP_FAILED) {
		perror("mmap");
		exit(1);
	}
	(void)fflush(stdout);
	for (uint32_t process = 0; process < PROCESSES; process++) {
		const pid_t pid = fork();
		if (pid < 0) {
			perror("fork");
			exit(1);
		}
		if (pid)
			continue;
		for (uint32_t i = process; i < sensors; i += PROCESSES)
			find(i, &outcomes[i]);
		_exit(0);
	}
	while (wait(NULL) > 0)
		;
	// Those before whom somebody moves alone, and those with others about.
	uint32_t moving[2] = { 0, 0 };
	uint32_t near[2] = { 0, 0 };
	uint32_t far = 0;
	uint32_t wrong = 0;
	uint32_t diagonals = 0;
	uint32_t done = 0;
	float slowest = 0.0f;
	for (uint32_t i = 0; i < sensors; i++) {
		const Outcome *const outcome = &outcomes[i];
		const MoveId move = move_before(i);
		printf("sensor %2u, %s%s: %s after %4.1f s, %5.1f off at the end, %5.1f at most; %2u looks, the best guess %5.1f off, by %.2f, "
			"the way round by %.2f; the diagonals by %.2f%s%s\n", (unsigned)i, move == MOVE_NONE ? "sways" : move_key(move),
			i < ALONE ? "" : ", others about",
			outcome->found ? "found" : "NOT found", (double)outcome->after, (double)outcome->off, (double)outcome->most,
			(unsigned)outcome->looks, (double)outcome->guess, (double)outcome->margin, (double)outcome->mirror_margin,
			(double)outcome->unlike, outcome->found && !outcome->right ? ", the WRONG way round" : "",
			outcome->diagonal ? "" : ", the WRONG diagonal");
		done += outcome->done;
		diagonals += !outcome->diagonal;
		moving[i >= ALONE] += move != MOVE_NONE;
		near[i >= ALONE] += move != MOVE_NONE && outcome->found && outcome->off <= 5.0f;
		far += outcome->found && outcome->most > 8.0f;
		wrong += outcome->found && !outcome->right;
		slowest = fmaxf(slowest, outcome->after);
	}
	char what[400];
	(void)put(what, sizeof what, "of %u sensors with somebody moving alone before them the lens of %u is found within 5 places, of %u "
		"with others about that of %u, the last after %.1f s; of all %u, %u were ever over 8 off, %u are the wrong way round, and %u "
		"have their greens elsewhere", (unsigned)moving[0], (unsigned)near[0], (unsigned)moving[1], (unsigned)near[1],
		(double)slowest, (unsigned)sensors, (unsigned)far, (unsigned)wrong, (unsigned)diagonals);
	check(done == sensors && near[0] * 100 >= 80 * moving[0] && near[1] * 100 >= 80 * moving[1] && far == 0 && wrong == 0 &&
		diagonals == 0, what);
}

// The whole of it: whoever moves gets their colours, and where they belong, without anything being known before; within so many
// seconds, however long it takes to follow them.
static void test_together(MoveId move, bool late, uint32_t seconds)
{
	start();
	eye.lens.aside += 9.0f;
	eye.lens.down -= 6.0f;
	eye.lens.mirrored = true;
	eye.swapped = true;
	late_always = late;
	uint32_t found = 0;
	for (uint32_t i = 0; i < seconds * RATE; i++) {
		if (i == RATE)
			show(move);
		step(0.008, true);
		found = found || !skin.found ? found : i;
	}
	late_always = false;
	Seen seen = { .dots = 0 };
	look(&seen);
	char what[256];
	(void)put(what, sizeof what, "%s: whoever moves is seen in their colours%s: found after %.1f s, %.1f off after %u looks, %.1f of "
		"100 dots right, %.1f of the skin green", move_key(move),
		late ? ", even where following them always takes long" : "", (double)found / RATE,
		(double)lenses_apart(&skin.lens, &eye.lens), (unsigned)skin.align.looks, (double)of_100(seen.right, seen.dots),
		(double)of_100(seen.green, seen.points));
	check(view.mirror.own == 1.0f && view.mirror.coloured && lenses_apart(&skin.lens, &eye.lens) < 4.0f &&
		of_100(seen.right, seen.dots) > 97.0f && of_100(seen.green, seen.points) < 0.5f, what);
}

// Whether each corner of the picture lies where the skin has the place that it shows.
static bool lies_on_skin(const DrawList *list, const MirrorView *at)
{
	const Mirror *const mirror = &view.mirror;
	uint32_t right = 0;
	for (uint32_t i = 0; i < list->letter_count; i++) {
		const DrawLetter *const letter = &list->letters[i];
		const int32_t column = (int32_t)(letter->u * MIRROR_DOTS_ACROSS) / 2 - (int32_t)mirror->first_column;
		const int32_t row = (int32_t)(letter->v * MIRROR_DOTS_DOWN) / 2 - (int32_t)mirror->first_row;
		if (column < 0 || row < 0 || column >= (int32_t)mirror->columns || row >= (int32_t)mirror->rows)
			return false;
		float x;
		float y;
		mirror_place(at, mirror->points[(uint32_t)row * mirror->columns + (uint32_t)column].at, &x, &y);
		right += fabsf(x - letter->x) < 0.01f && fabsf(y - letter->y) < 0.01f;
	}
	return right > 1000 && right == list->letter_count;
}

// Whether a list is the same as without any colours.
static bool as_ever(void)
{
	static DrawList own;
	static DrawList pale;
	MirrorView at = { .x = 600.0f, .y = 560.0f, .scale = 164.0f, .centre = player.follower.body.joint[JOINT_HIPS] };
	at.centre.y = 0.0f;
	draw_start(&own);
	mirror_draw(&own, &view.mirror, &at, 0xFF8593AE, TRIANGLES);
	if (own.letter_count > 0)
		check(lies_on_skin(&own, &at), "the picture lies on the skin, place on place");
	at.pale = true;
	draw_start(&pale);
	mirror_draw(&pale, &view.mirror, &at, 0xFF8593AE, TRIANGLES);
	return own.corner_count == pale.corner_count && own.letter_count == pale.letter_count &&
		own.command_count == pale.command_count && pale.corner_count > 3000 && pale.letter_count == 0 &&
		memcmp(own.corners, pale.corners, own.corner_count * sizeof own.corners[0]) == 0;
}

static void test_light(void)
{
	start();
	eye.dress = DRESS_LIGHT;
	step(0.0, true);
	check(!view.mirror.coloured && view.mirror.own == 0.0f, "nothing is shown before the lens is known");
	know(&eye.lens);
	for (uint32_t i = 0; i < 10; i++) {
		step(0.0, true);
		know(&eye.lens);
	}
	const float half = view.mirror.own;
	check(half > 0.5f && half < 0.8f, "the colours fade in");
	for (uint32_t i = 0; i < 2 * RATE; i++) {
		step(0.0, true);
		know(&eye.lens);
	}
	check(view.mirror.own == 1.0f && view.mirror.coloured && !as_ever(), "and are all there");
	step(0.0, false);
	check(!view.mirror.coloured && as_ever(), "without a picture the skin is as ever");
	check(view.mirror.own > 0.9f, "but the light behind them doesn't flicker for one that is missing");
	step(0.0, true);
	know(&eye.lens);
	check(view.mirror.own > 0.9f && view.mirror.coloured, "nor do the colours begin anew");
	// Half as light, then a tenth of that.
	eye.light = 0.5f;
	for (uint32_t i = 0; i < 4 * RATE; i++) {
		step(0.0, true);
		know(&eye.lens);
	}
	char what[160];
	(void)put(what, sizeof what, "half the light is made up for, %.2f times", (double)skin.gain);
	check(view.mirror.own == 1.0f && skin.gain > 1.2f && fabsf(skin.mean * skin.gain - 105.0f) < 8.0f, what);
	eye.light = 0.12f;
	for (uint32_t i = 0; i < RATE; i++) {
		step(0.0, true);
		know(&eye.lens);
	}
	check(view.mirror.own == 0.0f && skin.dark && as_ever(), "in the dark the skin is as ever");
	eye.light = 0.8f;
	for (uint32_t i = 0; i < RATE; i++) {
		step(0.0, true);
		know(&eye.lens);
	}
	check(view.mirror.own == 1.0f && !skin.dark, "and the colours come back with the light");
	// Another lens is found, far from the one in use: the colours go, and come back lying right.
	ColourLens other = eye.lens;
	other.aside += 12.0f;
	eye.lens = other;
	skin.next = other;
	bool gone = false;
	for (uint32_t i = 0; i < 2 * RATE; i++) {
		step(0.0, true);
		skin.next = other;
		gone = gone || view.mirror.own == 0.0f;
	}
	check(gone && view.mirror.own == 1.0f && skin.lens.aside == other.aside, "another lens is gone over to unseen");
	other.aside += 2.0f;
	eye.lens = other;
	bool stayed = true;
	for (uint32_t i = 0; i < RATE; i++) {
		step(0.0, true);
		skin.next = other;
		stayed = stayed && view.mirror.own == 1.0f;
	}
	check(stayed && fabsf(skin.lens.aside - other.aside) < 0.01f, "one that is nearly the same is glided to");
	// The player goes away: what is drawn by how much of the colours shows goes with them, and slowly.
	film.scene.nobody = true;
	float before = view.mirror.own;
	float most = 0.0f;
	uint32_t after = 0;
	for (uint32_t i = 0; i < RATE; i++) {
		step(0.0, true);
		most = fmaxf(most, before - view.mirror.own);
		before = view.mirror.own;
		after += before > 0.0f;
	}
	(void)put(what, sizeof what, "whoever goes away fades within %.2f s, by %.2f a picture at most", (double)after / RATE, (double)most);
	check(!view.mirror.coloured && before == 0.0f && most < 0.08f && after < 22, what);
}

int main(int argc, char **argv)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	const uint32_t sensors = argc > 1 ? (uint32_t)atoi(argv[1]) : ALONE + 16;
	if (sensors >= 4) {
		test_known("where they belong", 0.0f, 0.0, 99.0f, 0.2f);
		test_known("three places off and 16 ms late", 3.0f, 0.016, 96.5f, 1.0f);
		test_together(MOVE_SQUAT, true, 15);
	}
	// Whose height a march hardly tells.
	test_together(MOVE_MARCH, false, 10);
	test_light();
	for (uint32_t i = 0; i < 2; i++)
		printf("a picture takes %.2f ms to follow and %.2f ms to colour here, %s a look at the lens\n",
			1000.0 * took[i].follow / fmax(took[i].pictures, 1.0), 1000.0 * took[i].colour / fmax(took[i].pictures, 1.0),
			i ? "with" : "without");
	test_finding(sensors < SENSORS_MOST ? sensors : SENSORS_MOST);
	printf("checks: %u passed, %u failed\n", passed, failed);
	return failed != 0;
}
