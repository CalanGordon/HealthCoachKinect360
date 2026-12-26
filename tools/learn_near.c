// learn_near <seed> <count> <file> up|level: what is hardest to follow in a small room, for tools/learn.py to try a net on: people near a sensor on
// a low shelf, in loose clothes, their legs together, upright or squatting to any depth. The lens is 0.6 m high; it looks up by 6 degrees, so that
// their feet are out of its picture as a rule, or stands level, so that their head is.
// learn_near <seed> <count> <file>: the like, to learn from: the lens a little higher or lower, a third of them turned any way or dressed
// otherwise, a quarter with their legs apart, now and then at something else; and many of the squats deep, which are the hardest.
// All else is as in tools/crowd_film.c, whose films these are, so that src/outline.c finds them by itself. `sh tools/crowd.sh` builds it in the
// place of tools/crowd.c. To a <file> that is called .png it draws up to 15 of them instead.

#include <stdio.h>

#include "crowd_film.c"

// As far apart may the ankles be, and the knees, metres on somebody of 1.75 m.
static const float ANKLES_MOST = 0.17f;
static const float KNEES_MOST = 0.24f;

static bool legs_together(const Skeleton *figure)
{
	return vec_length(vec_sub(figure->ankle[LEFT], figure->ankle[RIGHT])) < ANKLES_MOST &&
		vec_length(vec_sub(figure->knee[LEFT], figure->knee[RIGHT])) < KNEES_MOST;
}

static void dress_loosely(Dice *dice, Scene *scene)
{
	SceneClothes *const wears = &scene->wears;
	wears->top = dice_between(dice, 0.62f, 0.85f);
	wears->top_loose = dice_between(dice, 0.04f, 0.09f);
	wears->top_flare = dice_between(dice, 0.0f, 0.04f);
	wears->trouser = fmaxf(wears->trouser, 0.6f);
	wears->trouser_loose = dice_between(dice, 0.02f, 0.07f);
}

typedef enum { LOOKS_UP, LOOKS_LEVEL, TO_LEARN } Looks;

static void begin_near(CrowdFilm *film, uint32_t seed, uint32_t number, Looks looks)
{
	memset(film, 0, sizeof *film);
	film->dice = dice_for(seed, number);
	Dice *const dice = &film->dice;
	Scene *const scene = &film->scene;
	do {
		film->who = dice_roll(dice);
		make_person(dice, film->who, scene);
	} while (scene->wears.skirt > 0.0f);
	if (looks != TO_LEARN || dice_chance(dice, 0.7f))
		dress_loosely(dice, scene);
	film->size = size_of(scene);
	const bool level = looks == LOOKS_LEVEL || (looks == TO_LEARN && dice_chance(dice, 0.5f));
	scene->high = dice_between(dice, 0.55f, 0.65f);
	scene->down = (level ? dice_between(dice, 0.0f, 3.0f) : -dice_between(dice, 5.0f, 7.0f)) * DEGREE;
	film->z = dice_between(dice, level ? 1.3f : 1.1f, 2.0f);
	if (looks == TO_LEARN) {
		scene->high += dice_about(dice, -0.15f, 0.25f);
		scene->down += 2.5f * DEGREE * dice_bell(dice);
		film->z += dice_between(dice, 0.0f, 0.4f);
	}
	film->x = dice_about(dice, -0.3f, 0.3f);
	furnish(dice, film);
	film->leans = vec(0.006f * dice_bell(dice), 0.0f, 0.006f * dice_bell(dice));
	film->side = dice_chance(dice, 0.5f) ? 1.0f : -1.0f;
	film->empty = dice_chance(dice, 0.65f) ? 8 + dice_one_of(dice, 12) : 0;
	film->comes = film->empty && dice_chance(dice, 0.7f) ? 7 : 0;
	outline_start(&film->outline);
}

static float slope_of_thighs(const Skeleton *figure)
{
	const Vec thigh = vec_sub(figure->knee[LEFT], figure->hip[LEFT]);
	return acosf(fminf(fmaxf(-thigh.y / vec_length(thigh), -1.0f), 1.0f)) / DEGREE;
}

