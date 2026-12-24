#include "synth.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

enum { WAVE_SINE, WAVE_SOFT, WAVE_BRIGHT, WAVE_ORGAN, WAVE_NOISE, WAVE_HISS, WAVES };
enum { BUS_SOUND, BUS_BEAT, BUS_TONE, BUSES };
enum { STEPS = 16, BARS = 4, NEVER = 0xFFFFFFFF };

static float waves[WAVES][SYNTH_WAVE];

static float sum_of(uint32_t at, const float *parts, uint32_t count)
{
	float value = 0.0f;
	for (uint32_t i = 0; i < count; i++)
		value += parts[i] * sinf(6.28318531f * (float)(i + 1) * (float)at / SYNTH_WAVE);
	return value;
}

static float noise(uint32_t *seed)
{
	*seed = *seed * 1664525u + 1013904223u;
	return (float)(int32_t)*seed / 2147483648.0f;
}

static void make_waves(void)
{
	// How strong each of a wave's overtones is, from its own pitch up.
	static const float soft[] = { 0.90f, 0.0f, 0.10f, 0.0f, 0.035f };
	static const float bright[] = { 0.62f, 0.31f, 0.20f, 0.13f, 0.09f, 0.06f, 0.04f, 0.03f };
	static const float organ[] = { 0.55f, 0.28f, 0.0f, 0.12f, 0.0f, 0.05f };
	uint32_t seed = 7;
	float before = 0.0f;
	for (uint32_t i = 0; i < SYNTH_WAVE; i++) {
		waves[WAVE_SINE][i] = sinf(6.28318531f * (float)i / SYNTH_WAVE);
		waves[WAVE_SOFT][i] = sum_of(i, soft, sizeof soft / sizeof soft[0]);
		waves[WAVE_BRIGHT][i] = sum_of(i, bright, sizeof bright / sizeof bright[0]);
		waves[WAVE_ORGAN][i] = sum_of(i, organ, sizeof organ / sizeof organ[0]);
		const float now = noise(&seed);
		waves[WAVE_NOISE][i] = now * 0.8f;
		// What changes from one sample to the next: the high end alone.
		waves[WAVE_HISS][i] = (now - before) * 0.5f;
		before = now;
	}
}

void synth_start(Synth *synth)
{
	memset(synth, 0, sizeof *synth);
	synth->seed = 1;
	synth->duck_at = NEVER;
	synth_levels(synth, 2, 2);
	synth->to_master = 1.0f;
	make_waves();
}

typedef struct {
	uint8_t wave;
	uint8_t bus;
	float pitch;
	// Seconds.
	float wait;
	float hold;
	float rise;
	float fall;
	float level;
	// -1 left to 1 right.
	float pan;
	float echo;
	float sweep;
	float sweep_seconds;
} Tone;

// The share of the way to go that is left after each sample, for a change that is mostly over in so many seconds.
static float rate(float seconds)
{
	return seconds <= 0.0f ? 1.0f : 1.0f - expf(-3.0f / (seconds * SYNTH_RATE));
}

static void add_note(Synth *synth, const Tone *tone, uint32_t offset)
{
	// A free place, or the faintest note's.
	Note *note = &synth->notes[0];
	for (uint32_t i = 0; i < SYNTH_NOTES; i++) {
		Note *const at = &synth->notes[i];
		if (!at->on) {
			note = at;
			break;
		}
		if (at->wait == 0 && at->hold == 0 && at->envelope < note->envelope)
			note = at;
	}
	// Noise is read at its own pace, so its pitch is only how coarse it is.
	const float step = tone->pitch / SYNTH_RATE * 4294967296.0f;
	*note = (Note){ .on = true,
		.wave = tone->wave,
		.bus = tone->bus,
		.wait = offset + (uint32_t)(tone->wait * SYNTH_RATE),
		.hold = (uint32_t)(tone->hold * SYNTH_RATE) + 1,
		.phase = tone->wave >= WAVE_NOISE ? synth->seed : 0,
		.step = (uint32_t)step,
		.sweep = tone->sweep,
		.sweep_fall = tone->sweep_seconds > 0.0f ? expf(-3.0f * 16.0f / (tone->sweep_seconds * SYNTH_RATE)) : 0.0f,
		.rise = rate(tone->rise),
		.fall = rate(tone->fall),
		.left = tone->level * sqrtf(0.5f - 0.5f * tone->pan) * 1.414f,
		.right = tone->level * sqrtf(0.5f + 0.5f * tone->pan) * 1.414f,
		.echo = tone->level * tone->echo };
	(void)noise(&synth->seed);
}

