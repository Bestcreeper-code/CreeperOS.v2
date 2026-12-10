#include "drivers/GPU/Intel/Gen9_IGPU/flanterm/gpu_backend.h"
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "drivers/GPU/Intel/Gen9_IGPU/gen9_igpu.h"
#include "drivers/GPU/Intel/Gen9_IGPU/headers/blt_commands.h"
#include "drivers/GPU/Intel/Gen9_IGPU/headers/mesa/workarounds.h"
#include "Flanterm/src/flanterm.h"
#include "drivers/GPU/Intel/gtt.h"
#include "memops.h"
#include "memory/memory.h"



#ifndef FLANTERM_IN_FLANTERM
#define FLANTERM_IN_FLANTERM
#endif
#include "drivers/GPU/Intel/Gen9_IGPU/flanterm/gpu_backend_private.h"
#include "Flanterm/src/flanterm_private.h"


#define DEFAULT_FG 0xffffff
#define DEFAULT_BG 0x000000
#define DEFAULT_FG2 0xaaaaaa
#define DEFAULT_BG2 0x555555


#define BLT_CHROMA_KEY_BLACK 0x000000
#define BLT_CHROMA_MODE_SRC_KEY_SKIP 0

static const uint32_t ansi[8] = {0x000000,0xaa0000,0x00aa00,0xaa5500,0x0000aa,0xaa00aa,0x00aaaa,0xaaaaaa};
static const uint32_t ansi_bright[8] = {0x555555,0xff5555,0x55ff55,0xffff55,0x5555ff,0xff55ff,0x55ffff,0xffffff};

#define GLYPH_STRIDE 64

static void color_blt(struct flanterm_gen9_context* ctx, size_t x, size_t y, size_t w, size_t h, uint32_t colour) {
    struct GFX9_XY_COLOR_BLT cmd = {
        .WriteAlpha = true, .WriteRGB = true,
        .ColorDepth = BLT_COLOR_DEPTH_32, .RasterOperation = BLT_ROP_PATCOPY,
        .DestinationPitch = ctx->pitch,
        .DestinationX1 = x, .DestinationY1 = y,
        .DestinationX2 = x + w, .DestinationY2 = y + h,
        .DestinationBaseAddress = {ctx->text_texture.gttaddr},
        .SolidPatternColor = colour,
    };

    uint32_t dwords[GFX9_XY_COLOR_BLT_length];
    GFX9_XY_COLOR_BLT_pack(NULL, dwords, &cmd);
    gen9_igpu_ringbuff_push(dwords, GFX9_XY_COLOR_BLT_length, true);
}

static void copy_blt(struct flanterm_gen9_context* ctx, size_t sx, size_t sy, size_t dx, size_t dy, size_t w, size_t h) {
    struct GFX9_XY_SRC_COPY_BLT cmd = {
        .WriteAlpha = true, .WriteRGB = true,
        .ColorDepth = BLT_COLOR_DEPTH_32, .RasterOperation = BLT_ROP_SRCCOPY,
        .DestinationPitch = ctx->pitch,
        .DestinationX1 = dx, .DestinationY1 = dy,
        .DestinationX2 = dx + w, .DestinationY2 = dy + h,
        .DestinationBaseAddress = {ctx->text_texture.gttaddr},
        .SourceX1 = sx, .SourceY1 = sy,
        .SourcePitch = ctx->pitch,
        .SourceBaseAddress = {ctx->text_texture.gttaddr},
    };

    uint32_t dwords[GFX9_XY_SRC_COPY_BLT_length];
    GFX9_XY_SRC_COPY_BLT_pack(NULL, dwords, &cmd);
    gen9_igpu_ringbuff_push(dwords, GFX9_XY_SRC_COPY_BLT_length, true);
}



static void composite_text(struct flanterm_gen9_context* ctx, size_t w, size_t h) {
    struct GFX9_XY_SRC_COPY_CHROMA_BLT cmd = {
        .WriteAlpha = true, .WriteRGB = true,
        .TransparencyRangeMode = BLT_CHROMA_MODE_SRC_KEY_SKIP,
        .ColorDepth = BLT_COLOR_DEPTH_32,
        .RasterOperation = BLT_ROP_SRCCOPY,
        .DestinationPitch = ctx->pitch,
        .DestinationX1 = 0, .DestinationY1 = 0,
        .DestinationX2 = w, .DestinationY2 = h,
        .DestinationBaseAddress = {ctx->dst},
        .SourceX1 = 0, .SourceY1 = 0,
        .SourcePitch = ctx->pitch,
        .SourceBaseAddress = {ctx->text_texture.gttaddr},
        .TransparencyColorLow = BLT_CHROMA_KEY_BLACK,
        .TransparencyColorHigh = BLT_CHROMA_KEY_BLACK,
    };

    uint32_t dwords[GFX9_XY_SRC_COPY_CHROMA_BLT_length];
    GFX9_XY_SRC_COPY_CHROMA_BLT_pack(NULL, dwords, &cmd);
    gen9_igpu_ringbuff_push(dwords, GFX9_XY_SRC_COPY_CHROMA_BLT_length, false);
}


