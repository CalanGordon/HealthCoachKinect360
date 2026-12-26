// Chance that comes out the same for the same seed on every machine, for whoever makes things up in tools/.

#ifndef TOOLS_DICE_H
#define TOOLS_DICE_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
	uint64_t state;
} Dice;

// Steele, Lea and Flood, "Fast Splittable Pseudorandom Number Generators", 2014.
static inline uint32_t dice_roll(Dice *dice)
{
	dice->state += 0x9E3779B97F4A7C15u;
	uint64_t mixed = dice->state;
	mixed = (mixed ^ mixed >> 30) * 0xBF58476D1CE4E5B9u;
	mixed = (mixed ^ mixed >> 27) * 0x94D049BB133111EBu;
	return (uint32_t)((mixed ^ mixed >> 31) >> 32);
}

// The dice for the `number`th thing of a seed's: each has some of its own, however many of the others are made.
static inline Dice dice_for(uint32_t seed, uint32_t number)
{
	Dice dice = { ((uint64_t)seed << 32 | number) * 0xD6E8FEB86659FD93u };
	(void)dice_roll(&dice);
	return dice;
}

// 0 to 1, all as likely.
static inline float dice_even(Dice *dice)
{
	return (float)(dice_roll(dice) >> 8) / 16777216.0f;
}

static inline float dice_between(Dice *dice, float low, float high)
{
	return low + (high - low) * dice_even(dice);
}

// About 0, by 1 as a rule and never by more than 3.5.
static inline float dice_bell(Dice *dice)
{
	const float two = dice_even(dice) + dice_even(dice);
	return (two + dice_even(dice) + dice_even(dice) - 2.0f) * 1.7320508f;
}

// About the middle of the two, and never beyond them.
static inline float dice_about(Dice *dice, float low, float high)
{
	return low + (high - low) * 0.25f * (dice_even(dice) + dice_even(dice) + dice_even(dice) + dice_even(dice));
}

static inline bool dice_chance(Dice *dice, float share)
{
	return dice_even(dice) < share;
}

static inline uint32_t dice_one_of(Dice *dice, uint32_t count)
{
	return (uint32_t)((uint64_t)dice_roll(dice) * count >> 32);
}

// One of so many, each as likely as its share says.
static inline uint32_t dice_by_share(Dice *dice, const float *share, uint32_t count)
{
	float all = 0.0f;
	for (uint32_t i = 0; i < count; i++)
		all += share[i];
	float left = dice_even(dice) * all;
	for (uint32_t i = 0; i + 1 < count; i++) {
		left -= share[i];
		if (left < 0.0f)
			return i;
	}
	return count - 1;
}

#endif