static float pitch_of(int key)
{
	return 440.0f * powf(2.0f, (float)(key - 69) / 12.0f);
}

static void bell(Synth *synth, int key, float wait, float level, float fall)
{
	add_note(synth, &(Tone){ .wave = WAVE_SOFT, .bus = BUS_SOUND, .pitch = pitch_of(key), .wait = wait, .hold = 0.02f,
		.rise = 0.004f, .fall = fall, .level = level, .echo = 0.35f }, 0);
	add_note(synth, &(Tone){ .wave = WAVE_SINE, .bus = BUS_SOUND, .pitch = pitch_of(key) * 2.76f, .wait = wait,
		.hold = 0.0f, .rise = 0.002f, .fall = fall * 0.35f, .level = level * 0.22f, .echo = 0.2f }, 0);
}

static void blip(Synth *synth, int key, float wait, float level, float hold)
{
	add_note(synth, &(Tone){ .wave = WAVE_SOFT, .bus = BUS_SOUND, .pitch = pitch_of(key), .wait = wait, .hold = hold,
		.rise = 0.004f, .fall = 0.07f, .level = level, .echo = 0.08f }, 0);
}

static void thump(Synth *synth, uint8_t bus, uint32_t offset, float level, float pitch, float fall)
{
	add_note(synth, &(Tone){ .wave = WAVE_SINE, .bus = bus, .pitch = pitch, .hold = 0.02f, .rise = 0.002f, .fall = fall,
		.level = level, .sweep = 2.4f, .sweep_seconds = 0.07f }, offset);
}

void synth_play(Synth *synth, Sound sound)
{
	switch (sound) {
	case SOUND_MOVE:
		blip(synth, 81, 0.0f, 0.17f, 0.005f);
		break;
	case SOUND_PICK:
		blip(synth, 76, 0.0f, 0.18f, 0.02f);
		blip(synth, 83, 0.07f, 0.20f, 0.03f);
		break;
	case SOUND_BACK:
		blip(synth, 76, 0.0f, 0.14f, 0.02f);
		blip(synth, 69, 0.07f, 0.14f, 0.03f);
		break;
	case SOUND_COUNT:
		blip(synth, 81, 0.0f, 0.34f, 0.07f);
		break;
	case SOUND_GO:
		blip(synth, 88, 0.0f, 0.32f, 0.26f);
		blip(synth, 93, 0.0f, 0.22f, 0.26f);
		thump(synth, BUS_SOUND, 0, 0.45f, 55.0f, 0.25f);
		break;
	case SOUND_REST:
		bell(synth, 76, 0.0f, 0.26f, 0.9f);
		bell(synth, 69, 0.16f, 0.26f, 1.2f);
		break;
	case SOUND_HALF:
		bell(synth, 81, 0.0f, 0.24f, 1.0f);
		break;
	case SOUND_TEN:
		blip(synth, 84, 0.0f, 0.22f, 0.03f);
		blip(synth, 84, 0.13f, 0.22f, 0.03f);
		break;
	case SOUND_DONE:
		bell(synth, 72, 0.0f, 0.26f, 1.2f);
		bell(synth, 76, 0.13f, 0.26f, 1.2f);
		bell(synth, 79, 0.26f, 0.26f, 1.2f);
		bell(synth, 84, 0.39f, 0.30f, 2.0f);
		bell(synth, 79, 0.39f, 0.16f, 2.0f);
		break;
	case SOUND_TAP:
		thump(synth, BUS_SOUND, 0, 0.55f, 62.0f, 0.14f);
		break;
	case SOUND_THUD:
		thump(synth, BUS_SOUND, 0, 0.45f, 180.0f, 0.10f);
		break;
	default:
		break;
	}
}

