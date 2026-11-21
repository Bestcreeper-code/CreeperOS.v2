#include "hd_520.h"
#include "arch/mm.h"
#include "debug/Logger.h"
#include "drivers/GPU/Intel/igd.h"
#include "drivers/PCI/pci.h"
#include "drivers/PCI/pci_config_io.h"
#include "drivers/drivers.h"
#include "memory/memory.h"
#include "memory/pmm.h"
#include "mm/mm_arch.h"
#include <stdint.h>

physptr_t gtt_mmio_addr_phys;
volatile uint32_t* gtt_mmio_addr_virt;

// --- Known Gen9 / HD 520 MMIO Register Offsets ---
#define IGD_REG_GT_DRIVER_S    0x138124 // Power well / driver status register
#define IGD_REG_GTIMR          0x02054  // GT Interrupt Mask Register
#define IGD_REG_GFX_MODE       0x0229c  // GFX Mode control register

// MMIO Access Helpers
#define IGD_READ32(reg)      (*(volatile uint32_t*)((uintptr_t)gtt_mmio_addr_virt + (reg)))
#define IGD_WRITE32(reg, val) (*(volatile uint32_t*)((uintptr_t)gtt_mmio_addr_virt + (reg)) = (val))

/**
 * @brief Runs sanity checks and reads known Gen9 IGD MMIO registers.
 */
int hd520_run_register_tests(void) {
    Sys_Info("[HD520] Running MMIO register validation tests...");

    if (!gtt_mmio_addr_virt) {
        Sys_Error("[HD520] Test Failed: GTT MMIO virtual address is NULL!");
        return -1;
    }

    // Test 1: Read GT Driver Status Register
    uint32_t gt_status = IGD_READ32(IGD_REG_GT_DRIVER_S);
    Sys_Info("[HD520] [Test] GT Driver Status (0x138124): 0x%x", gt_status);

    // Test 2: Read GT Interrupt Mask Register
    uint32_t gtimr = IGD_READ32(IGD_REG_GTIMR);
    Sys_Info("[HD520] [Test] GT Interrupt Mask (0x02054): 0x%x", gtimr);

    // Validation checks
    if (gt_status == 0xFFFFFFFF || gt_status == 0x00000000) {
        Sys_Warning("[HD520] [Test] Warning: GT status read returned 0x%x. Device might be powered down or unmapped.", gt_status);
    } else {
        Sys_Info("[HD520] [Test] MMIO register read tests passed successfully.");
    }

    return 0;
}
#define IGD_REG_PIPE_A_CONF 0x70008
#define IGD_READ32(reg)     (*(volatile uint32_t*)((uintptr_t)gtt_mmio_addr_virt + (reg)))

int hd520_test_display_mmio(void) {
    uint32_t pipe_a_conf = IGD_READ32(IGD_REG_PIPE_A_CONF);
    
    Sys_Info("[HD520] Pipe A Conf (0x70008): 0x%x", pipe_a_conf);

    if (pipe_a_conf & 0x80000000) {
        Sys_Info("[HD520] Success: Display MMIO is active and Pipe A is enabled!");
        return 0;
    } else {
        Sys_Warning("[HD520] Warning: Pipe A is disabled or MMIO read returned 0. Check your BAR address mask or page mapping.");
        return -1;
    }
}
int hd520_init(uint8_t bus, uint8_t device, uint8_t function) {
    gtt_mmio_addr_phys = 
            pci_config_read_bar64(bus, device, function, IGD_BAR_GTTMMADR);

    Sys_Info("GTT/MMIO at %p", gtt_mmio_addr_phys);

    uintptr_t va = kvma_alloc(GTTMMIO_PAGE_AMOUNT);

    map_4k_pages(
        PHYS_2_HHDM(kernel_pagedir_phys),
        va, gtt_mmio_addr_phys,
        GTTMMIO_PAGE_AMOUNT,
        PTE_CACHE_DIS | PTE_WRITABLE | PTE_NX | PTE_PWT
    );

    // CRITICAL FIX: Assign virtual address to the global pointer so MMIO works
    gtt_mmio_addr_virt = (volatile uint32_t*)va;

    // Execute register tests after mapping
    hd520_run_register_tests();
    hd520_test_display_mmio();
    return 0;
} 

REGISTER_PCI_DRIVER(hd_520, hd520_init, 0x8086, 0x1916);