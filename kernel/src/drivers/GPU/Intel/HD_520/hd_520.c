#include "hd_520.h"
#include "arch/mm.h"
#include "asm/asm.h"
#include "debug/Logger.h"
#include "defines/mmio.h"
#include "drivers/GPU/Intel/HD_520/blit_cmds.h"
#include "drivers/GPU/Intel/HD_520/regs.h"
#include "drivers/GPU/Intel/gtt.h"
#include "drivers/GPU/Intel/igd.h"
#include "drivers/PCI/pci.h"
#include "drivers/PCI/pci_config_io.h"
#include "drivers/drivers.h"
#include "memory/pmm.h"
#include "mm/mm_arch.h"
#include "memops.h"
#include "requests.h"
#include "timer/time.h"
#include <stddef.h>
#include <stdint.h>


uint64_t gtt_mmio_addr_phys, gmadr_addr_phys;
volatile uint32_t* gtt_mmio_addr_virt;
volatile uint8_t* gmadr_addr_virt;
volatile ggtt_pte* ggtt_base;

gttptr_t fb_gtt_addr = 0;




static int fb_gtt_lookup(void* virt, gttptr_t* out) {
    uint64_t phys = (uintptr_t)virt - (uintptr_t)PHYS_2_HHDM(0);
    if (phys >= gmadr_addr_phys && phys < gmadr_addr_phys + GMADR_SIZE) {
        *out = phys - gmadr_addr_phys;
        return 0;
    }
    for (size_t i = 0; i < GGTT_PAGE_AMOUNT; i++) {
        ggtt_pte pte = ggtt_base[i];
        if ((pte & GGTT_PRESENT_BIT) &&
            (pte & GGTT_PTE_ADDR_MASK) == (phys & GGTT_PTE_ADDR_MASK)) {
            *out = (gttptr_t)i * GTT_PAGE_SIZE + (phys & 0xFFF);
            return 0;
        }
    }
    return -1;
}




static inline void igpu_mmio_write(uintptr_t offset, uint32_t data) {
    *(volatile uint32_t *)((uintptr_t)gtt_mmio_addr_virt + offset) = data;
}

static inline uint32_t igpu_mmio_read(uintptr_t offset) {
    return *(volatile uint32_t *)((uintptr_t)gtt_mmio_addr_virt + offset);
}



uint8_t test_cursor[] ={
    #embed "test_cursor.rgba"
};

volatile gttptr_t cursor_gtt_addr = 0;


static inline void cursor_move(int x, int y)
{
    mmio_write32((uintptr_t)gtt_mmio_addr_virt + CUR_POS_A, CUR_POS(x, y));
    mmio_write32((uintptr_t)gtt_mmio_addr_virt + CUR_BASE_A, cursor_gtt_addr);
}

int init_mouse_plane(){

    physptr_t cursor_pages = pmm_alloc_pages(4);//16kb
    if(!cursor_pages) {
        Sys_Error("cannot alloc cursor ph pages");
        return -1;
    }

    cursor_gtt_addr = ggtt_alloc_pages(4);//16kb
    if(!cursor_gtt_addr) {
        Sys_Error("cannot alloc cursor gtt mappings");
        return -1;
    }

    ggtt_map_pages(
        cursor_gtt_addr,
        cursor_pages,
        4
    );

    memcpy(
        PHYS_2_HHDM(cursor_pages),
        test_cursor,
        4 * PAGE_SIZE_4K
    );
   
    mmio_write32(
        (uintptr_t)gtt_mmio_addr_virt + CUR_BUF_CFG_A,
        CUR_BUF_CFG_VAL(446)
    );

    mmio_write32(
        (uintptr_t)gtt_mmio_addr_virt + CUR_WM_A(0),
        CUR_WM_L0_2LINES
    );

    mmio_write32(
        (uintptr_t)gtt_mmio_addr_virt + CUR_WM_A(1),
        0
    );

    mmio_write32(
        (uintptr_t)gtt_mmio_addr_virt + CUR_WM_TRANS_A,
        0
    );


    mmio_write32(
        (uintptr_t)gtt_mmio_addr_virt + CUR_CNTR_A,
        CUR_MODE_64_ARGB
    );

    mmio_write32(
        (uintptr_t)gtt_mmio_addr_virt + CUR_POS_A,
        CUR_POS(0, 0)
    );

    mmio_write32(
        (uintptr_t)gtt_mmio_addr_virt + CUR_BASE_A,
        cursor_gtt_addr
    );

    for (int y = 0; y < 100; y+=10) {
        for (int x = 0; x < 100; x+=10) {
            cursor_move(x, y);
            sleep_ms(5);
        }
    }

    Sys_Debug("Mouse Plane initialized\n");
}


