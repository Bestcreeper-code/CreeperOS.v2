#pragma once

#include <stddef.h>
#include <stdint.h>



#include <stdbool.h>
#include "arch/locks.h"
#include "defines/types.h"

typedef enum {
    GFX_FMT_INVALID = 0,
    GFX_FMT_XRGB8888,
    GFX_FMT_ARGB8888,
    GFX_FMT_RGB565,
    GFX_FMT_R8,
} gfx_fmt;

typedef enum { 
    GFX_TILING_LINEAR,
    GFX_TILING_X,
    GFX_TILING_Y
} gfx_tiling;

typedef struct {
    int32_t x, y;
} gfx_vec;

typedef struct {
    int32_t x, y;
    uint32_t w, h;
} gfx_rect;

typedef struct gfx_dev gfx_dev;

typedef struct {
    gfx_dev* dev;
    uint32_t ring;
    uint64_t seq;
} gfx_fence;

typedef struct {
    uint32_t width, height;
    uint32_t refresh;
    gfx_fmt  format;
} gfx_mode;



typedef struct {
    uint32_t caps;
    uint32_t formats;        // gfx_fmt bitmask 
    uint32_t tilings;        // gfx_tiling bitmask 
    uint32_t max_width, max_height;
    uint32_t stride_align;
} gfx_info;


#define GFX_FENCE_NONE ((gfx_fence){.dev = NULL, .ring = 0, .seq = 0})



#define GFX_OP_BLEND_SRC_OVER (1u << 0)
#define GFX_OP_COLORKEY       (1u << 1)

// gfx_info.caps
#define GFX_CAP_FILL    (1u << 0)
#define GFX_CAP_BLIT    (1u << 1)
#define GFX_CAP_FLIP    (1u << 2)
#define GFX_CAP_3D      (1u << 3)
#define GFX_CAP_TILING  (1u << 4)

// gfx_bo.flags
#define GFX_BO_SCANOUT  (1u << 0)
#define GFX_BO_STOLEN   (1u << 1)
#define GFX_BO_MAPPED  (1u << 2)


typedef enum {
    GFX_CACHE_WB,
    GFX_CACHE_UC,
    GFX_CACHE_WC,
} gfx_cache;

typedef struct gfx_bo {
    gfx_dev* dev;

    atomic_t refcount;
    lock_t lock;

    size_t size;
    uint32_t width, height, stride;
    gfx_fmt format;
    gfx_tiling tiling;
    uint32_t flags;
    gfx_cache cache;
    gfx_fence last_write, last_read;

    void* kaddr;

    void* driver_priv;
} gfx_bo;

typedef struct {
    gfx_bo* (*bo_create)(gfx_dev*, uint32_t w, uint32_t h, gfx_fmt,
                         gfx_tiling, uint32_t flags, gfx_cache);
    void (*bo_destroy)(gfx_dev*, gfx_bo*);
    int  (*bo_bind)(gfx_dev*, gfx_bo*);
    void (*bo_unbind)(gfx_dev*, gfx_bo*);
    void (*bo_flush)(gfx_dev*, gfx_bo*);

    int  (*bo_map)(gfx_dev*, gfx_bo*);
    void (*bo_unmap)(gfx_dev*, gfx_bo*);

    gfx_fence (*fill)(gfx_dev*, gfx_bo* dst, gfx_rect, uint32_t color, uint32_t op_flags);
    gfx_fence (*blit)(gfx_dev*, gfx_bo* dst, gfx_rect, gfx_bo* src, gfx_vec,
                      uint32_t op_flags);
    int  (*flip)(gfx_dev*, gfx_bo* fb);

    bool (*fence_done)(gfx_dev*, gfx_fence);
    int  (*fence_wait)(gfx_dev*, gfx_fence, uint64_t timeout_ns);
    int  (*get_info)(gfx_dev*, gfx_info*);
} gfx_ops;

struct gfx_dev {
    const gfx_ops* ops;
    gfx_info info;
    lock_t submit_lock;
    void* priv;
};


static inline bool gfx_fence_is_none(gfx_fence fence) {
    return fence.dev == NULL || fence.seq == 0;
}


static inline bool gfx_has(const gfx_dev* dev, uint32_t cap) {
    return (dev->info.caps & cap) == cap;
}



static inline uint32_t gfx_fmt_bytes(gfx_fmt fmt) {
    switch (fmt) {
        case GFX_FMT_XRGB8888:
        case GFX_FMT_ARGB8888: return 4;
        case GFX_FMT_RGB565: return 2;
        case GFX_FMT_R8: return 1;
        default: return 0;
    }
}


static inline bool gfx_rect_valid(gfx_rect rect, uint32_t width, uint32_t height) {
    return rect.w && rect.h && rect.x >= 0 && rect.y >= 0 &&
       (uint64_t)rect.x + rect.w <= width && (uint64_t)rect.y + rect.h <= height;
}

static inline bool gfx_supports(const gfx_dev* dev, gfx_fmt fmt, gfx_tiling tiling) {
    if (fmt == GFX_FMT_INVALID) return false;
    if ((uint32_t)fmt >= 32 || (uint32_t)tiling >= 32) return false;
    return (dev->info.formats & (1u << (uint32_t)fmt)) &&
           (dev->info.tilings & (1u << (uint32_t)tiling));
}












int gfx_register_dev(gfx_dev* dev);
void gfx_unregister_dev(gfx_dev* dev);
gfx_dev* gfx_default_dev();

int gfx_bo_create(gfx_dev* dev, uint32_t w, uint32_t h, gfx_fmt fmt,
                  gfx_tiling tiling, uint32_t flags, gfx_cache cache,
                  gfx_bo** out);

// compute stride and page-aligned size
int  gfx_bo_calc(const gfx_info* info, uint32_t w, uint32_t h, gfx_fmt fmt,
                 gfx_tiling tiling, uint32_t* stride, size_t* size);

void gfx_bo_get(gfx_bo* bo);
void gfx_bo_put(gfx_bo* bo);
int  gfx_bo_map(gfx_bo* bo);
void gfx_bo_unmap(gfx_bo* bo);

int gfx_fill(gfx_bo* dst, gfx_rect rect, uint32_t color, uint32_t op_flags, gfx_fence* out);
int gfx_blit(gfx_bo* dst, gfx_rect rect, gfx_bo* src, gfx_vec src_pos, uint32_t op_flags, gfx_fence* out);
int gfx_flip(gfx_bo* fb);
int gfx_fence_wait(gfx_fence fence, uint64_t timeout_ns);