static void draw_bg(struct flanterm_gen9_context* ctx) {
    struct GFX9_XY_SRC_COPY_BLT cmd = {
        .WriteAlpha = true, .WriteRGB = true,
        .ColorDepth = BLT_COLOR_DEPTH_32, 
        .RasterOperation = BLT_ROP_SRCCOPY,

        .DestinationPitch = ctx->pitch,
        
        .DestinationX1 = 0,
        .DestinationY1 = 0,
        .DestinationX2 = ctx->background_texture.width,
        .DestinationY2 = ctx->background_texture.height,

        .DestinationBaseAddress = {ctx->dst},

        .SourceX1 = 0, .SourceY1 = 0,
        .SourcePitch = ctx->pitch,
        .SourceBaseAddress = {ctx->background_texture.gttaddr},
    };

    uint32_t dwords[GFX9_XY_SRC_COPY_BLT_length];
    GFX9_XY_SRC_COPY_BLT_pack(NULL, dwords, &cmd);
    gen9_igpu_ringbuff_push(dwords, GFX9_XY_SRC_COPY_BLT_length, false);
}

static void mono_blt(struct flanterm_gen9_context* ctx, uint8_t col, size_t x, size_t y) {
    struct GFX9_XY_MONO_SRC_COPY_BLT cmd = {
        .WriteAlpha = true, .WriteRGB = true,
        .MonoSourceBitOffset = 0,
        .MonoSourceTransparent = false,
        .ColorDepth = BLT_COLOR_DEPTH_32,
        .RasterOperation = BLT_ROP_SRCCOPY,
        .DestinationPitch = ctx->pitch,
        .DestinationX1 = x, .DestinationY1 = y,
        .DestinationX2 = x + ctx->font_w, .DestinationY2 = y + ctx->font_h,
        .DestinationBaseAddress = {ctx->text_texture.gttaddr},
        .SourceBaseAddress = {ctx->font + ((uint64_t)col * GLYPH_STRIDE)},
        .BackgroundColor = ctx->bg,
        .ForegroundColor = ctx->fg,
    };

    uint32_t dwords[GFX9_XY_MONO_SRC_COPY_BLT_length];
    GFX9_XY_MONO_SRC_COPY_BLT_pack(NULL, dwords, &cmd);
    gen9_igpu_ringbuff_push(dwords, GFX9_XY_MONO_SRC_COPY_BLT_length, true);
}

static void blt_save_state(struct flanterm_context* _ctx) {
    struct flanterm_gen9_context* ctx = (void*)_ctx;
    ctx->saved_fg = ctx->fg;
    ctx->saved_bg = ctx->bg;
    ctx->saved_x = ctx->cursor_x;
    ctx->saved_y = ctx->cursor_y;
}

static void blt_restore_state(struct flanterm_context* _ctx) {
    struct flanterm_gen9_context* ctx = (void*)_ctx;
    ctx->fg = ctx->saved_fg;
    ctx->bg = ctx->saved_bg;
    ctx->cursor_x = ctx->saved_x;
    ctx->cursor_y = ctx->saved_y;
}

static void blt_swap_palette(struct flanterm_context* _ctx) {
    struct flanterm_gen9_context* ctx = (void*)_ctx;
    uint32_t t = ctx->fg;
    ctx->fg = ctx->bg;
    ctx->bg = t;
}

static void blt_clear(struct flanterm_context* _ctx, bool move) {
    struct flanterm_gen9_context* ctx = (void*)_ctx;
    color_blt(ctx, ctx->offset_x, ctx->offset_y, _ctx->cols * ctx->font_w, _ctx->rows * ctx->font_h, ctx->bg);
    if (move) {
        ctx->cursor_x = 0;
        ctx->cursor_y = 0;
    }
}

static void blt_set_cursor_pos(struct flanterm_context* _ctx, size_t x, size_t y) {
    struct flanterm_gen9_context* ctx = (void*)_ctx;
    if (x >= _ctx->cols) x = x > SIZE_MAX / 2 ? 0 : _ctx->cols - 1;
    if (y >= _ctx->rows) y = y > SIZE_MAX / 2 ? 0 : _ctx->rows - 1;
    ctx->cursor_x = x;
    ctx->cursor_y = y;
}