#define BLIT_RINGBUFF_PAGE_COUNT 16

volatile gttptr_t blit_ringbuff_gtt_addr = 0;
static uint32_t* blit_ring_virt;


static inline int bcs_forcewake() {
    igpu_mmio_write(FW_BCS_WRITE_ADDR, FW_BCS_WRITE_DATA);
    for (int i = 0; i < 100000; i++) {
        if (FW_BCS_ACKED(igpu_mmio_read(FW_BCS_POLL_ADDR))) return 0;
        
        cpu_relax();
    }
    return -1;
}


int init_blit_engine() {
    physptr_t ringbuff_pages = pmm_alloc_pages(BLIT_RINGBUFF_PAGE_COUNT);//64kb
    if(!ringbuff_pages) {
        Sys_Error("cannot alloc BCS ring ph pages");
        return -1;
    }

    blit_ringbuff_gtt_addr = ggtt_alloc_pages(BLIT_RINGBUFF_PAGE_COUNT);
    if(!blit_ringbuff_gtt_addr) {
        Sys_Error("cannot alloc BCS ring gtt mappings");
        return -1;
    }

    ggtt_map_pages(
        blit_ringbuff_gtt_addr,
        ringbuff_pages,
        BLIT_RINGBUFF_PAGE_COUNT
    );

    blit_ring_virt = (uint32_t*)PHYS_2_HHDM(ringbuff_pages);


    if (bcs_forcewake()) { 
        Sys_Error("BCS forcewake timeout"); 
        return -1; 
    }

    igpu_mmio_write(BCS_RINGBUFF_CONTROL, 0);//stoptobesure
    for (int i = 0; i < 100000; i++) {
        if(igpu_mmio_read(BCS_MI_MODE) & MI_MODE_RINGS_IDLE_FLAG) {
            break;
        }
        
        cpu_relax();
    }

    igpu_mmio_write(BCS_RINGBUFF_HEAD, 0);
    igpu_mmio_write(BCS_RINGBUFF_TAIL, 0);
    igpu_mmio_write(BCS_RINGBUFF_START, blit_ringbuff_gtt_addr);

    igpu_mmio_write(BCS_RINGBUFF_CONTROL, ((BLIT_RINGBUFF_PAGE_COUNT - 1)*4096) | 1);

    if (igpu_mmio_read(BCS_RINGBUFF_START) != (uint32_t)blit_ringbuff_gtt_addr) {
        Sys_Error("BCS ring start didn't update\n");
        return -1;
    }

    Sys_Debug("BLIT Engine started\n");
    return 0;
}


#define QWORD_ALIGN(n)  (((n) + 7u) & ~7u)
#define BLIT_RING_SIZE   (BLIT_RINGBUFF_PAGE_COUNT * 4096u)
#define RING_ADDR_MASK   0x001FFFFCu   // HEAD/TAIL offset bits [20:2]
#define MI_NOOP          0u

