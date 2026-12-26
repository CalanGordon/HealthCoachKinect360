// A small net of sums that has learnt something from a great many examples (tools/learn.py): its file is read here and gone through
// four numbers at a time (src/four.h), as fast as the console can. What it is shown and what it says is src/think.c's business. No
// xsdk call in it.
//
// The file, all numbers with their highest byte first: "GLN1"; the bytes of the whole file and the count of its layers, 32 bits each;
// and then for each layer
//   its kind (1 a convolution, 2 one of each plane by itself, 3 a full layer), the size of its kernel (1, 3 or 5; 1 if full), its step
//   (1 or 2) and what comes after it (0 nothing; 1 what is less than 0 becomes 0), 8 bits each;
//   planes in and out, or numbers if it is full, and cells wide in and out, 1 if full, 16 bits each; it is always as high as wide;
//   for each plane out what a weight's step is worth, and then for each what is added at the end, floats of 32 bits;
//   the weights, 8 bits each with a sign, filled up with 0 to whole 32 bits: [out][row][column][in] of the first kind,
//   [plane][row][column] of the second, [out][in] of the third.
// Beyond a picture's edge everything is 0: the cell out at i looks at those in from step * i - size / 2 to step * i + size / 2.

#ifndef APP_NET_H
#define APP_NET_H

#include <stddef.h>
#include <stdint.h>

enum {
	NET_LAYERS = 16,
	NET_WEIGHTS = 600000,
	NET_PLANES = 256,
	NET_WIDE = 64,
};

// What a net must be made for: pictures of so many planes and so many cells wide and high, a multiple of 4; so many numbers more, which
// its first full layer gets after the last picture's cells ([row][column][plane]); and so many numbers to say.
typedef struct {
	uint32_t planes, wide, extras, says;
} NetShape;

// Reads a net's file, in place of the one before. Returns NULL if it is as it must be; or else what is wrong with it, and there is none.
const char *net_open(const uint8_t *file, size_t bytes, const NetShape *shape);
// Runs it: `planes` holds one plane of the picture after the other. Both must lie on 16 bytes. `says` gets as many numbers as were asked
// for. Only one thread may do so at a time.
void net_run(const float *planes, const float *extras, float *says);
// How many multiply-adds that takes, if nothing is 0.
uint32_t net_sums(void);
// How long each layer took the last time, microseconds. Returns how many there are.
uint32_t net_times(uint32_t us[NET_LAYERS]);

#endif