static void blt_get_cursor_pos(struct flanterm_context* _ctx, size_t* x, size_t* y) {
    struct flanterm_gen9_context* ctx = (void*)_ctx;
    *x = ctx->cursor_x >= _ctx->cols ? _ctx->cols - 1 : ctx->cursor_x;
    *y = ctx->cursor_y >= _ctx->rows ? _ctx->rows - 1 : ctx->cursor_y;
}

static void blt_move_character(struct flanterm_context* _ctx, size_t nx, size_t ny, size_t ox, size_t oy) {
    struct flanterm_gen9_context* ctx = (void*)_ctx;
    if (ox >= _ctx->cols || oy >= _ctx->rows || nx >= _ctx->cols || ny >= _ctx->rows) return;
    copy_blt(ctx, ctx->offset_x + ox * ctx->font_w, ctx->offset_y + oy * ctx->font_h,
                  ctx->offset_x + nx * ctx->font_w, ctx->offset_y + ny * ctx->font_h, ctx->font_w, ctx->font_h);
}

static void blt_scroll(struct flanterm_context* _ctx) {
    struct flanterm_gen9_context* ctx = (void*)_ctx;
    size_t top = _ctx->scroll_top_margin, bot = _ctx->scroll_bottom_margin;
    if (bot - top > 1) {
        copy_blt(ctx, ctx->offset_x, ctx->offset_y + (top + 1) * ctx->font_h,
                      ctx->offset_x, ctx->offset_y + top * ctx->font_h,
                      _ctx->cols * ctx->font_w, (bot - top - 1) * ctx->font_h);
    }
    color_blt(ctx, ctx->offset_x, ctx->offset_y + (bot - 1) * ctx->font_h, _ctx->cols * ctx->font_w, ctx->font_h, ctx->bg);
}

static void blt_revscroll(struct flanterm_context* _ctx) {
    struct flanterm_gen9_context* ctx = (void*)_ctx;
    size_t top = _ctx->scroll_top_margin, bot = _ctx->scroll_bottom_margin;
    if (bot - top > 1) {
        copy_blt(
            ctx, 
            ctx->offset_x, ctx->offset_y + top * ctx->font_h,
            ctx->offset_x, ctx->offset_y + (top + 1) * ctx->font_h,

            _ctx->cols * ctx->font_w, (bot - top - 1) * ctx->font_h
        );
    }
    color_blt(ctx, ctx->offset_x, ctx->offset_y + top * ctx->font_h, _ctx->cols * ctx->font_w, ctx->font_h, ctx->bg);
}

static void blt_raw_putchar(struct flanterm_context* _ctx, uint8_t c) {
    struct flanterm_gen9_context* ctx = (void*)_ctx;
    if (ctx->cursor_x >= _ctx->cols) {
        if (_ctx->wrap_enabled && (ctx->cursor_y < _ctx->scroll_bottom_margin - 1 || _ctx->scroll_enabled)) {
            ctx->cursor_x = 0;
            ctx->cursor_y++;
            if (ctx->cursor_y == _ctx->scroll_bottom_margin) {
                ctx->cursor_y--;
                blt_scroll(_ctx);
            }
            if (ctx->cursor_y >= _ctx->rows) ctx->cursor_y = _ctx->rows - 1;
        } else {
            ctx->cursor_x = _ctx->cols - 1;
        }
    }
    mono_blt(ctx, c, ctx->offset_x + ctx->cursor_x * ctx->font_w, ctx->offset_y + ctx->cursor_y * ctx->font_h);
    ctx->cursor_x++;
}

static void blt_flush(struct flanterm_context* _ctx) {
    struct flanterm_gen9_context* ctx = (void*)_ctx;
    draw_bg(ctx);
    composite_text(ctx, ctx->background_texture.width, ctx->background_texture.height);
}

static void blt_set_fg(struct flanterm_context* _ctx, size_t i) 
{
    struct flanterm_gen9_context* ctx = (void*)_ctx;
    ctx->fg = ansi[i];
}

static void blt_set_bg(struct flanterm_context* _ctx, size_t i) 
{
    struct flanterm_gen9_context* ctx = (void*)_ctx;
    ctx->bg = ansi[i];
}

static void blt_set_fg_b(struct flanterm_context* _ctx, size_t i) 
{
    struct flanterm_gen9_context* ctx = (void*)_ctx;
    ctx->fg = ansi_bright[i];
}