int ringbuff_push(uint32_t* data, size_t dwords_amount) {
    size_t padded = (dwords_amount + 1) & ~(size_t)1;       // stay qword aligned
    uint32_t bytes = padded * 4;

    uint32_t head = igpu_mmio_read(BCS_RINGBUFF_HEAD) & RING_ADDR_MASK;
    uint32_t tail = igpu_mmio_read(BCS_RINGBUFF_TAIL) & RING_ADDR_MASK;

    uint32_t space = (head - tail - 8) & (BLIT_RING_SIZE - 1);  // keep 8B gap
    if (bytes > space)
        return -1;

    uint32_t idx  = tail / 4;
    uint32_t mask = BLIT_RING_SIZE / 4 - 1;

    for (size_t i = 0; i < padded; i++) {
        uint32_t slot = (idx + i) & mask;
        blit_ring_virt[slot] = (i < dwords_amount) ? data[i] : MI_NOOP;
    }

    igpu_mmio_write(BCS_RINGBUFF_TAIL, (tail + bytes) & (BLIT_RING_SIZE - 1));
    return 0;
}


int hd520_init(uint8_t bus, uint8_t device, uint8_t function) {
    gtt_mmio_addr_virt = (volatile uint32_t*)pci_map_bar(
        bus, device, function, IGD_BAR_GTTMMADR, GTTMMIO_PAGE_AMOUNT,
        MMIO_FLAGS, &gtt_mmio_addr_phys
    );

    gmadr_addr_virt = (volatile uint8_t*)pci_map_bar(
        bus, device, function, IGD_BAR_GMADR, GMADR_PAGE_AMOUNT,
        MMIO_FLAGS, &gmadr_addr_phys
    );

    if (!gtt_mmio_addr_virt || !gmadr_addr_virt) {
        Sys_Error("BAR map failed\n");
        return -1;
    }
    ggtt_base = (volatile ggtt_pte*)((uintptr_t)gtt_mmio_addr_virt + GTTMMIO_GGTT_OFFSET);

    Sys_Info("GTTMMADR %p -> %p, GMADR %p -> %p\n",
        (void*)gtt_mmio_addr_phys, (void*)gtt_mmio_addr_virt,
        (void*)gmadr_addr_phys, (void*)gmadr_addr_virt
    );

    uint32_t ggc  = pci_config_read32(bus, device, function, IGD_PCI_CFG_GGC) & 0xFFFF;
    uint32_t bdsm = pci_config_read32(bus, device, function, IGD_PCI_CFG_BDSM);

    uint32_t gms = (ggc >> 8) & 0xFF;
    size_t stolen_bytes = 0;
    if (gms <= 0x10)
        stolen_bytes = (size_t)gms * 32 * 1024 * 1024;
    else if (gms >= 0xF0 && gms <= 0xFE)
        stolen_bytes = (size_t)(gms - 0xEF) * 4 * 1024 * 1024;

    size_t stolen_pages = stolen_bytes >> GGTT_PTE_PFN_SHIFT;
    if (!stolen_pages) {
        Sys_Error("invalid GGC (0x%x)\n", ggc);
        return -1;
    }

    uint64_t stolen_phys = bdsm & 0xFFF00000;
    size_t stolen_base = (size_t)-1;

    for (size_t i = 0; i < GGTT_PAGE_AMOUNT; i++) {// find the stolen mem mappings
        ggtt_pte pte = ggtt_base[i];
        if ((pte & GGTT_PRESENT_BIT) &&
            (pte & GGTT_PTE_ADDR_MASK) == stolen_phys) {
            stolen_base = i;
            break;
        }
    }

    if (stolen_base == (size_t)-1) {
        Sys_Error("GGTT stolen map borked (phys=0x%lx)\n", stolen_phys);
        return -1;
    }

    ggtt_alloc_init(stolen_base, stolen_pages);

    if (framebuffer_request.response && framebuffer_request.response->framebuffer_count) {
        void* fbv = framebuffer_request.response->framebuffers[0]->address;
        if (fb_gtt_lookup(fbv, &fb_gtt_addr))
            Sys_Error("fb not found in GGTT\n");
        else
            Sys_Debug("fb gtt addr: %lx\n", (unsigned long)fb_gtt_addr);
    } else {
        Sys_Error("no fb for gtt lookup\n");
    }

    init_mouse_plane();

    init_blit_engine();

    Sys_Debug("gpu initialized?!?!?!!\n");
    return 0;
}

REGISTER_PCI_DRIVER(
    hd520_janky_ass_driver, hd520_init, 0x8086, 0x1916
);