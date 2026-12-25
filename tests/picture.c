#include "picture.h"

#include <math.h>

#include "../src/font.h"

enum { FINE = 256 };

void picture_clear(Picture *picture, uint32_t argb)
{
	for (int y = 0; y < DRAW_HEIGHT; y++) {
		for (int x = 0; x < DRAW_WIDTH; x++) {
			picture->pixels[y][x][0] = (uint8_t)(argb >> 16);
			picture->pixels[y][x][1] = (uint8_t)(argb >> 8);
			picture->pixels[y][x][2] = (uint8_t)argb;
		}
	}
}

static void blend_part(uint8_t *part, float value, float a)
{
	const float mixed = value * a + (float)*part * (1.0f - a);
	*part = (uint8_t)(mixed < 0.0f ? 0.0f : mixed > 255.0f ? 255.0f : mixed + 0.5f);
}

static void blend(uint8_t *pixel, float r, float g, float b, float a)
{
	const float colour[3] = { r, g, b };
	for (int i = 0; i < 3; i++)
		blend_part(&pixel[i], colour[i], a);
}

static float texel(const FontAtlas *atlas, int x, int y)
{
	x = x < 0 ? 0 : x >= (int)atlas->width ? (int)atlas->width - 1 : x;
	y = y < 0 ? 0 : y >= (int)atlas->height ? (int)atlas->height - 1 : y;
	return atlas->texels[y * (int)atlas->width + x] / 255.0f;
}

// A picture that the list draws, large or small, and which part of its colours is drawn.
typedef struct {
	const uint32_t *dots;
	int width, height, pitch;
	int part;
} Dots;

static float dot(const Dots *from, int x, int y)
{
	x = x < 0 ? 0 : x >= from->width ? from->width - 1 : x;
	y = y < 0 ? 0 : y >= from->height ? from->height - 1 : y;
	return (float)(from->dots[y * from->pitch + x] >> (16 - 8 * from->part) & 0xFF);
}

static float between(const float corner[4], float across, float down)
{
	return (corner[0] * (1.0f - across) + corner[1] * across) * (1.0f - down) +
		(corner[2] * (1.0f - across) + corner[3] * across) * down;
}

// Of the lettering 0 to 1, or a part of the picture's colour, 0 to 255.
static float sample(const FontAtlas *atlas, const Dots *dots, float u, float v)
{
	const float x = u * (float)(dots ? (uint32_t)dots->width : atlas->width) - 0.5f;
	const float y = v * (float)(dots ? (uint32_t)dots->height : atlas->height) - 0.5f;
	const int left = (int)floorf(x);
	const int top = (int)floorf(y);
	float corner[4];
	for (int i = 0; i < 4; i++)
		corner[i] = dots ? dot(dots, left + i % 2, top + i / 2) : texel(atlas, left + i % 2, top + i / 2);
	return between(corner, x - (float)left, y - (float)top);
}

typedef struct {
	int64_t x[3], y[3];
	int64_t area;
	// The order its corners were taken in, for clockwise ones.
	int from[3];
} Edges;

// False for one with no inside.
static bool set_up(const float x[3], const float y[3], Edges *edges)
{
	for (int i = 0; i < 3; i++) {
		edges->from[i] = i;
		edges->x[i] = llroundf(x[i] * FINE);
		edges->y[i] = llroundf(y[i] * FINE);
	}
	edges->area = (edges->x[1] - edges->x[0]) * (edges->y[2] - edges->y[0]) -
		(edges->x[2] - edges->x[0]) * (edges->y[1] - edges->y[0]);
	if (edges->area < 0) {
		const int64_t x1 = edges->x[1];
		const int64_t y1 = edges->y[1];
		edges->x[1] = edges->x[2];
		edges->y[1] = edges->y[2];
		edges->x[2] = x1;
		edges->y[2] = y1;
		edges->from[1] = 2;
		edges->from[2] = 1;
		edges->area = -edges->area;
	}
	return edges->area != 0;
}

