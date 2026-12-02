#pragma once
#include <stddef.h>
#include "cmd_common.h"
#include "drivers/GPU/Intel/gtt.h"


#define BLT_XY_COLOR_BLT BLT_OP(0x50)
#define BLT_XY_COLOR_BLT_DWORDS 7
#define BLT_XY_COLOR_BLT_CMD(blt_write_colormask) \
    (BLT_XY_COLOR_BLT | blt_write_colormask | CMD_LEN(BLT_XY_COLOR_BLT_DWORDS))

#define BLT_XY_SRC_COPY_BLT BLT_OP(0x53)
#define BLT_XY_SRC_COPY_BLT_DWORDS 10
#define BLT_XY_SRC_COPY_BLT_CMD(blt_write_colormask) \
    (BLT_XY_SRC_COPY_BLT | blt_write_colormask | CMD_LEN(BLT_XY_SRC_COPY_BLT_DWORDS))









#define BLT_WRITE_ALPHA (1u << 21)
#define BLT_WRITE_RGB (1u << 20)
#define BLT_WRITE_RGBA (BLT_WRITE_ALPHA | BLT_WRITE_RGB)

#define BLT_DEPTH_8 (0u << 24)
#define BLT_DEPTH_16_565 (1u << 24)
#define BLT_DEPTH_16_1555 (2u << 24)
#define BLT_DEPTH_32 (3u << 24)
#define BLT_ROP_PATCOPY (0xF0u << 16)
#define BLT_ROP_SRCCOPY (0xCCu << 16)
#define BLT_PITCH_MASK 0xFFFFu

#define BLT_XY(x, y)  ((((uint32_t)(y)) << 16) | ((uint32_t)(x) & 0xFFFFu))











static inline size_t blt_fill_build(
    uint32_t* buff, uint32_t blt_write_colormask, gttptr_t dst, uint32_t pitch,
    int x1, int y1, int x2, int y2, uint32_t color)
{
    buff[0] = BLT_XY_COLOR_BLT_CMD(blt_write_colormask);
    buff[1] = BLT_DEPTH_32 | BLT_ROP_PATCOPY | (pitch & BLT_PITCH_MASK);
    buff[2] = BLT_XY(x1, y1);
    buff[3] = BLT_XY(x2, y2);
    buff[4] = (uint32_t)dst;
    buff[5] = (uint32_t)((uint64_t)dst >> 32);
    buff[6] = color;
    return BLT_XY_COLOR_BLT_DWORDS;
}



static inline size_t blt_copy_build(
    uint32_t* buff, uint32_t blt_write_colormask,
    gttptr_t dst, uint32_t dst_pitch, int dst_x, int dst_y,
    gttptr_t src, uint32_t src_pitch, int src_x, int src_y,
    int w, int h)
{
    buff[0] = BLT_XY_SRC_COPY_BLT_CMD(blt_write_colormask);
    buff[1] = BLT_DEPTH_32 | BLT_ROP_SRCCOPY | (dst_pitch & BLT_PITCH_MASK);
    buff[2] = BLT_XY(dst_x, dst_y);
    buff[3] = BLT_XY(dst_x + w, dst_y + h);
    buff[4] = (uint32_t)dst;
    buff[5] = (uint32_t)((uint64_t)dst >> 32);
    buff[6] = BLT_XY(src_x, src_y);
    buff[7] = src_pitch;
    buff[8] = (uint32_t)src;
    buff[9] = (uint32_t)((uint64_t)src >> 32);
    return BLT_XY_SRC_COPY_BLT_DWORDS;
}