#pragma once

#include "arch/mm.h"

#define GTTMMIO_SIZE 0x1000000 // 16MB
#define GTTMMIO_PAGE_AMOUNT (GTTMMIO_SIZE/PAGE_SIZE_4K)
#define GTTMMIO_GGTT_OFFSET 0x800000 // 8MB+

#define GMADR_SIZE 0x10000000 // 256 MB
#define GMADR_PAGE_AMOUNT (GMADR_SIZE / 0x1000)

enum igd_bar {
    IGD_BAR_GTTMMADR = 0,   // 64b MMIO
    IGD_BAR_GMADR = 2,  // 64b MMIO
    IGD_BAR_IOBAR = 4,  // I/O ports
};

enum igd_pci_cfg {
    IGD_PCI_CFG_GGC  = 0x50,  //GMS [15:8], GGMS [7:6]
    IGD_PCI_CFG_BDSM = 0x5C,  //stolen base[31:20]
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


