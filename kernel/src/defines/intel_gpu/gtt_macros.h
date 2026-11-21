#ifndef GTT_H
#define GTT_H

#define GTT_PAGE_SIZE      0x1000ULL
#define GTT_PAGE_MASK      (~(GTT_PAGE_SIZE - 1))

typedef u64 gen8_pte_t;

#define GEN8_PAGE_PRESENT  (1ULL << 0)
#define GEN8_PAGE_RW       (1ULL << 1)


#define PTE_PWT            (1ULL << 3)
#define PTE_PCD            (1ULL << 4)
#define PTE_PAT            (1ULL << 7)
#define PPAT_UNCACHED      (PTE_PWT | PTE_PCD)
#define PPAT_CACHED        PTE_PAT
#define PPAT_DISPLAY_ELLC  PTE_PCD


#define PPAT_AGE(x)        ((x) << 4)
#define PPAT_LLCeLLC       (3 << 2)
#define PPAT_LLCELLC       (2 << 2)
#define PPAT_LLC           (1 << 2)
#define PPAT_WB            (3 << 0)
#define PPAT_WT            (2 << 0)
#define PPAT_WC            (1 << 0)
#define PPAT_UC            (0 << 0)
#define PPAT_ENTRY(i, x)   ((u64)(x) << ((i) * 8))

#define GGTT_PTE_ADDR_MASK_GEN8  0x0000007FFFFFF000ULL
#define GGTT_PTE_ADDR_MASK_GEN12 0x00003FFFFFFFF000ULL

static inline gen8_pte_t ggtt_pte(u64 phys, u64 cache_bits)
{
    return (phys & GGTT_PTE_ADDR_MASK_GEN8) | cache_bits | GEN8_PAGE_PRESENT;
}

#endif