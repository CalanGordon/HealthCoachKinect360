#include "noises.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { STRIKE, STAMP, VOWEL, BURST, HISS };

static const float TAU = 6.28318531f;
// A living room of 45 cubic metres.
static const float ROOM = 45.0f;

float noises_roll(Noises *noises)
{
	uint32_t seed = noises->seed;
	seed ^= seed << 13;
	seed ^= seed >> 17;
	seed ^= seed << 5;
	noises->seed = seed;
	return (float)(seed >> 8) / 16777216.0f;
}

float noises_bell(Noises *noises)
{
	const float far = sqrtf(-2.0f * logf(1.0f - noises_roll(noises)));
	return far * cosf(TAU * noises_roll(noises));
}

static float either_way(Noises *noises)
{
	return noises_roll(noises) < 0.5f ? -1.0f : 1.0f;
}

static void tune_ring(NoisesRing *ring, float pitch, float rings)
{
	const float turn = TAU * pitch / NOISES_RATE;
	const float alpha = sinf(turn) / (2.0f * rings);
	ring->b0 = alpha / (1.0f + alpha);
	ring->a1 = -2.0f * cosf(turn) / (1.0f + alpha);
	ring->a2 = (1.0f - alpha) / (1.0f + alpha);
}

static float ring(NoisesRing *ring, float in)
{
	const float out = ring->b0 * in + ring->one;
	ring->one = -ring->a1 * out + ring->two;
	ring->two = -ring->b0 * in - ring->a2 * out;
	return out;
}

void noises_start(Noises *noises, uint32_t seed, float echoes, float away)
{
	memset(noises, 0, sizeof *noises);
	noises->seed = seed * 2654435761u + 1;
	noises->falls = expf(-6.908f / (echoes * NOISES_RATE));
	// As far from it as this, the room gives back as much as comes straight.
	const float even = 0.057f * sqrtf(ROOM / echoes);
	noises->comes_back = sqrtf(12.0f * away * away / (even * even) * 13.816f / (echoes * NOISES_RATE));
	tune_ring(&noises->floor, 110.0f, 1.2f);
}

static Noise *add(Noises *noises, double at, uint32_t kind)
{
	if (noises->count == NOISES_MOST || at < 0.0) {
		fputs("noises: too many of them, or one before the beginning\n", stderr);
		exit(2);
	}
	Noise *const noise = &noises->noise[noises->count++];
	*noise = (Noise){ .at = (uint32_t)(at * NOISES_RATE), .kind = kind };
	return noise;
}

void noises_strike(Noises *noises, double at, const NoisesBody *body, float strength)
{
	Noise *const noise = add(noises, at, STRIKE);
	const float how[8] = { body->pitch[0], body->rings[0], body->pitch[1], body->rings[1], body->share[0], body->share[1],
		body->share[2], strength };
	memcpy(noise->how, how, sizeof how);
}

void noises_stamp(Noises *noises, double at, float strength)
{
	add(noises, at, STAMP)->how[0] = strength;
}

void noises_vowel(Noises *noises, double at, float seconds, float pitch, const float mouth[2], float strength)
{
	Noise *const noise = add(noises, at, VOWEL);
	const float how[5] = { seconds, pitch, mouth[0], mouth[1], strength };
	memcpy(noise->how, how, sizeof how);
}

void noises_burst(Noises *noises, double at, float strength)
{
	add(noises, at, BURST)->how[0] = strength;
}

void noises_hiss(Noises *noises, double at, float seconds, float strength)
{
	Noise *const noise = add(noises, at, HISS);
	noise->how[0] = seconds;
	noise->how[1] = strength;
}

static int in_order(const void *one, const void *other)
{
	const Noise *const a = one;
	const Noise *const b = other;
	return a->at < b->at ? -1 : a->at > b->at;
}

void noises_ready(Noises *noises)
{
	qsort(noises->noise, noises->count, sizeof noises->noise[0], in_order);
}

static void put_ahead(Noises *noises, float *line, uint32_t ahead, float much)
{
	line[(noises->now + ahead) % NOISES_AHEAD] += much;
}