// Each corner's share at the pixel's middle, or false if the triangle hasn't it.
static bool covers(const Edges *edges, int px, int py, float share[3])
{
	const int64_t at_x = px * FINE + FINE / 2;
	const int64_t at_y = py * FINE + FINE / 2;
	for (int i = 0; i < 3; i++) {
		const int a = (i + 1) % 3;
		const int b = (i + 2) % 3;
		const int64_t dx = edges->x[b] - edges->x[a];
		const int64_t dy = edges->y[b] - edges->y[a];
		const int64_t side = dx * (at_y - edges->y[a]) - dy * (at_x - edges->x[a]);
		const bool owns = dy < 0 || (dy == 0 && dx > 0);
		if (side < 0 || (side == 0 && !owns))
			return false;
		share[edges->from[i]] = (float)side / (float)edges->area;
	}
	return true;
}

static int clamp_int(float value, int most)
{
	return value < 0.0f ? 0 : value > (float)most ? most : (int)value;
}

static void draw_triangle(Picture *picture, const DrawList *list, const DrawCommand *command, uint32_t first)
{
	const DrawCorner *const corner = command->kind == DRAW_SHAPES ? &list->corners[first] : NULL;
	const DrawLetter *const letter = corner ? NULL : &list->letters[first];
	const uint32_t argb = command->argb;
	const bool small = command->kind >= DRAW_SMALL_RED;
	const Dots dots = small
		? (Dots){ list->small, DRAW_SMALL_WIDTH, DRAW_SMALL_HEIGHT, DRAW_SMALL_PITCH, (int)command->kind - DRAW_SMALL_RED }
		: (Dots){ list->picture, DRAW_PICTURE_WIDTH, DRAW_PICTURE_HEIGHT, DRAW_PICTURE_WIDTH, (int)command->kind - DRAW_RED };
	float x[3];
	float y[3];
	for (int i = 0; i < 3; i++) {
		x[i] = corner ? corner[i].x : letter[i].x;
		y[i] = corner ? corner[i].y : letter[i].y;
		if (!isfinite(x[i]) || !isfinite(y[i]) || fabsf(x[i]) > 100000.0f || fabsf(y[i]) > 100000.0f)
			return;
	}
	Edges edges;
	if (!set_up(x, y, &edges))
		return;
	const FontAtlas atlas = font_atlas();
	const int left = clamp_int(floorf(fminf(x[0], fminf(x[1], x[2]))), DRAW_WIDTH);
	const int right = clamp_int(ceilf(fmaxf(x[0], fmaxf(x[1], x[2]))) + 1.0f, DRAW_WIDTH);
	const int top = clamp_int(floorf(fminf(y[0], fminf(y[1], y[2]))), DRAW_HEIGHT);
	const int bottom = clamp_int(ceilf(fmaxf(y[0], fmaxf(y[1], y[2]))) + 1.0f, DRAW_HEIGHT);
	for (int py = top; py < bottom; py++) {
		for (int px = left; px < right; px++) {
			float share[3];
			if (!covers(&edges, px, py, share))
				continue;
			float channel[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
			if (corner) {
				for (int i = 0; i < 3; i++) {
					channel[0] += share[i] * (float)(corner[i].argb >> 16 & 0xFF);
					channel[1] += share[i] * (float)(corner[i].argb >> 8 & 0xFF);
					channel[2] += share[i] * (float)(corner[i].argb & 0xFF);
					channel[3] += share[i] * (float)(corner[i].argb >> 24) / 255.0f;
				}
			} else {
				float u = 0.0f;
				float v = 0.0f;
				for (int i = 0; i < 3; i++) {
					u += share[i] * letter[i].u;
					v += share[i] * letter[i].v;
				}
				if (dots.part >= 0) {
					blend_part(&picture->pixels[py][px][dots.part], sample(&atlas, &dots, u, v), (float)(argb >> 24) / 255.0f);
					continue;
				}
				channel[0] = (float)(argb >> 16 & 0xFF);
				channel[1] = (float)(argb >> 8 & 0xFF);
				channel[2] = (float)(argb & 0xFF);
				channel[3] = (float)(argb >> 24) / 255.0f * sample(&atlas, NULL, u, v);
			}
			blend(picture->pixels[py][px], channel[0], channel[1], channel[2], channel[3]);
		}
	}
}

void picture_draw(Picture *picture, const DrawList *list)
{
	for (uint32_t i = 0; i < list->command_count; i++) {
		const DrawCommand *const command = &list->commands[i];
		for (uint32_t at = command->first; at + 2 < command->first + command->count; at += 3)
			draw_triangle(picture, list, command, at);
	}
}
