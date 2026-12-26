// The whole tracker on two kinds of processor: on GitHub's own, by the compiler's vectors, and on one of the console's kind, which has the
// highest byte of a number first and goes by the other half of src/four.h. The first draws some films, goes through them, and writes them
// down with what it has made of each picture; the second goes through them again and has to come to the same, but for what other last digits
// change. Built with FOUR_CHECKED, it stops at any vector that is loaded or stored off 16 bytes, which the console passes over in silence.
//	both_test draw    writes the films to its output
//	both_test read    reads them from its input

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "../src/film.h"
#include "../src/player.h"
#include "sitters.h"

enum {
	PICTURES = 135,
	// They stand there for so many, then do what they are shown.
	STANDS = 30,
};
// As far apart may both have the joints on average, metres: along the edges of a person a last digit decides now and then which limb a point
// is taken for.
static const float APART_MOST = 0.030f;

// Two on a sofa behind a table, too, of whom only the heads are found at first (src/heads.c).
static const struct {
	const char *name;
	MoveId move;
	float faces, away;
	bool sit;
} films[] = {
	{ "squats", MOVE_SQUAT, 0.0f, 2.2f, false },
	{ "leg raises, seen from the side", MOVE_SIDE_LEG, 1.57f, 2.4f, false },
	{ "marching, too near", MOVE_MARCH, 0.0f, 1.7f, false },
	{ "two who sit", MOVE_NONE, 0.0f, 0.0f, true },
};
enum { FILMS = sizeof films / sizeof films[0] };

// What is made of a picture, and the picture: numbers of 32 bits, and then those of 16.
typedef struct {
	uint32_t found, count, stand, side, heads, places, spots, solid;
	float joint[JOINTS][3];
} Made;

typedef struct {
	uint32_t film, picture;
	float up[3];
	Made made;
	uint16_t mm[OUTLINE_PLACES];
} Shot;

static unsigned passed;
static unsigned failed;
static Player player;
static PlayerView view;
static Shot shot;
// How many numbers were none.
static uint32_t odd;

static void check(bool good, const char *what)
{
	passed += good;
	failed += !good;
	if (!good)
		printf("FAIL: %s\n", what);
}

// Files have the highest byte first, as the console does.
static void highest_first(void)
{
	const uint16_t one = 1;
	if (*(const uint8_t *)&one == 0)
		return;
	uint8_t *const bytes = (uint8_t *)&shot;
	for (size_t i = 0; i < offsetof(Shot, mm); i += 4) {
		uint32_t word;
		memcpy(&word, &bytes[i], sizeof word);
		word = __builtin_bswap32(word);
		memcpy(&bytes[i], &word, sizeof word);
	}
	for (uint32_t i = 0; i < OUTLINE_PLACES; i++)
		shot.mm[i] = __builtin_bswap16(shot.mm[i]);
}

// By its bits, whatever the compiler takes for granted.
static bool is_number(float value)
{
	uint32_t bits;
	memcpy(&bits, &value, sizeof bits);
	return (bits & 0x7F800000) != 0x7F800000;
}

static void make(Made *made)
{
	const MoveId move = shot.picture < STANDS ? MOVE_NONE : films[shot.film].move;
	const PlayerTask task = { .move = move, .side = LEFT, .turn = 1, .counting = move != MOVE_NONE, .sight = true };
	if (shot.picture == 0)
		player_start(&player);
	player_set(&player, &task);
	player_take(&player, shot.mm, vec(shot.up[0], shot.up[1], shot.up[2]), 1.0f / 30.0f, &view);
	*made = (Made){ .found = view.body.found, .count = view.count, .stand = view.stand, .side = view.side,
		.heads = player.outline.heads.count, .places = player.outline.count };
	for (uint32_t i = 0; i < OUTLINE_PLACES; i++) {
		made->spots += player.sight.spot[i];
		odd += !is_number(player.outline.x[i]) || !is_number(player.outline.y[i]) || !is_number(player.outline.z[i]);
	}
	for (uint32_t i = 0; i < view.mirror.rows * view.mirror.columns; i++) {
		made->solid += view.mirror.points[i].solid;
		odd += !is_number(view.mirror.points[i].at.x) || !is_number(view.mirror.points[i].at.y) || !is_number(view.mirror.points[i].at.z);
	}
	for (uint32_t i = 0; i < JOINTS; i++) {
		const Vec at = view.body.joint[i];
		const float each[3] = { at.x, at.y, at.z };
		memcpy(made->joint[i], each, sizeof each);
		odd += !is_number(at.x) || !is_number(at.y) || !is_number(at.z) || !is_number(view.body.sure[i]);
	}
}