void synth_music(Synth *synth, Music music, bool resting)
{
	synth->wanted = music;
	synth->resting = resting;
}

void synth_listen(Synth *synth, bool on)
{
	synth->listening = on;
}

void synth_hush(Synth *synth)
{
	synth->to_master = 0.0f;
}

void synth_levels(Synth *synth, uint32_t music, uint32_t sounds)
{
	static const float levels[] = { 0.0f, 0.38f, 0.68f, 1.0f };
	synth->music_level = levels[music > 3 ? 3 : music];
	synth->sound_level = levels[sounds > 3 ? 3 : sounds];
}

typedef struct {
	float beats_a_minute;
	// Each bar's chord, from its lowest note, and its bass, as keys of a piano.
	int chords[BARS][4];
	int bass[BARS];
	// A letter a step, sixteen to a bar: the kick, the clap, the hats, soft and loud, the bass, and which note of the
	// chord the plucked part plays.
	const char *kick, *clap, *hat, *low, *pluck;
	float pad;
} Tune;

static const Tune tunes[MUSICS] = {
	[MUSIC_CALM] = { 64.0f, { { 60, 64, 67, 71 }, { 57, 60, 64, 67 }, { 53, 57, 60, 64 }, { 55, 59, 62, 64 } },
		{ 36, 33, 29, 31 }, "................", "................", "................", "x...............",
		"..1.....3..2....", 0.115f },
	[MUSIC_EASY] = { 102.0f, { { 60, 64, 67, 71 }, { 57, 60, 64, 67 }, { 53, 57, 60, 64 }, { 55, 59, 62, 67 } },
		{ 36, 33, 29, 31 }, "x.....x...x.....", "....x.......x...", "s.s.s.s.s.s.s.s.", "x..x..x...x...x.",
		"..2...1...3...0.", 0.070f },
	[MUSIC_DRIVE] = { 124.0f, { { 57, 60, 64, 69 }, { 53, 57, 60, 65 }, { 55, 60, 64, 67 }, { 55, 59, 62, 67 } },
		{ 33, 29, 36, 31 }, "x...x...x...x...", "....x.......x...", "s.xss.xss.xss.xs", "..xs..xs..xs..xs",
		"0.1.2.1.3.2.1.2.", 0.062f },
};

