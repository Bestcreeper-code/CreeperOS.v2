#pragma once

#include "drivers/GPU/Intel/gtt.h"
#include <stddef.h>
#include <stdint.h>

#define BLT_WRITE_RGBA    (3u << 20)
#define BLT_DEPTH_32      (3u << 24)
#define BLT_ROP_PATCOPY   (0xF0u << 16)
#define BLT_ROP_SRCCOPY   (0xCCu << 16)

#define XY_COLOR_BLT_CMD  ((2u << 29) | (0x50u << 22) | BLT_WRITE_RGBA | 5u)  // 7 dwords
#define XY_SRC_COPY_CMD   ((2u << 29) | (0x53u << 22) | BLT_WRITE_RGBA | 8u)  // 10 dwords
#define MI_FLUSH_DW_STORE ((0x26u << 23) | 2u | (1u << 14))                   // 4 dwords
#define MI_FLUSH_DW_GTT   (1u << 2)

#define XY_COLOR_BLT_DWORDS  7
#define XY_SRC_COPY_DWORDS   10
#define MI_FLUSH_DW_DWORDS   4


static inline size_t blt_build_fill(
    uint32_t* buf, gttptr_t dst, uint32_t pitch,
    int x1, int y1, int x2, int y2, uint32_t color
) {
    buf[0] = XY_COLOR_BLT_CMD;
    buf[1] = BLT_DEPTH_32 | BLT_ROP_PATCOPY | pitch;
    buf[2] = ((uint32_t)y1 << 16) | (uint32_t)x1;
    buf[3] = ((uint32_t)y2 << 16) | (uint32_t)x2;
    buf[4] = (uint32_t)dst;
    buf[5] = (uint32_t)((uint64_t)dst >> 32);
    buf[6] = color;
    return XY_COLOR_BLT_DWORDS;
}

static inline size_t blt_build_copy(
    uint32_t* buf,
    gttptr_t dst, uint32_t dest_pitch, int det_x, int dest_y,
    gttptr_t src, uint32_t src_pitch, int src_x, int src_y,
    int w, int h
) {
    buf[0] = XY_SRC_COPY_CMD;
    buf[1] = BLT_DEPTH_32 | BLT_ROP_SRCCOPY | dest_pitch;
    buf[2] = ((uint32_t)dest_y << 16) | (uint32_t)det_x;
    buf[3] = ((uint32_t)(dest_y + h) << 16) | (uint32_t)(det_x + w);
    buf[4] = (uint32_t)dst;
    buf[5] = (uint32_t)((uint64_t)dst >> 32);
    buf[6] = ((uint32_t)src_y << 16) | (uint32_t)src_x;
    buf[7] = src_pitch;
    buf[8] = (uint32_t)src;
    buf[9] = (uint32_t)((uint64_t)src >> 32);
    return XY_SRC_COPY_DWORDS;
}

static inline size_t blt_build_flush_store(uint32_t* c, gttptr_t addr, uint32_t value) {
    c[0] = MI_FLUSH_DW_STORE;
    c[1] = (uint32_t)addr | MI_FLUSH_DW_GTT;
    c[2] = (uint32_t)((uint64_t)addr >> 32);
    c[3] = value;
    return MI_FLUSH_DW_DWORDS;
}