static void blt_set_bg_b(struct flanterm_context* _ctx, size_t i) 
{
    struct flanterm_gen9_context* ctx = (void*)_ctx;
    ctx->bg = ansi_bright[i];
}

static void blt_set_fg_rgb(struct flanterm_context* _ctx, uint32_t col) 
{
    struct flanterm_gen9_context* ctx = (void*)_ctx;
    ctx->fg = col & 0xffffff;
}

static void blt_set_bg_rgb(struct flanterm_context* _ctx, uint32_t col) 
{
    struct flanterm_gen9_context* ctx = (void*)_ctx;
    ctx->bg = col & 0xffffff;
}

static void blt_set_fg_def(struct flanterm_context* _ctx) 
{
    struct flanterm_gen9_context* ctx = (void*)_ctx;
    ctx->fg = DEFAULT_FG;
}

static void blt_set_bg_def(struct flanterm_context* _ctx) 
{
    struct flanterm_gen9_context* ctx = (void*)_ctx;
    ctx->bg = DEFAULT_BG;
}

static void blt_set_fg_def_b(struct flanterm_context* _ctx) 
{
    struct flanterm_gen9_context* ctx = (void*)_ctx;
    ctx->fg = DEFAULT_FG2;
}

static void blt_set_bg_def_b(struct flanterm_context* _ctx) 
{
    struct flanterm_gen9_context* ctx = (void*)_ctx;
    ctx->bg = DEFAULT_BG2;
}


static void blt_deinit(struct flanterm_context* _ctx, void (*_free)(void*, size_t)) {
    (void)_free;
    kfree(_ctx);
}


struct flanterm_context* flanterm_gen9_init(
    gttptr_t dst, uint32_t pitch, gttptr_t font,
    size_t font_w, size_t font_h,
    size_t width, size_t height, 
    gpu_obj background_texture
) {
    if (font_w == 0 || font_h == 0 || width < font_w || height < font_h) return NULL;

    struct flanterm_gen9_context* ctx = kmalloc(sizeof(*ctx));
    if (!ctx) return NULL;
    memset(ctx, 0, sizeof(*ctx));

    struct flanterm_context* _ctx = &ctx->term;
    ctx->dst = dst;
    ctx->pitch = pitch;
    ctx->font = font;
    ctx->font_w = font_w;
    ctx->font_h = font_h;
    ctx->fg = ctx->saved_fg = DEFAULT_FG;
    ctx->bg = ctx->saved_bg = DEFAULT_BG;
    
    ctx->background_texture = background_texture;

    _ctx->cols = width / font_w;
    _ctx->rows = height / font_h;
    ctx->offset_x = (width % font_w) / 2;
    ctx->offset_y = (height % font_h) / 2;

    _ctx->raw_putchar = blt_raw_putchar;
    _ctx->clear = blt_clear;
    _ctx->set_cursor_pos = blt_set_cursor_pos;
    _ctx->get_cursor_pos = blt_get_cursor_pos;
    _ctx->set_text_fg = blt_set_fg;
    _ctx->set_text_bg = blt_set_bg;
    _ctx->set_text_fg_bright = blt_set_fg_b;
    _ctx->set_text_bg_bright = blt_set_bg_b;
    _ctx->set_text_fg_rgb = blt_set_fg_rgb;
    _ctx->set_text_bg_rgb = blt_set_bg_rgb;
    _ctx->set_text_fg_default = blt_set_fg_def;
    _ctx->set_text_bg_default = blt_set_bg_def;
    _ctx->set_text_fg_default_bright = blt_set_fg_def_b;
    _ctx->set_text_bg_default_bright = blt_set_bg_def_b;
    _ctx->move_character = blt_move_character;
    _ctx->scroll = blt_scroll;
    _ctx->revscroll = blt_revscroll;
    _ctx->swap_palette = blt_swap_palette;
    _ctx->save_state = blt_save_state;
    _ctx->restore_state = blt_restore_state;
    _ctx->double_buffer_flush = blt_flush;
    _ctx->full_refresh = blt_flush;
    _ctx->deinit = blt_deinit;

    

    void* zero = kmalloc((size_t)pitch * height);

    if (!zero) {
        kfree(ctx);
        return NULL;
    }
    memset(zero, 0, (size_t)pitch * height);

    ctx->text_texture = ggtt_load_obj(zero, (size_t)pitch * height);
    ctx->text_texture.width = width;
    ctx->text_texture.height = height;

    kfree(zero);

    color_blt(ctx, 0, 0, width, height, DEFAULT_BG);
    
    flanterm_context_reinit(_ctx);
    blt_flush(_ctx);

    

    return _ctx;
}