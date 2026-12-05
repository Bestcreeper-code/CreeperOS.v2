#pragma once

#include "drivers/GPU/Intel/Gen9_IGPU/gen9_igpu.h"
#include <stdint.h>

//bcs/blit
//32 bits
#define BCS_RINGBUFF_TAIL 0x22030
#define BCS_RINGBUFF_HEAD 0x22034
#define BCS_RINGBUFF_CONTROL 0x2203C
#define BCS_RINGBUFF_START 0x22038

#define BCS_MI_MODE 0x2209C

#define MI_MODE_RINGS_IDLE_FLAG (1 << 9)


#define FW_BCS_WRITE_ADDR      0xa188u        // forcewake register

#define FW_BCS_KERNEL_BIT      (1u << 0)      // kernel wake
#define FW_BCS_WRITE_DATA      ((FW_BCS_KERNEL_BIT << 16) | FW_BCS_KERNEL_BIT)
#define FW_BCS_RELEASE_DATA    (FW_BCS_KERNEL_BIT << 16)

#define FW_BCS_POLL_ADDR       0x130044u      // forcewake ACK register
#define FW_BCS_ACK_MASK        FW_BCS_KERNEL_BIT
#define FW_BCS_ACKED(v)        (((v) & FW_BCS_ACK_MASK) != 0u)

















//cursor bs
#define CUR_A_BASE         0x70080u
#define CUR_CNTR_A         (CUR_A_BASE + 0x00u)
#define CUR_BASE_A         (CUR_A_BASE + 0x04u)
#define CUR_POS_A          (CUR_A_BASE + 0x08u)
#define CUR_FBC_CTL_A      (CUR_A_BASE + 0x20u)

#define CUR_WM_A0          0x70140u
#define CUR_WM_A(lvl)      (CUR_WM_A0 + 4u * (lvl))
#define CUR_WM_TRANS_A     0x70168u
#define CUR_BUF_CFG_A      0x7017cu

//64x64 ARGB8888 
#define CUR_MODE_DISABLE   0x00u
#define CUR_MODE_64_ARGB   0x27u          // 64x64, 32bpp, ARGB 

#define CUR_FBC_SQUARE     0u             // 64x64 needs no FBC 

#define CUR_DDB_BLOCKS     32u            // 64*64*4 / 512 

// CUR_BUF_CFG_A: 32 blocks starting at 'start' (end exclusive = start+32) 
#define CUR_BUF_CFG_VAL(start) \
    (((uint32_t)((start) + CUR_DDB_BLOCKS - 1u) << 16) | \
     ((uint32_t)(start) & 0x1fffu))

// CUR_WM_A(0): enable | lines<<14 | blocks, bit31 = enable 
#define CUR_WM_EN          (1u << 31)
#define CUR_WM_VAL(lines) \
    (CUR_WM_EN | (((uint32_t)(lines) & 0x3fffu) << 14) | CUR_DDB_BLOCKS)

#define CUR_WM_L0_2LINES   0x80008020u    // enable, 2 lines, 32 blocks 

//relative to pipe origin
#define CUR_POS_X_SIGN     (1u << 15)
#define CUR_POS_Y_SIGN     (1u << 31)
#define CUR_POS_ABS(v)     ((v) < 0 ? -(v) : (v))

#define CUR_POS(x, y) \
    (((y) < 0 ? CUR_POS_Y_SIGN : 0u) | \
     (((uint32_t)CUR_POS_ABS(y) & 0x7fffu) << 16) | \
     ((x) < 0 ? CUR_POS_X_SIGN : 0u) | \
     ((uint32_t)CUR_POS_ABS(x) & 0x7fffu))












