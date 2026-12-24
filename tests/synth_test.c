// Listens to the synthesiser by numbers, on GitHub's machine: nothing too loud, nothing broken, silence where there
// should be some, no step that would click, and the loudness of each kind of music and sound.

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "../src/put.h"
#include "../src/synth.h"

static unsigned passed;
static unsigned failed;
static Synth synth;

static void check(bool good, const char *what)
{
	if (good) {
		passed++;
		return;
	}
	failed++;
	printf("FAIL: %s\n", what);
}

typedef struct {
	float peak;
	float rms;
	float step;
	float middle;
	bool sound;
} Heard;

static Heard listen(double seconds)
{
	Heard heard = { .sound = true };
	double square = 0.0;
	double sum = 0.0;
	uint32_t count = 0;
	static float left[SYNTH_BLOCK];
	static float right[SYNTH_BLOCK];
	static float before;
	for (uint32_t block = 0; block < (uint32_t)(seconds * SYNTH_RATE / SYNTH_BLOCK); block++) {
		synth_fill(&synth, left, right, SYNTH_BLOCK);
		for (uint32_t i = 0; i < SYNTH_BLOCK; i++) {
			heard.sound = heard.sound && isfinite(left[i]) && isfinite(right[i]);
			heard.peak = fmaxf(heard.peak, fmaxf(fabsf(left[i]), fabsf(right[i])));
			heard.step = fmaxf(heard.step, fabsf(left[i] - before));
			before = left[i];
			square += (double)left[i] * left[i] + (double)right[i] * right[i];
			sum += left[i];
			count++;
		}
	}
	heard.rms = (float)sqrt(square / (2.0 * count));
	heard.middle = (float)(sum / count);
	return heard;
}

static double decibels(float value)
{
	return 20.0 * log10(value > 1e-9f ? (double)value : 1e-9);
}

static void report(const char *what, const Heard *heard)
{
	printf("%-28s loudness %6.1f dB, peak %5.2f, steepest step %.3f\n", what, decibels(heard->rms), (double)heard->peak,
		(double)heard->step);
}

int main(void)
{
	static const char *const musics[MUSICS] = { "none", "calm", "easy", "drive" };
	static const char *const sounds[SOUNDS] = { "none", "move", "pick", "back", "count", "go", "rest", "half", "ten", "done",
		"tap", "thud" };
	char what[96];
	synth_start(&synth);
	Heard heard = listen(1.0);
	check(heard.sound && heard.peak < 1e-6f, "silence before anything is asked for");
	for (int music = MUSIC_CALM; music < MUSICS; music++) {
		for (int resting = 0; resting < 2; resting++) {
			synth_start(&synth);
			synth_music(&synth, (Music)music, resting);
			(void)listen(2.0);
			heard = listen(16.0);
			(void)put(what, sizeof what, "%s%s", musics[music], resting ? ", resting" : "");
			report(what, &heard);
			check(heard.sound && heard.peak < 0.98f, "music stays below the top");
			check(decibels(heard.rms) > -36.0 && decibels(heard.rms) < -14.0, "music is neither lost nor deafening");
			check(fabsf(heard.middle) < 0.01f, "music stands about the middle");
		}
		// A sound over it, at its loudest.
		synth_levels(&synth, 3, 3);
		for (int i = 0; i < 8; i++) {
			synth_play(&synth, SOUND_GO);
			synth_play(&synth, SOUND_DONE);
			heard = listen(0.3);
			check(heard.sound && heard.peak <= 1.0f, "all at once still fits");
		}
		synth_music(&synth, MUSIC_NONE, false);
		(void)listen(6.0);
		heard = listen(1.0);
		(void)put(what, sizeof what, "%s music ends in silence, not at %.1f dB", musics[music], decibels(heard.rms));
		check(heard.peak < 0.002f, what);
	}
	for (int sound = SOUND_NONE + 1; sound < SOUNDS; sound++) {
		synth_start(&synth);
		(void)listen(0.2);
		synth_play(&synth, (Sound)sound);
		heard = listen(0.5);
		report(sounds[sound], &heard);
		(void)put(what, sizeof what, "%s is heard: peak %.2f, steepest step %.2f", sounds[sound], (double)heard.peak,
			(double)heard.step);
		check(heard.sound && heard.peak > 0.04f && heard.peak < 0.98f && heard.step < 0.30f, what);
	}
	// Without its clap the driving music is still about as loud, but not the same.
	Heard with[2];
	for (int listening = 0; listening < 2; listening++) {
		synth_start(&synth);
		synth_listen(&synth, listening);
		synth_music(&synth, MUSIC_DRIVE, false);
		(void)listen(2.0);
		with[listening] = listen(16.0);
	}
	const double less = decibels(with[0].rms) - decibels(with[1].rms);
	(void)put(what, sizeof what, "music without its clap is %.2f dB softer", less);
	printf("%s\n", what);
	check(less > 0.0 && less < 1.0, what);
	// Changing from one music to another, and the end of it all.
	synth_start(&synth);
	synth_music(&synth, MUSIC_DRIVE, false);
	(void)listen(3.0);
	synth_music(&synth, MUSIC_CALM, false);
	heard = listen(4.0);
	check(heard.sound && synth.playing == MUSIC_CALM, "one music gives way to another");
	synth_hush(&synth);
	(void)listen(0.12);
	heard = listen(0.1);
	check(heard.peak < 0.01f, "a hush is quick");
	// How long a second of it takes this machine.
	synth_start(&synth);
	synth_music(&synth, MUSIC_DRIVE, false);
	const clock_t before = clock();
	(void)listen(20.0);
	printf("20 s of it took %.0f ms here\n", 1000.0 * (double)(clock() - before) / CLOCKS_PER_SEC);
	printf("%u passed, %u failed\n", passed, failed);
	return failed != 0;
}
