// Draws people for tools/learn.py to learn from, each before a sensor of their own, and says where their joints are.
//   crowd <seed> <count> <file>              writes so many samples (tools/sample.h); the same for the same seed
//   crowd look <seed> <count> <picture.png>  draws samples from here and there instead, to be looked at: 15 to a picture is about right
//   crowd film <seed> <count> <picture.png>  the same of samples that follow each other
//   crowd one <seed> <number> <picture.png>  draws one of them, large, by the number that both of these print
//   crowd names                              what the numbers in `what` mean (tools/crowd.h)
// `sh tools/crowd.sh <program> [<folder with stb_image_write.h>]` builds it. Several of these with seeds of their own may run side by
// side. Nobody is in the samples of two seeds, but the same person may be in many of one: who % 10 == 0 are kept for trying only.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "crowd.h"

// Samples of a film are much alike, so that so many are written in no order at all, and `look` shows one in so many.
enum { SHUFFLED = 4096, APART = 67 };

static double now(void)
{
	struct timespec at;
	(void)clock_gettime(CLOCK_MONOTONIC, &at);
	return (double)at.tv_sec + (double)at.tv_nsec / 1e9;
}

static void tell_found(const char *which, const CrowdFound *found)
{
	const double all = found->pictures + 1e-9;
	const double good = found->good + 1e-9;
	fprintf(stderr, "crowd: of %u pictures %s the finder had nobody in %.1f of 100 and something else in %.1f; of the others it missed "
		"%.1f of 100 places (more than a tenth of them in %.1f of 100), and %.1f were wrong (%.1f)\n", found->pictures, which,
		100.0 * found->lost / all, 100.0 * found->elsewhere / all, 100.0 * found->missed / good, 100.0 * found->much_missed / good,
		100.0 * found->wrong / good, 100.0 * found->much_wrong / good);
}

static bool write_samples(uint32_t seed, uint32_t count, const char *path)
{
	static CrowdLook look;
	Crowd crowd;
	Dice dice = dice_for(seed, UINT32_MAX);
	Sample *const samples = malloc(SHUFFLED * sizeof *samples);
	FILE *const file = fopen(path, "wb");
	if (!file || !samples || !crowd_start(&crowd, seed))
		return false;
	const double began = now();
	bool good = true;
	for (uint32_t done = 0; done < count && good;) {
		const uint32_t some = count - done < SHUFFLED ? count - done : SHUFFLED;
		for (uint32_t i = 0; i < some; i++) {
			crowd_next(&crowd, &look);
			const uint32_t place = dice_one_of(&dice, i + 1);
			samples[i] = samples[place];
			samples[place] = look.sample;
		}
		good = fwrite(samples, sizeof *samples, some, file) == some;
		done += some;
	}
	good = fclose(file) == 0 && good;
	fprintf(stderr, "crowd: %u samples of seed %u, %.0f a second\n", count, seed, count / (now() - began));
	tell_found("in films", &crowd.films);
	tell_found("by themselves", &crowd.singles);
	free(samples);
	return good;
}

static void tell(uint32_t number, const CrowdLook *look)
{
	const Scene *const scene = &look->scene;
	const SceneClothes *const wears = &scene->wears;
	const SceneBuild *const build = &scene->build;
	printf("%u: who %u, %s, %.2f m, stout %.2f, turned %.0f, %.1f m off, lens %.2f m, down %.0f; top %.2f +%.3f +%.2f open %.2f, "
		"sleeve %.2f +%.3f, trousers %.2f +%.3f, skirt %.2f, folds %.3f, hair %d, held %d, belly %.2f, bust %.2f\n", number,
		look->sample.who, crowd_does(look->sample.what), look->sample.size * 1.75f, scene->stout, look->sample.turned * 57.3f,
		scene->away, scene->high, scene->down * 57.3f, wears->top, wears->top_loose, wears->top_flare, wears->top_gap, wears->sleeve,
		wears->sleeve_loose, wears->trouser, wears->trouser_loose, wears->skirt, wears->folds, (int)wears->hair, (int)wears->held,
		build->belly, build->bust);
}

// From the sample `first` on, one in every `apart`.
static bool look_at(uint32_t seed, uint32_t first, uint32_t count, uint32_t apart, const char *path)
{
	CrowdLook *const looks = calloc(count, sizeof *looks);
	Crowd crowd;
	if (!looks || !crowd_start(&crowd, seed))
		return false;
	for (uint32_t i = 0; i < first; i++)
		crowd_next(&crowd, &looks[0]);
	for (uint32_t i = 0; i < count; i++) {
		crowd_next(&crowd, &looks[i]);
		tell(first + i * apart, &looks[i]);
		static CrowdLook passed;
		for (uint32_t k = 1; k < apart; k++)
			crowd_next(&crowd, &passed);
	}
	const bool good = crowd_draw(looks, count, path);
	free(looks);
	return good;
}

int main(int argc, char **argv)
{
	if (argc == 2 && strcmp(argv[1], "names") == 0) {
		for (uint32_t i = 0; i < DOES_END; i++) {
			if (crowd_does(i))
				printf("%u %s\n", i, crowd_does(i));
		}
		return 0;
	}
	const bool looks = argc == 5 && strcmp(argv[1], "look") == 0;
	const bool film = argc == 5 && strcmp(argv[1], "film") == 0;
	const bool one = argc == 5 && strcmp(argv[1], "one") == 0;
	if (!looks && !film && !one && argc != 4) {
		fprintf(stderr, "usage: crowd <seed> <count> <file> | crowd look|film <seed> <count> <picture.png> | crowd one <seed> <number> "
			"<picture.png> | crowd names\n");
		return 2;
	}
	const uint32_t seed = (uint32_t)strtoul(argv[argc - 3], NULL, 10);
	const uint32_t count = (uint32_t)strtoul(argv[argc - 2], NULL, 10);
	const char *const path = argv[argc - 1];
	const bool good = one ? look_at(seed, count, 1, 1, path) : looks ? look_at(seed, 0, count, APART, path)
		: film ? look_at(seed, 0, count, 1, path) : write_samples(seed, count, path);
	if (good)
		return 0;
	fprintf(stderr, "crowd: couldn't write %s\n", path);
	return 1;
}