// A squat, or some moments of standing: twice as many pictures of the former.
static void begin_near_act(CrowdFilm *film, Looks looks)
{
	Dice *const dice = &film->dice;
	const bool squats = dice_chance(dice, 0.5f);
	const bool together = looks != TO_LEARN || dice_chance(dice, 0.75f);
	const bool deep = looks == TO_LEARN && squats && dice_chance(dice, 0.5f);
	const bool any = looks == TO_LEARN && dice_chance(dice, 0.15f);
	Skeleton figure;
	for (;;) {
		crowd_act_any(dice, false, &film->act);
		if (any)
			break;
		if (film->act.what != (squats ? DOES_SQUAT : DOES_STAND))
			continue;
		crowd_act_at(&film->act, 0.5f, &figure);
		if ((!together || legs_together(&figure)) && (!deep || slope_of_thighs(&figure) > 75.0f))
			break;
	}
	film->goes_on = squats ? 9 + dice_one_of(dice, 8) : 4 + dice_one_of(dice, 5);
	film->phase = 0.0f;
	film->pace = 1.0f / (float)film->goes_on;
	film->turned = looks == TO_LEARN && dice_chance(dice, 0.3f) ? dice_between(dice, -180.0f, 180.0f) * DEGREE : dice_about(dice, -30.0f, 30.0f) * DEGREE;
	film->turns = 0.5f * DEGREE * dice_bell(dice);
	film->at_x = film->x + 0.06f * dice_bell(dice);
	film->at_z = film->z + 0.06f * dice_bell(dice);
}

// Whether what is in the picture is what was asked for: whoever would be out of it does something else.
static bool is_asked_for(const CrowdFilm *film)
{
	Skeleton figure;
	crowd_act_at(&film->act, film->phase, &figure);
	return (film->act.what == DOES_STAND || film->act.what == DOES_SQUAT) && legs_together(&figure);
}

int main(int argc, char **argv)
{
	if (argc < 4)
		return 2;
	const char *const path = argv[3];
	const bool draws = strlen(path) > 4 && strcmp(path + strlen(path) - 4, ".png") == 0;
	const Looks looks = argc < 5 ? TO_LEARN : strcmp(argv[4], "up") == 0 ? LOOKS_UP : LOOKS_LEVEL;
	// Of the pictures of a film, which are much alike, every eleventh is drawn.
	enum { DRAWN = 15, APART = 11 };
	const uint32_t count = draws ? DRAWN * APART : (uint32_t)strtoul(argv[2], NULL, 10);
	FILE *const file = draws ? stdout : fopen(path, "wb");
	static CrowdLook look, drawn[DRAWN];
	Crowd crowd;
	if (!file || !crowd_start(&crowd, (uint32_t)strtoul(argv[1], NULL, 10) ^ 0x6F776E72u))
		return 1;
	for (uint32_t made = 0; made < count;) {
		CrowdFilm *const film = crowd.film;
		if (!crowd.left) {
			begin_near(film, crowd.seed, crowd.number++, looks);
			crowd.left = 60 + film->empty;
		}
		crowd.left--;
		if (!film->empty && !film->comes && !film->goes_on)
			begin_near_act(film, looks);
		if (!next_picture(&crowd, &look) || (looks != TO_LEARN && !is_asked_for(film)))
			continue;
		if (draws)
			drawn[made++ / APART] = look;
		else
			made += (uint32_t)fwrite(&look.sample, sizeof look.sample, 1, file);
	}
	const CrowdFound *const found = &crowd.films;
	printf("%u films, %u pictures: nobody found in %u, something else above all in %u; missed %.1f%% of their places, %.1f%% of what was taken wasn't theirs\n",
		crowd.number, found->pictures, found->lost, found->elsewhere, 100.0 * found->missed / found->good, 100.0 * found->wrong / found->good);
	if (draws)
		return crowd_draw(drawn, DRAWN, path) ? 0 : 1;
	return fclose(file) == 0 ? 0 : 1;
}
