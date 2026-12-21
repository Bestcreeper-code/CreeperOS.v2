#include "gfx/gfx.h"
#include "defines/atomic.h"
#include "defines/err_codes.h"

#define GFX_MAX_DEVS 4

static gfx_dev* devs[GFX_MAX_DEVS];
static int default_dev_idx = 0;
static lock_t devs_lock;

int gfx_register_dev(gfx_dev* dev)
{
    if (!dev) return -E_INVAL;
    spin_lock(&devs_lock);
    for (int i = 0; i < GFX_MAX_DEVS; i++) {
        if (!devs[i]) {
            devs[i] = dev;
            spin_unlock(&devs_lock);
            return 0;
        }
    }
    spin_unlock(&devs_lock);
    return -E_NOSPC;
}

void gfx_unregister_dev(gfx_dev* dev)
{
    spin_lock(&devs_lock);
    for (int i = 0; i < GFX_MAX_DEVS; i++)
        if (devs[i] == dev) devs[i] = NULL;
    spin_unlock(&devs_lock);
}

gfx_dev* gfx_default_dev()
{
    return devs[default_dev_idx];
}

static gfx_fence gfx_fence_max(gfx_fence a, gfx_fence b)
{
    if (gfx_fence_is_none(a)) return b;
    if (gfx_fence_is_none(b)) return a;
    if (a.dev != b.dev || a.ring != b.ring) return b;
    return a.seq > b.seq ? a : b;
}

int gfx_fence_wait(gfx_fence fence, uint64_t timeout_ns)
{
    if (gfx_fence_is_none(fence)) return 0;
    return fence.dev->ops->fence_wait(fence.dev, fence, timeout_ns);
}

int gfx_bo_create(
    gfx_dev* dev, uint32_t w, uint32_t h, gfx_fmt fmt,
    gfx_tiling tiling, uint32_t flags, gfx_cache cache,
    gfx_bo** out
) {
    if (!dev || !out) return -E_INVAL;
    if (!w || !h || w > dev->info.max_width || h > dev->info.max_height) return -E_INVAL;
    if (!gfx_supports(dev, fmt, tiling)) return -E_INVAL;
    if ((flags & GFX_BO_MAPPED) && !dev->ops->bo_map) return -E_NODEV;

    gfx_bo* bo = dev->ops->bo_create(dev, w, h, fmt, tiling, flags, cache);
    if (!bo) return -E_NOMEM;

    bo->dev = dev;
    bo->refcount = 1;
    spinlock_init(&bo->lock);

    if (flags & GFX_BO_MAPPED) {
        int err = dev->ops->bo_map(dev, bo);
        if (err < 0) {
            dev->ops->bo_destroy(dev, bo);
            return err;
        }
    }


    *out = bo;
    return 0;
}

void gfx_bo_get(gfx_bo* bo)
{
    atomic_inc(&bo->refcount);
}

void gfx_bo_put(gfx_bo* bo)
{
    if (!atomic_dec_and_test(&bo->refcount)) return;

    gfx_dev* dev = bo->dev;
    gfx_fence_wait(bo->last_write, UINT64_MAX);
    gfx_fence_wait(bo->last_read, UINT64_MAX);

    if (dev->ops->bo_unbind) dev->ops->bo_unbind(dev, bo);
    if (bo->kaddr && dev->ops->bo_unmap) dev->ops->bo_unmap(dev, bo);
    dev->ops->bo_destroy(dev, bo);
}

int gfx_bo_map(gfx_bo* bo)
{
    if (bo->kaddr) return 0;
    if (!bo->dev->ops->bo_map) return -E_NODEV;
    return bo->dev->ops->bo_map(bo->dev, bo);
}

void gfx_bo_unmap(gfx_bo* bo)
{
    if (!bo->kaddr) return;
    if (bo->dev->ops->bo_unmap) bo->dev->ops->bo_unmap(bo->dev, bo);
}

int gfx_fill(gfx_bo* dst, gfx_rect rect, uint32_t color, uint32_t op_flags,
             gfx_fence* out)
{
    gfx_dev* dev = dst->dev;

    if (!gfx_has(dev, GFX_CAP_FILL) || !dev->ops->fill) return -E_NOSYS;
    if (!gfx_rect_valid(rect, dst->width, dst->height)) return -E_INVAL;

    spin_lock(&dev->submit_lock);
    int err = dev->ops->bo_bind ? dev->ops->bo_bind(dev, dst) : 0;
    gfx_fence fence = GFX_FENCE_NONE;
    if (err >= 0) fence = dev->ops->fill(dev, dst, rect, color, op_flags);
    spin_unlock(&dev->submit_lock);
    if (err < 0) return err;

    spin_lock(&dst->lock);
    dst->last_write = fence;
    spin_unlock(&dst->lock);

    if (out) *out = fence;
    return 0;
}

int gfx_blit(gfx_bo* dst, gfx_rect rect, gfx_bo* src, gfx_vec src_pos,
             uint32_t op_flags, gfx_fence* out)
{
    gfx_dev* dev = dst->dev;
    gfx_rect srect = { src_pos.x, src_pos.y, rect.w, rect.h };

    if (src->dev != dev) return -E_XDEV;
    if (!gfx_has(dev, GFX_CAP_BLIT) || !dev->ops->blit) return -E_NOSYS;
    if (!gfx_rect_valid(rect, dst->width, dst->height)) return -E_INVAL;
    if (!gfx_rect_valid(srect, src->width, src->height)) return -E_INVAL;

    spin_lock(&dev->submit_lock);
    int err = 0;
    if (dev->ops->bo_bind) {
        err = dev->ops->bo_bind(dev, dst);
        if (err >= 0) err = dev->ops->bo_bind(dev, src);
    }
    gfx_fence f = GFX_FENCE_NONE;
    if (err >= 0) f = dev->ops->blit(dev, dst, rect, src, src_pos, op_flags);
    spin_unlock(&dev->submit_lock);
    if (err < 0) return err;

    spin_lock(&dst->lock);
    dst->last_write = f;
    spin_unlock(&dst->lock);

    spin_lock(&src->lock);
    src->last_read = gfx_fence_max(src->last_read, f);
    spin_unlock(&src->lock);

    if (out) *out = f;
    return 0;
}

int gfx_flip(gfx_bo* fb)
{
    gfx_dev* dev = fb->dev;

    if (!(fb->flags & GFX_BO_SCANOUT)) return -E_INVAL;
    if (!gfx_has(dev, GFX_CAP_FLIP) || !dev->ops->flip) return -E_NOSYS;

    spin_lock(&fb->lock);
    gfx_fence w = fb->last_write;
    spin_unlock(&fb->lock);
    gfx_fence_wait(w, UINT64_MAX);

    spin_lock(&dev->submit_lock);
    int err = dev->ops->bo_bind ? dev->ops->bo_bind(dev, fb) : 0;
    if (err >= 0) err = dev->ops->flip(dev, fb);
    spin_unlock(&dev->submit_lock);
    return err;
}