#include "draw_console.h"

#include <stdint.h>

#include "app_log.h"
#include "font_data.h"
#include "text_shaders.h"
#include "triangle_shaders.h"
#include "xsdk/gpu.h"
#include "xsdk/kernel.h"
#include "xsdk/shader.h"
#include "xsdk/texture.h"

enum {
	// One is written while the GPU reads another.
	BLOCKS = 3,
	CORNER_WORDS = 3,
	LETTER_WORDS = 4,
	CORNERS_BYTES = DRAW_CORNERS_MAX * CORNER_WORDS * 4,
	BLOCK_BYTES = CORNERS_BYTES + DRAW_LETTERS_MAX * LETTER_WORDS * 4,
	WAIT_TIMEOUT_MS = 2000,
	// What one draw takes at most, in whole triangles (xsdk:include/xsdk/gpu.h).
	DRAW_MOST = 65535 / 3 * 3,
};

typedef struct {
	volatile uint32_t *memory;
	uint32_t address;
	uint32_t fence;
	bool used;
} Block;

static XsdkShader shape_vertex;
static XsdkShader shape_pixel;
static XsdkShader letter_vertex;
static XsdkShader letter_pixel;
static XsdkTexture atlas;
static XsdkSamplerState sampler;
static XsdkBlendState shape_blend;
static XsdkBlendState letter_blend;
static XsdkDepthStencilState depth_stencil;
static XsdkRasterState raster;
static Block blocks[BLOCKS];
static uint32_t block_now;
static bool open;

static bool good(NTSTATUS status, const char *what)
{
	if (!NT_SUCCESS(status))
		app_log("draw: %s failed: 0x%08X", what, (unsigned)status);
	return NT_SUCCESS(status);
}

static bool make_atlas(void)
{
	if (!font_open(font_data, font_data_bytes())) {
		app_log("draw: the lettering doesn't read");
		return false;
	}
	const FontAtlas font = font_atlas();
	if (!good(xsdk_texture_create(&atlas, XSDK_FORMAT_R8, font.width, font.height, 1, true), "xsdk_texture_create"))
		return false;
	xsdk_texture_upload(&atlas, 0, font.texels, font.width);
	xsdk_gpu_invalidate(atlas.address, atlas.size_bytes);
	const XsdkSampler setting = { .mag_filter = XSDK_FILTER_LINEAR,
		.min_filter = XSDK_FILTER_LINEAR,
		.mip_filter = XSDK_FILTER_POINT,
		.address_u = XSDK_ADDRESS_CLAMP,
		.address_v = XSDK_ADDRESS_CLAMP,
		.address_w = XSDK_ADDRESS_CLAMP };
	xsdk_texture_sampler_state(&sampler, &setting);
	return true;
}

static bool load_shaders(void)
{
	static const XsdkVertexElement corner[] = {
		{ .usage = XSDK_USAGE_POSITION, .format = XSDK_VERTEX_FLOAT2, .offset_bytes = 0 },
		{ .usage = XSDK_USAGE_COLOR, .format = XSDK_VERTEX_UBYTE4N, .offset_bytes = 8 },
	};
	static const XsdkVertexElement letter[] = {
		{ .usage = XSDK_USAGE_POSITION, .format = XSDK_VERTEX_FLOAT2, .offset_bytes = 0 },
		{ .usage = XSDK_USAGE_TEXCOORD, .format = XSDK_VERTEX_FLOAT2, .offset_bytes = 8 },
	};
	return good(xsdk_shader_load(&shape_vertex, triangle_vertex_shader, sizeof triangle_vertex_shader), "the shapes' vertex shader") &&
		good(xsdk_shader_load(&shape_pixel, triangle_pixel_shader, sizeof triangle_pixel_shader), "the shapes' pixel shader") &&
		good(xsdk_shader_load(&letter_vertex, text_vert.container, text_vert.container_bytes), "the letters' vertex shader") &&
		good(xsdk_shader_load(&letter_pixel, text_frag.container, text_frag.container_bytes), "the letters' pixel shader") &&
		good(xsdk_shader_set_vertex_layout(&shape_vertex, corner, 2, (const uint32_t[]){ CORNER_WORDS * 4 }), "the shapes' layout") &&
		good(xsdk_shader_set_vertex_layout(&letter_vertex, letter, 2, (const uint32_t[]){ LETTER_WORDS * 4 }), "the letters' layout");
}