static void begin(Noises *noises, const Noise *noise)
{
	const float *const how = noise->how;
	switch (noise->kind) {
	case STRIKE:
		tune_ring(&noises->struck[0], how[0], how[1]);
		tune_ring(&noises->struck[1], how[2], how[3]);
		memcpy(noises->share, how + 4, sizeof noises->share);
		// Two hands don't meet all at once; and the walls nearby answer within 20 ms.
		for (uint32_t i = 0; i < 4; i++)
			put_ahead(noises, noises->stroke, i ? (uint32_t)(noises_roll(noises) * 48.0f) : 0,
				how[7] * (i ? 0.5f : 1.0f) * either_way(noises));
		for (uint32_t i = 0; i < 6; i++)
			put_ahead(noises, noises->stroke, (uint32_t)((1.0f + 19.0f * noises_roll(noises)) * 16.0f),
				how[7] * (0.25f + 0.4f * noises_roll(noises)) * either_way(noises));
		put_ahead(noises, noises->echo, 24, how[7] * noises->comes_back);
		break;
	case STAMP:
		put_ahead(noises, noises->stamp, 0, how[0] * either_way(noises));
		put_ahead(noises, noises->rumble, 24, how[0] * noises->comes_back);
		break;
	case VOWEL:
		noises->vowel = (uint32_t)(how[0] * NOISES_RATE);
		noises->vowel_gone = 0;
		noises->pitch = how[1];
		tune_ring(&noises->mouth[0], how[2], 6.0f);
		tune_ring(&noises->mouth[1], how[3], 8.0f);
		noises->voice = how[4];
		noises->wave = 0.0f;
		break;
	case BURST:
		noises->burst = how[0];
		break;
	default:
		noises->hiss = (uint32_t)(how[0] * NOISES_RATE);
		noises->hiss_gone = 0;
		noises->hiss_loud = how[1];
		break;
	}
}

static float taken(float *line, uint32_t now)
{
	const float much = line[now % NOISES_AHEAD];
	line[now % NOISES_AHEAD] = 0.0f;
	return much;
}

// The strokes, and an echo that is noise and dies away.
static float with_echo(Noises *noises, float *stroke, float *echo, float *echoing)
{
	float in = taken(stroke, noises->now);
	const float comes = taken(echo, noises->now);
	if (comes > 0.0f)
		*echoing = sqrtf(*echoing * *echoing + comes * comes);
	if (*echoing > 1e-5f) {
		in += *echoing * (noises_roll(noises) - 0.5f);
		*echoing *= noises->falls;
	}
	return in;
}

static float struck(Noises *noises)
{
	const float in = with_echo(noises, noises->stroke, noises->echo, &noises->echoing);
	return noises->share[0] * in + noises->share[1] * ring(&noises->struck[0], in) + noises->share[2] * ring(&noises->struck[1], in);
}

static float stamped(Noises *noises)
{
	return ring(&noises->floor, with_echo(noises, noises->stamp, noises->rumble, &noises->rumbling));
}

static float swell(uint32_t gone, uint32_t left, float in, float out)
{
	return fminf((float)gone / in, 1.0f) * fminf((float)left / out, 1.0f);
}

static float said(Noises *noises)
{
	float in = 0.0f;
	if (noises->vowel > 0) {
		noises->wave += noises->pitch / NOISES_RATE;
		const float loud = noises->voice * swell(++noises->vowel_gone, noises->vowel--, 240.0f, 640.0f);
		in = 0.15f * loud * (noises_roll(noises) - 0.5f);
		if (noises->wave >= 1.0f) {
			noises->wave -= 1.0f;
			in += 12.0f * loud;
		}
	}
	float out = ring(&noises->mouth[0], in) + 0.5f * ring(&noises->mouth[1], in) + 0.03f * in;
	if (noises->burst > 1e-4f) {
		out += 0.8f * noises->burst * (noises_roll(noises) - 0.5f);
		noises->burst *= 0.985f;
	}
	if (noises->hiss > 0) {
		const float now = noises_roll(noises) - 0.5f;
		out += 0.35f * noises->hiss_loud * swell(++noises->hiss_gone, noises->hiss--, 300.0f, 300.0f) * (now - noises->hiss_before);
		noises->hiss_before = now;
	}
	return out;
}

void noises_make(Noises *noises, float *samples, uint32_t count)
{
	for (uint32_t i = 0; i < count; i++) {
		while (noises->next < noises->count && noises->noise[noises->next].at <= noises->now)
			begin(noises, &noises->noise[noises->next++]);
		samples[i] = struck(noises) + stamped(noises) + said(noises);
		noises->now++;
	}
}
