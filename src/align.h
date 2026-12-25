// Finds how the Kinect's colour lens lies to its depth camera's, which differs from sensor to sensor by as much as a hand is
// wide on the player: where the player's outline has come or gone since an earlier look, the colour picture has changed as
// well, and just beside it hasn't. No xsdk call in it.

#ifndef APP_ALIGN_H
#define APP_ALIGN_H

#include <stdbool.h>
#include <stdint.h>

#include "colour.h"
#include "outline.h"

enum {
	// A look has a cell for every four by four places of the colour picture.
	ALIGN_COLUMNS = COLOUR_WIDTH / 4,
	ALIGN_ROWS = COLOUR_HEIGHT / 4,
	ALIGN_CELLS = ALIGN_COLUMNS * ALIGN_ROWS,
	// The shifts that are tried, in cells from the usual lens's: so many each way.
	ALIGN_REACH = 6,
	ALIGN_SHIFTS = 2 * ALIGN_REACH + 1,
};

typedef struct {
	uint8_t part[3];
} AlignCell;

typedef struct {
	// The look that the next one is held against, and who was where in it: 1 for the player's places, and how far off,
	// millimetres.
	bool kept;
	AlignCell cells[ALIGN_CELLS];
	uint8_t player[OUTLINE_PLACES];
	uint16_t mm[OUTLINE_PLACES];
	// How many pictures there have been since the last look, and how many looks that said something.
	uint32_t waited;
	uint32_t looks;
	// How well what has changed in the colours is where the player has moved: of the usual lens and of a mirrored one, for each
	// shift down and aside; the sums of all looks, an older one counting less; and the most that they could have come to.
	float scores[2][ALIGN_SHIFTS][ALIGN_SHIFTS];
	float weight;
	// The same, but that a shift is worth less the farther it is from the usual lens's.
	float worth[2][ALIGN_SHIFTS][ALIGN_SHIFTS];
	// The shift that was the best of the last look, and how many times in a row it has been.
	uint32_t mirrored, down, aside;
	uint32_t in_row;
	// Whether the last look that said something told how the lens lies.
	bool told;
	// How much the two places of each of a square's diagonals differ, of which the two greens do the least; and whether those are
	// on the other one than src/colour.h has them.
	float unlike[2];
	bool swapped;
	// Room for a look: its cells, and what each says of whether it has changed.
	AlignCell now[ALIGN_CELLS];
	int8_t says[ALIGN_CELLS];
} Align;

void align_start(Align *align);
// Takes a colour picture and the depth picture that `outline` took at about the same time. True if it tells how the lens lies:
// then it is in `lens`. It is to be asked with every picture and looks at some of them.
bool align_look(Align *align, const Outline *outline, const uint8_t picture[COLOUR_BYTES], ColourLens *lens);
// Whether it will look at the next picture; any other needn't be there.
bool align_wants(const Align *align);
// Whether the greens lie on the other diagonal of each square than src/colour.h has it.
bool align_swapped(const Align *align);
// How the lens most likely lies by all looks so far, however little that is to be relied on; false if it can't be told.
bool align_best(const Align *align, ColourLens *lens);
// By how much the best shift beats all that are farther off than a hand's width, and all of a lens that is mirrored the other
// way: 2 is the most that is possible; 0 if nothing is known yet.
float align_margin(const Align *align);
float align_mirror_margin(const Align *align);

#endif