static bool make_blocks(void)
{
	for (uint32_t i = 0; i < BLOCKS; i++) {
		blocks[i].memory = xsdk_gpu_alloc(BLOCK_BYTES);
		if (!blocks[i].memory) {
			app_log("draw: xsdk_gpu_alloc(%u) failed", (unsigned)BLOCK_BYTES);
			return false;
		}
		blocks[i].address = xsdk_gpu_address(blocks[i].memory);
	}
	return true;
}

static void release(void)
{
	for (uint32_t i = 0; i < BLOCKS; i++) {
		if (blocks[i].memory)
			xsdk_gpu_free(blocks[i].memory);
		blocks[i] = (Block){ .memory = NULL };
	}
	xsdk_shader_free(&letter_pixel);
	xsdk_shader_free(&letter_vertex);
	xsdk_shader_free(&shape_pixel);
	xsdk_shader_free(&shape_vertex);
	xsdk_texture_free(&atlas);
}

bool draw_open(void)
{
	if (!make_atlas() || !load_shaders() || !make_blocks()) {
		release();
		return false;
	}
	XsdkBlend over = { .color_source = XSDK_BLEND_SRC_ALPHA,
		.color_dest = XSDK_BLEND_ONE_MINUS_SRC_ALPHA,
		.color_op = XSDK_BLEND_OP_ADD,
		.alpha_source = XSDK_BLEND_ONE,
		.alpha_dest = XSDK_BLEND_ONE_MINUS_SRC_ALPHA,
		.alpha_op = XSDK_BLEND_OP_ADD,
		.write_mask = XSDK_WRITE_ALL };
	xsdk_gpu_blend_state(&shape_blend, &over);
	// The letters' shader multiplies all of the colour by how much of a pixel a letter covers (xsdk:src/text.frag).
	over.color_source = XSDK_BLEND_ONE;
	xsdk_gpu_blend_state(&letter_blend, &over);
	xsdk_gpu_depth_stencil_state(&depth_stencil, &(const XsdkDepthStencil){ .depth_test = false });
	xsdk_gpu_raster_state(&raster, &(const XsdkRaster){ .cull = XSDK_CULL_NONE });
	open = true;
	return true;
}

// The GPU reads a colour's red from a word's lowest byte, and alpha from its highest.
static uint32_t gpu_colour(uint32_t argb)
{
	return (argb & 0xFF00FF00) | (argb >> 16 & 0xFF) | (argb & 0xFF) << 16;
}

// Floats go straight from their registers, a word each, which write-combined memory takes.
static void write_block(const Block *block, const DrawList *list, uint32_t width, uint32_t height)
{
	// Pixel centres sit on whole coordinates (xsdk:src/text.c), so everything moves up and left by half a pixel.
	const float to_x = 2.0f / (float)width;
	const float to_y = -2.0f / (float)height;
	const float from_x = -1.0f - 0.5f * to_x;
	const float from_y = 1.0f - 0.5f * to_y;
	volatile uint32_t *word = block->memory;
	for (uint32_t i = 0; i < list->corner_count; i++, word += CORNER_WORDS) {
		const DrawCorner *const corner = &list->corners[i];
		*(volatile float *)&word[0] = corner->x * to_x + from_x;
		*(volatile float *)&word[1] = corner->y * to_y + from_y;
		word[2] = gpu_colour(corner->argb);
	}
	word = block->memory + CORNERS_BYTES / 4;
	for (uint32_t i = 0; i < list->letter_count; i++, word += LETTER_WORDS) {
		const DrawLetter *const letter = &list->letters[i];
		*(volatile float *)&word[0] = letter->x - 0.5f;
		*(volatile float *)&word[1] = letter->y - 0.5f;
		*(volatile float *)&word[2] = letter->u;
		*(volatile float *)&word[3] = letter->v;
	}
	if (list->corner_count)
		xsdk_gpu_invalidate(block->address, list->corner_count * CORNER_WORDS * 4);
	if (list->letter_count)
		xsdk_gpu_invalidate(block->address + CORNERS_BYTES, list->letter_count * LETTER_WORDS * 4);
}