static void draw(uint32_t number)
{
	static Film film;
	film_start(&film);
	Scene *const scene = &film.scene;
	if (films[number].sit) {
		sitters_room(scene);
	} else {
		scene->away = films[number].away;
		scene->wall = scene->away + 1.0f;
		scene->high = 0.7f;
		scene_dress(scene, 11 + number);
		film.faces = films[number].faces;
	}
	for (uint32_t i = 0; i < PICTURES; i++) {
		Skeleton placed;
		if (films[number].sit) {
			Pose pose;
			Skeleton figure;
			sitters_two(scene, (float)i / 30.0f, (Waves){ 1.0f, 3.0f }, (Waves){ 3.0f, 4.0f }, 0.03f, &pose);
			figure_solve(&pose, &figure);
			scene_place(scene, &figure, &placed);
			scene->seed++;
			scene_see(scene, &placed, shot.mm, NULL);
		} else {
			if (i == STANDS)
				film_show(&film, films[number].move, LEFT);
			film_next(&film, 1.0 / 30.0, shot.mm, &placed);
		}
		const Vec up = scene_up(scene);
		shot.film = number;
		shot.picture = i;
		shot.up[0] = up.x;
		shot.up[1] = up.y;
		shot.up[2] = up.z;
		make(&shot.made);
		highest_first();
		(void)fwrite(&shot, sizeof shot, 1, stdout);
		highest_first();
	}
}

static uint32_t apart(uint32_t one, uint32_t other)
{
	return one > other ? one - other : other - one;
}

static void go_through(uint32_t number)
{
	float sum = 0.0f;
	uint32_t found = 0;
	uint32_t both = 0;
	uint32_t others = 0;
	uint32_t pictures = 0;
	Made made = { .found = 0 };
	while (pictures < PICTURES && fread(&shot, sizeof shot, 1, stdin) == 1) {
		highest_first();
		pictures++;
		make(&made);
		found += made.found;
		others += made.found != shot.made.found || made.stand != shot.made.stand || made.side != shot.made.side ||
			made.heads != shot.made.heads || apart(made.places, shot.made.places) > 20 ||
			apart(made.spots, shot.made.spots) > shot.made.spots / 50 || apart(made.solid, shot.made.solid) > shot.made.solid / 20;
		if (!made.found || !shot.made.found)
			continue;
		both++;
		for (uint32_t i = 0; i < JOINTS; i++) {
			const float *const a = made.joint[i];
			const float *const b = shot.made.joint[i];
			sum += vec_length(vec(a[0] - b[0], a[1] - b[1], a[2] - b[2])) / JOINTS;
		}
	}
	const float mean = both ? sum / (float)both : 0.0f;
	printf("%s: found in %u of %u pictures, %u counted there and %u here; the joints %.1f mm apart; %u pictures seen otherwise\n", films[number].name,
		(unsigned)found, (unsigned)pictures, (unsigned)shot.made.count, (unsigned)made.count, (double)mean * 1000.0, (unsigned)others);
	check(pictures == PICTURES && shot.film == number, "all of the film is there");
	check(both > PICTURES / 3 && mean < APART_MOST, "both have the joints in the same places");
	// One of them may have the last one just done.
	check(apart(made.count, shot.made.count) <= 1, "both count as many");
	check(others <= PICTURES / 10, "both see the same");
}

int main(int count, char **words)
{
	const bool draws = count > 1 && strcmp(words[1], "draw") == 0;
	for (uint32_t i = 0; i < FILMS; i++) {
		if (draws)
			draw(i);
		else
			go_through(i);
	}
	if (draws)
		return odd != 0;
	check(odd == 0, "every number is one");
	printf("the tracker on both kinds of processor: %u passed, %u failed\n", passed, failed);
	return failed != 0;
}
