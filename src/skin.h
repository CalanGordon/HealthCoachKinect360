// The player in their own colours: gives the mirror (src/mirror.h) what the Kinect's colour picture has of them, once it is
// known how the two lenses lie to each other (src/align.h) and as long as there is light enough. No xsdk call in it.

#ifndef APP_SKIN_H
#define APP_SKIN_H

#include <stdbool.h>
#include <stdint.h>

#include "align.h"
#include "colour.h"
#include "mirror.h"
#include "outline.h"

typedef struct {
	Align align;
	// How the lens lies, as it is used now, and as it was last found; and whether it was found at all.
	ColourLens lens;
	ColourLens next;
	bool found;
	// How much of the colours is shown, 0 to 1; whether they are gone because there is too little light; and for how long a look
	// at the lens has been due, but the tracking late, seconds.
	float own;
	bool dark;
	float waited;
	// The player's mean brightness as the camera has it, and what it is multiplied by, 0 to 255 each and in 256ths.
	float mean;
	float gain;
	// Of each place: how many of the 25 about it are the player's; what kind of place it is; and the four dots it was seen in
	// last, not made brighter yet: 0x00RRGGBB.
	uint8_t theirs[OUTLINE_PLACES];
	uint8_t kind[OUTLINE_PLACES];
	uint32_t dots[OUTLINE_PLACES][4];
	// Each column's and row's place in the colour picture, sixteenths, and by how much something so far off lies farther left:
	// one for every 16 mm.
	int32_t across[DEPTH_COLUMNS];
	int32_t down[DEPTH_ROWS];
	int32_t nearer[512];
	ColourLens tables_of;
	bool tables;
} Skin;

void skin_start(Skin *skin);
// Gives `mirror`, which was just made of `outline`, the colours of a picture that was taken at about the same time, or of none
// if that is NULL, `passed` seconds after the last one. `late`: this picture has taken long already.
void skin_take(Skin *skin, const Outline *outline, const uint8_t *picture, float passed, bool late, Mirror *mirror);

#endif
