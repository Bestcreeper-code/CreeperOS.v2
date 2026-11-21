#pragma once

#include "arch/mm.h"

#define GTTMMIO_SIZE 0x1000000
#define GTTMMIO_PAGE_AMOUNT (GTTMMIO_SIZE/PAGE_SIZE_4K)


enum igd_bar {
    IGD_BAR_GTTMMADR = 0,   // 64b MMIO ,16 MB
    IGD_BAR_GMADR = 2,  // 64b MMIO
    IGD_BAR_IOBAR = 4,  // I/O ports
};


enum igd_mmio {
    IGD_MMIO_RENDER_BASE    = 0x02000,
    IGD_MMIO_BLT_BASE   = 0x22000,
    IGD_MMIO_DISPLAY_BASE   = 0x60000,
    IGD_MMIO_PIPE_A = 0x70000,
    IGD_MMIO_PIPE_B = 0x71000,
    IGD_MMIO_PIPE_C = 0x72000,
    IGD_MMIO_GGTT_OFFSET    = 0x800000,
};