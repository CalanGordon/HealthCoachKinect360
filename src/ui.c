#include "ui.h"

#include <math.h>

float ui_ease(float t)
{
	return t <= 0.0f ? 0.0f : t >= 1.0f ? 1.0f : t * t * (3.0f - 2.0f * t);
}

void ui_background(DrawList *list, uint32_t accent, float x, float y)
{
	draw_rect(list, 0.0f, 0.0f, DRAW_WIDTH, DRAW_HEIGHT, 0xFF0D1320, 0xFF1A2438);
	draw_glow(list, x, y, 520.0f, 0.80f, argb_fade(accent, 0.17f));
}

// The button as it looks on the controller, its middle at x + half its width; returns its width.
static float draw_button(DrawList *list, float x, float y, UiButton button)
{
	static const uint32_t colours[] = { [UI_A] = 0xFF5FB84A, [UI_B] = 0xFFD9483F, [UI_X] = 0xFF3F83E0, [UI_Y] = 0xFFE3A82B };
	static const char *const letters[] = { [UI_A] = "A", [UI_B] = "B", [UI_X] = "X", [UI_Y] = "Y" };
	const float r = 15.0f;
	if (button <= UI_Y) {
		draw_disc(list, x + r, y, r, colours[button]);
		(void)draw_text(list, FONT_SMALL, x + r, y + font_cap(FONT_SMALL) / 2.0f, DRAW_CENTRE, 0xFFFFFFFF, letters[button]);
		return r * 2.0f;
	}
	draw_disc(list, x + r, y, r, UI_LINE);
	if (button == UI_START) {
		// Three short lines.
		for (int i = -1; i <= 1; i++)
			draw_rect(list, roundf(x + r - 7.0f), roundf(y + (float)i * 5.0f - 1.0f), 14.0f, 2.0f, UI_TEXT, UI_TEXT);
	} else {
		// The cross's two arms.
		const float long_way = 9.0f;
		const float thick = 3.0f;
		const uint32_t across = button == UI_ACROSS ? UI_TEXT : UI_DIM;
		const uint32_t upright = button == UI_UPRIGHT ? UI_TEXT : UI_DIM;
		draw_rect(list, roundf(x + r - thick), roundf(y - long_way), thick * 2.0f, long_way * 2.0f, upright, upright);
		draw_rect(list, roundf(x + r - long_way), roundf(y - thick), long_way * 2.0f, thick * 2.0f, across, across);
	}
	return r * 2.0f;
}

static float draw_hints(DrawList *list, float x, float y, const UiHint *hints, uint32_t count)
{
	for (uint32_t i = 0; i < count; i++) {
		x += draw_button(list, x, y - font_cap(FONT_SMALL) / 2.0f, hints[i].button) + 10.0f;
		x += draw_text(list, FONT_SMALL, x, y, DRAW_LEFT, UI_SOFT, hints[i].label) + 30.0f;
	}
	return x;
}

float ui_hints(DrawList *list, const UiHint *hints, uint32_t count)
{
	return draw_hints(list, UI_LEFT, UI_HINTS_Y, hints, count);
}

void ui_hints_middle(DrawList *list, float x, float y, const UiHint *hints, uint32_t count)
{
	float width = -30.0f;
	for (uint32_t i = 0; i < count; i++)
		width += 70.0f + font_width(FONT_SMALL, hints[i].label);
	(void)draw_hints(list, roundf(x - width / 2.0f), y, hints, count);
}

float ui_pill(DrawList *list, float x, float y, uint32_t ground, uint32_t ink, const char *text)
{
	const float width = font_width(FONT_SMALL, text) + 24.0f;
	const float height = 28.0f;
	draw_panel(list, x, y - font_cap(FONT_SMALL) / 2.0f - height / 2.0f, width, height, height / 2.0f, ground, ground);
	(void)draw_text(list, FONT_SMALL, x + 12.0f, y, DRAW_LEFT, ink, text);
	return width;
}

