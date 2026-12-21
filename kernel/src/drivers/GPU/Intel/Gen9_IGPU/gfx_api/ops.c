#include "gfx/gfx.h"

typedef struct {
    gfx_dev dev;
    /* driver state */
} gen9_gfx;

typedef struct {
    gttptr_t ggtt_addr;
    size_t   ggtt_pages;
    bool     bound;
} gen9_bo;

static gfx_bo*   gen9_bo_create(gfx_dev*, uint32_t w, uint32_t h, gfx_fmt,
                                gfx_tiling, uint32_t flags, gfx_cache);
static void      gen9_bo_destroy(gfx_dev*, gfx_bo*);
static int       gen9_bo_bind(gfx_dev*, gfx_bo*);
static void      gen9_bo_unbind(gfx_dev*, gfx_bo*);
static void      gen9_bo_flush(gfx_dev*, gfx_bo*);
static int       gen9_bo_map(gfx_dev*, gfx_bo*);
static void      gen9_bo_unmap(gfx_dev*, gfx_bo*);

static gfx_fence gen9_fill(gfx_dev*, gfx_bo* dst, gfx_rect, uint32_t color, uint32_t op_flags);
static gfx_fence gen9_blit(gfx_dev*, gfx_bo* dst, gfx_rect, gfx_bo* src, gfx_vec,
                           uint32_t op_flags);
static int       gen9_flip(gfx_dev*, gfx_bo* fb);

static bool      gen9_fence_done(gfx_dev*, gfx_fence);
static int       gen9_fence_wait(gfx_dev*, gfx_fence, uint64_t timeout_ns);
static int       gen9_get_info(gfx_dev*, gfx_info*);

static const gfx_ops gen9_ops = {
    .bo_create  = gen9_bo_create,
    .bo_destroy = gen9_bo_destroy,
    .bo_bind    = gen9_bo_bind,
    .bo_unbind  = gen9_bo_unbind,
    .bo_flush   = gen9_bo_flush,
    .bo_map     = gen9_bo_map,
    .bo_unmap   = gen9_bo_unmap,
    .fill       = gen9_fill,
    .blit       = gen9_blit,
    .flip       = gen9_flip,
    .fence_done = gen9_fence_done,
    .fence_wait = gen9_fence_wait,
    .get_info   = gen9_get_info,
};

static gen9_gfx gen9;

int gen9_gfx_init(uint8_t bus, uint8_t device, uint8_t function);