static void play_step(Synth *synth, const Tune *tune, uint32_t offset)
{
	const uint32_t at = synth->step;
	const int *const chord = tune->chords[synth->bar % BARS];
	const float beat = 60.0f / tune->beats_a_minute;
	const bool calm = synth->playing == MUSIC_CALM;
	if (at == 0) {
		for (int i = 0; i < 4; i++) {
			// Two of each, a little apart in pitch and place.
			for (int twin = 0; twin < 2; twin++)
				add_note(synth, &(Tone){ .wave = calm ? WAVE_SOFT : WAVE_ORGAN, .bus = BUS_TONE,
					.pitch = pitch_of(chord[i]) * (twin ? 1.0022f : 0.9982f), .hold = beat * 3.6f,
					.rise = calm ? 1.6f : 0.35f, .fall = calm ? 2.2f : 0.5f, .level = tune->pad * 0.5f,
					.pan = twin ? 0.7f : -0.7f, .echo = 0.25f }, offset);
		}
	}
	const float beat_level = synth->beat_gain;
	if (tune->kick[at] == 'x' && beat_level > 0.02f) {
		thump(synth, BUS_BEAT, offset, 0.62f * beat_level, 47.0f, 0.26f);
		synth->duck_at = offset;
	}
	if (tune->clap[at] == 'x' && beat_level > 0.02f && !synth->listening) {
		add_note(synth, &(Tone){ .wave = WAVE_NOISE, .bus = BUS_BEAT, .pitch = 7.0f, .hold = 0.012f, .rise = 0.001f,
			.fall = 0.13f, .level = 0.13f * beat_level, .echo = 0.15f }, offset);
	}
	if (tune->hat[at] != '.') {
		const float level = (tune->hat[at] == 'x' ? 0.095f : 0.038f) * (0.35f + 0.65f * beat_level);
		add_note(synth, &(Tone){ .wave = WAVE_HISS, .bus = BUS_BEAT, .pitch = 11.7f, .hold = 0.002f, .rise = 0.001f,
			.fall = tune->hat[at] == 'x' ? 0.075f : 0.03f, .level = level, .pan = 0.25f }, offset);
	}
	if (tune->low[at] != '.' && (beat_level > 0.02f || calm)) {
		const float level = (tune->low[at] == 'x' ? 0.23f : 0.15f) * (calm ? 0.55f : beat_level);
		add_note(synth, &(Tone){ .wave = calm ? WAVE_SINE : WAVE_BRIGHT, .bus = BUS_TONE,
			.pitch = pitch_of(tune->bass[synth->bar % BARS]), .hold = calm ? beat * 3.0f : beat * 0.16f,
			.rise = calm ? 0.5f : 0.004f, .fall = calm ? 1.2f : 0.10f, .level = level }, offset);
	}
	if (tune->pluck[at] != '.') {
		const int key = chord[tune->pluck[at] - '0'] + 12;
		add_note(synth, &(Tone){ .wave = calm ? WAVE_SOFT : WAVE_BRIGHT, .bus = BUS_TONE, .pitch = pitch_of(key),
			.hold = 0.01f, .rise = calm ? 0.012f : 0.003f, .fall = calm ? 1.4f : 0.22f, .level = calm ? 0.055f : 0.045f,
			.pan = at % 4 < 2 ? -0.4f : 0.4f, .echo = 0.7f }, offset);
	}
}

// Plays the steps that fall into the next samples.
static void sequence(Synth *synth, uint32_t samples)
{
	if (synth->playing != synth->wanted && (synth->playing == MUSIC_NONE || synth->music_gain < 0.02f)) {
		synth->playing = synth->wanted;
		synth->bar = 0;
		synth->step = 0;
		synth->until_step = 0.0;
		synth->beat_gain = synth->resting ? 0.0f : 1.0f;
	}
	if (synth->playing == MUSIC_NONE)
		return;
	const Tune *const tune = &tunes[synth->playing];
	const double length = 60.0 / tune->beats_a_minute / 4.0 * SYNTH_RATE;
	while (synth->until_step < samples) {
		// The beat leaves and comes back at a bar's start or half.
		if (synth->step % 8 == 0)
			synth->beat_gain = synth->resting ? 0.0f : 1.0f;
		play_step(synth, tune, (uint32_t)synth->until_step);
		synth->until_step += length;
		if (++synth->step == STEPS) {
			synth->step = 0;
			synth->bar++;
		}
	}
	synth->until_step -= samples;
}

static void render(Note *note, float *left, float *right, float *echo, uint32_t samples)
{
	const float *const wave = waves[note->wave];
	uint32_t at = 0;
	while (at < samples && note->on) {
		if (note->wait >= samples - at) {
			note->wait -= samples - at;
			return;
		}
		at += note->wait;
		note->wait = 0;
		// Sixteen samples at one pitch, or what is left.
		uint32_t run = samples - at < 16 ? samples - at : 16;
		if (note->hold > 0 && note->hold < run)
			run = note->hold;
		uint32_t step = note->step;
		if (note->sweep > 0.001f) {
			step += (uint32_t)((float)note->step * note->sweep);
			note->sweep *= note->sweep_fall;
		}
		const float target = note->hold > 0 ? 1.0f : 0.0f;
		const float toward = note->hold > 0 ? note->rise : note->fall;
		float envelope = note->envelope;
		uint32_t phase = note->phase;
		for (uint32_t i = at; i < at + run; i++) {
			envelope += (target - envelope) * toward;
			const float value = wave[phase >> 20] * envelope;
			phase += step;
			left[i] += value * note->left;
			right[i] += value * note->right;
			echo[i] += value * note->echo;
		}
		note->phase = phase;
		note->envelope = envelope;
		note->hold -= note->hold > 0 ? run : 0;
		if (note->hold == 0 && envelope < 0.0004f)
			note->on = false;
		at += run;
	}
}