static float share(uint32_t argb, uint32_t shift)
{
	return (float)(argb >> shift & 0xFF) / 255.0f;
}

void draw_play(const DrawList *list, uint32_t width, uint32_t height)
{
	if (!open)
		return;
	Block *const block = &blocks[block_now];
	if (block->used) {
		const NTSTATUS status = xsdk_gpu_wait(block->fence, WAIT_TIMEOUT_MS);
		if (!NT_SUCCESS(status)) {
			// The GPU may still be reading it, so this frame goes without.
			app_log("draw: the GPU hasn't finished a frame: 0x%08X", (unsigned)status);
			return;
		}
	}
	write_block(block, list, width, height);
	xsdk_gpu_set_depth_stencil(&depth_stencil);
	xsdk_gpu_set_raster(&raster);
	const float to_clip[4] = { 2.0f / (float)width, -2.0f / (float)height, -1.0f, 1.0f };
	int kind = -1;
	for (uint32_t i = 0; i < list->command_count; i++) {
		const DrawCommand *const command = &list->commands[i];
		if (command->letters) {
			if (kind != 1) {
				xsdk_gpu_set_shaders(&letter_vertex, &letter_pixel);
				xsdk_gpu_set_blend(&letter_blend);
				xsdk_built_shader_set_literals(&text_vert);
				xsdk_built_shader_set_literals(&text_frag);
				xsdk_gpu_set_vertex_constants(TEXT_VERT_PUSH, to_clip, TEXT_VERT_PUSH_REGISTERS);
				xsdk_gpu_set_texture(TEXT_FRAG_SAMPLER_0_0, &atlas, &sampler);
			}
			const float alpha = share(command->argb, 24);
			const float colour[4] = { share(command->argb, 16) * alpha, share(command->argb, 8) * alpha,
				share(command->argb, 0) * alpha, alpha };
			xsdk_gpu_set_pixel_constants(TEXT_FRAG_PUSH, colour, TEXT_FRAG_PUSH_REGISTERS);
		} else if (kind != 0) {
			xsdk_gpu_set_shaders(&shape_vertex, &shape_pixel);
			xsdk_gpu_set_blend(&shape_blend);
		}
		kind = command->letters;
		const uint32_t stride = (command->letters ? LETTER_WORDS : CORNER_WORDS) * 4;
		const uint32_t start = block->address + (command->letters ? CORNERS_BYTES : 0);
		for (uint32_t done = 0; done < command->count; done += DRAW_MOST) {
			const uint32_t left = command->count - done;
			const uint32_t count = left < DRAW_MOST ? left : DRAW_MOST;
			xsdk_gpu_set_vertices(0, start + (command->first + done) * stride, count * stride);
			xsdk_gpu_draw(XSDK_PRIMITIVE_TRIANGLE_LIST, count);
		}
	}
	block->fence = xsdk_gpu_fence();
	block->used = true;
	block_now = (block_now + 1) % BLOCKS;
}

void draw_close(void)
{
	if (!open)
		return;
	open = false;
	const NTSTATUS status = xsdk_gpu_wait(xsdk_gpu_fence(), WAIT_TIMEOUT_MS);
	if (!NT_SUCCESS(status)) {
		app_log("draw: the GPU didn't finish: 0x%08X; keeping its memory", (unsigned)status);
		return;
	}
	release();
}
