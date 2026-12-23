// Draws the exercises and the screens into pictures, on GitHub's machine, which publishes them beside the build
// (mac/previews.sh fetches them):
//   preview <folder>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#include "../src/draw.h"
#include "../src/figure.h"
#include "../src/font.h"
#include "../src/font_data.h"
#include "../src/moves.h"
#include "../src/put.h"
#include "picture.h"

static DrawList list;
static Picture picture;
static const char *folder;

static void save(const char *name)
{
	char path[256];
	(void)put(path, sizeof path, "%s/%s.png", folder, name);
	if (!stbi_write_png(path, DRAW_WIDTH, DRAW_HEIGHT, 3, picture.pixels, DRAW_WIDTH * 3)) {
		fprintf(stderr, "preview: couldn't write %s\n", path);
		exit(1);
	}
	if (list.dropped) {
		fprintf(stderr, "preview: %s dropped %u triangles\n", name, (unsigned)list.dropped);
		exit(1);
	}
	printf("%s: %u corners, %u letters, %u commands\n", name, (unsigned)list.corner_count, (unsigned)list.letter_count,
		(unsigned)list.command_count);
}

// Six moves to a picture, each at four times of its round.
static void gallery(void)
{
	enum { ACROSS = 2, DOWN = 3, TIMES = 4 };
	static const Look look = { 0xFFE8B793, 0xFF35C6A0, 0xFF33415C, 0xFFF2F5F9, 0xFF3A2A25 };
	uint32_t page = 0;
	uint32_t cell = 0;
	for (int id = MOVE_NONE + 1; id < MOVES; id++) {
		if (cell == 0) {
			picture_clear(&picture, 0xFF1A2233);
			page++;
		}
		const Move *const move = move_get((MoveId)id);
		const float left = (float)(cell % ACROSS) * DRAW_WIDTH / ACROSS;
		const float top = (float)(cell / ACROSS) * DRAW_HEIGHT / DOWN;
		draw_start(&list);
		draw_rect(&list, left + 4, top + 4, DRAW_WIDTH / ACROSS - 8, DRAW_HEIGHT / DOWN - 8, 0xFF243049, 0xFF1F293D);
		(void)draw_text(&list, FONT_SMALL, left + 16, top + 26, DRAW_LEFT, 0xFFFFFFFF, move->name);
		for (uint32_t time = 0; time < TIMES; time++) {
			Pose pose;
			move_pose((MoveId)id, 0.02f + (float)time * (move->reps == 2 || move->seconds > 8.0f ? 0.25f : 0.155f), RIGHT, &pose);
			const View view = move_view((MoveId)id, RIGHT, left + 84.0f + (float)time * 157.0f, top + 206.0f, 92.0f);
			if (time == 0)
				move_scene(&list, (MoveId)id, &view, 0xFF35C6A0);
			figure_draw(&list, &pose, &view, &look);
		}
		picture_draw(&picture, &list);
		cell = (cell + 1) % (ACROSS * DOWN);
		if (cell == 0 || id + 1 == MOVES) {
			char name[32];
			(void)put(name, sizeof name, "moves-%u", (unsigned)page);
			save(name);
		}
	}
}

int main(int argc, char **argv)
{
	if (argc != 2) {
		fprintf(stderr, "usage: preview <folder>\n");
		return 1;
	}
	folder = argv[1];
	if (!font_open(font_data, font_data_bytes())) {
		fprintf(stderr, "preview: the lettering doesn't read\n");
		return 1;
	}
	gallery();
	return 0;
}