void ui_fit(DrawList *list, float x, float y, float width, DrawAlign align, uint32_t argb, const char *text)
{
	const FontFace face = font_width(FONT_TITLE, text) <= width ? FONT_TITLE
		: font_width(FONT_HEAD, text) <= width ? FONT_HEAD : FONT_BODY;
	(void)draw_text(list, face, x, y, align, argb, text);
}

void ui_tile(DrawList *list, float x, float y, float width, uint32_t accent, const char *number, const char *label)
{
	draw_panel(list, x, y, width, 104.0f, 18.0f, UI_PANEL, argb_light(UI_PANEL, 0.82f));
	(void)draw_text(list, FONT_TITLE, x + 22.0f, y + 54.0f, DRAW_LEFT, accent, number);
	(void)draw_text(list, FONT_SMALL, x + 22.0f, y + 84.0f, DRAW_LEFT, UI_SOFT, label);
}

void ui_arrow(DrawList *list, float x, float y, float size, float way, uint32_t argb)
{
	const float points[3][2] = { { x + way * size * 0.55f, y }, { x - way * size * 0.45f, y + size * 0.62f },
		{ x - way * size * 0.45f, y - size * 0.62f } };
	draw_shape(list, points, 3, argb);
}

void ui_heart(DrawList *list, float x, float y, float size, uint32_t argb)
{
	// Two round shoulders and the point below them, each a hull with a dot where the shoulders meet the point.
	const float r = size * 0.29f;
	const DrawDisc tip = { x, y + size * 0.46f, size * 0.035f };
	const DrawDisc left[2] = { { x - size * 0.235f, y - size * 0.16f, r }, tip };
	const DrawDisc right[2] = { { x + size * 0.235f, y - size * 0.16f, r }, tip };
	draw_hull(list, left, 2, argb, 0.0f);
	draw_hull(list, right, 2, argb, 0.0f);
	// Over the hulls' corners, which show at this size.
	draw_disc(list, left[0].x, left[0].y, r, argb);
	draw_disc(list, right[0].x, right[0].y, r, argb);
	const float gap[4][2] = { { x, y - size * 0.20f }, { x + size * 0.20f, y + size * 0.05f }, { x, y + size * 0.40f },
		{ x - size * 0.20f, y + size * 0.05f } };
	draw_shape(list, gap, 4, argb);
}

void ui_kinect(DrawList *list, float x, float y, float width, uint32_t argb)
{
	const float height = width * 0.24f;
	draw_panel(list, x - width / 2.0f, y - height / 2.0f, width, height, height * 0.35f, argb, argb);
	for (int i = -1; i <= 1; i++)
		draw_disc(list, x + (float)i * width * 0.22f - width * 0.05f, y, height * 0.22f, UI_INK);
	draw_rect(list, x - width * 0.05f, y + height / 2.0f, width * 0.10f, height * 0.35f, argb, argb);
	draw_panel(list, x - width * 0.16f, y + height * 0.80f, width * 0.32f, height * 0.36f, height * 0.12f, argb, argb);
}

void ui_tick(DrawList *list, float x, float y, float size, float share, uint32_t argb)
{
	const float at[3][2] = { { x - size * 0.42f, y + size * 0.04f }, { x - size * 0.10f, y + size * 0.34f },
		{ x + size * 0.44f, y - size * 0.32f } };
	const float width = size * 0.17f;
	const float first = fminf(share / 0.35f, 1.0f);
	const float second = fmaxf((share - 0.35f) / 0.65f, 0.0f);
	if (first > 0.0f)
		draw_line(list, at[0][0], at[0][1], at[0][0] + (at[1][0] - at[0][0]) * first, at[0][1] + (at[1][1] - at[0][1]) * first,
			width, argb);
	if (second > 0.0f)
		draw_line(list, at[1][0], at[1][1], at[1][0] + (at[2][0] - at[1][0]) * fminf(second, 1.0f),
			at[1][1] + (at[2][1] - at[1][1]) * fminf(second, 1.0f), width, argb);
}