// Rounds off what would go past 1.
static float rounded(float value)
{
	if (value >= 1.0f)
		return 1.0f;
	if (value <= -1.0f)
		return -1.0f;
	return 1.5f * value - 0.5f * value * value * value;
}

void synth_fill(Synth *synth, float *left, float *right, uint32_t samples)
{
	static float bus_left[BUSES][SYNTH_BLOCK];
	static float bus_right[BUSES][SYNTH_BLOCK];
	static float send[SYNTH_BLOCK];
	if (samples > SYNTH_BLOCK)
		samples = SYNTH_BLOCK;
	memset(bus_left, 0, sizeof bus_left);
	memset(bus_right, 0, sizeof bus_right);
	memset(send, 0, sizeof send);
	synth->duck_at = NEVER;
	sequence(synth, samples);
	static float echo[BUSES][SYNTH_BLOCK];
	memset(echo, 0, sizeof echo);
	for (uint32_t i = 0; i < SYNTH_NOTES; i++) {
		Note *const note = &synth->notes[i];
		if (note->on)
			render(note, bus_left[note->bus], bus_right[note->bus], echo[note->bus], samples);
	}
	const float wanted = synth->playing == synth->wanted ? synth->music_level : 0.0f;
	const float duck_fall = 1.0f - rate(0.24f);
	for (uint32_t i = 0; i < samples; i++) {
		if (i == synth->duck_at)
			synth->duck = 1.0f;
		const float give_way = 1.0f - 0.55f * synth->duck;
		synth->duck *= duck_fall;
		// Faded in and out in about half a second.
		synth->music_gain += (wanted - synth->music_gain) * 0.00012f;
		const float music = synth->music_gain;
		const float tone = music * give_way;
		const float sound = synth->sound_level;
		send[i] = echo[BUS_SOUND][i] * sound + echo[BUS_BEAT][i] * music + echo[BUS_TONE][i] * tone;
		const float back_left = synth->echo_left[synth->echo_at];
		const float back_right = synth->echo_right[synth->echo_at];
		synth->damp_left += (back_left - synth->damp_left) * 0.38f;
		synth->damp_right += (back_right - synth->damp_right) * 0.38f;
		// Each side's echo comes back on the other.
		synth->echo_left[synth->echo_at] = send[i] + synth->damp_right * 0.46f;
		synth->echo_right[synth->echo_at] = synth->damp_left * 0.86f;
		synth->echo_at = synth->echo_at + 1 == SYNTH_ECHO ? 0 : synth->echo_at + 1;
		synth->master += (synth->to_master - synth->master) * 0.0014f;
		const float all = 0.80f * synth->master;
		left[i] = rounded((bus_left[BUS_SOUND][i] * sound + bus_left[BUS_BEAT][i] * music + bus_left[BUS_TONE][i] * tone +
			back_left * 0.55f) * all);
		right[i] = rounded((bus_right[BUS_SOUND][i] * sound + bus_right[BUS_BEAT][i] * music + bus_right[BUS_TONE][i] * tone +
			back_right * 0.55f) * all);
	}
	// What has all but died away is silence: numbers too small to hold are slow to reckon with.
	if (fabsf(synth->damp_left) < 1e-12f)
		synth->damp_left = 0.0f;
	if (fabsf(synth->damp_right) < 1e-12f)
		synth->damp_right = 0.0f;
}
