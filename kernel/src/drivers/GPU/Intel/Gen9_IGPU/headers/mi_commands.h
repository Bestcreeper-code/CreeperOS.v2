#pragma once
#include <stddef.h>
#include "cmd_common.h"
#include "drivers/GPU/Intel/gtt.h"


#define MI_NOOP 0





#define MI_FLUSH_DW MI_OP(0x26)
#define MI_FLUSH_DW_DWORDS 4
#define MI_FLUSH_DW_POSTSYNC_NONE  (0u << 14)
#define MI_FLUSH_DW_POSTSYNC_STORE (1u << 14)
#define MI_FLUSH_DW_GTT (1u << 2)

#define MI_FLUSH_DW_STORE \
    (MI_FLUSH_DW | MI_FLUSH_DW_POSTSYNC_STORE | CMD_LEN(MI_FLUSH_DW_DWORDS))

static inline size_t mi_build_flush_store(uint32_t* buff, gttptr_t addr, uint32_t value)
{
    buff[0] = MI_FLUSH_DW_STORE;
    buff[1] = (uint32_t)addr | MI_FLUSH_DW_GTT;
    buff[2] = (uint32_t)(addr >> 32);
    buff[3] = value;
    return MI_FLUSH_DW_DWORDS;ui
}