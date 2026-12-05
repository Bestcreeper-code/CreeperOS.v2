#include "drivers/GPU/Intel/gtt.h"
#include "arch/mm.h"
#include "debug/Logger.h"
#include "defines/compiler_defs.h"
#include "defines/container_of.h"
#include "drivers/GPU/Intel/Gen9_IGPU/gen9_igpu.h"
#include "drivers/GPU/Intel/igd.h"
#include "memory/freelist.h"
#include "memory/pmm.h"
#include "requests.h"
#include "memops.h"
#include <stddef.h>
#include <stdint.h>


struct freelist_space ggtt_alloc_space;
struct freelist_range ggtt_fl_range[1024];


void ggtt_alloc_init(size_t stolen_base, size_t stolen_pages) {
    freelist_init(
        &ggtt_alloc_space,
        (uintptr_t)ggtt_fl_range,
        sizeof(ggtt_fl_range)
    );

    size_t stolen_end = stolen_base + stolen_pages;

    if (stolen_base > 0)
        freelist_add_range(&ggtt_alloc_space, 0, stolen_base);
    if (GGTT_PAGE_AMOUNT > stolen_end)
        freelist_add_range(&ggtt_alloc_space, stolen_end, GGTT_PAGE_AMOUNT - stolen_end);

    Sys_Debug("ggtt allocator ranges:\n");
    for (struct list_head* nod = ggtt_alloc_space.head.next; nod; nod = nod->next) {
        struct freelist_range* r = container_of(nod, struct freelist_range, node);
        Sys_Debug("  free idx:%lx count:%lx\n", r->base, r->size);
    }
}

gttptr_t ggtt_alloc_pages(size_t count) {
    return freelist_alloc(&ggtt_alloc_space, count) * GTT_PAGE_SIZE;
}



void ggtt_free_pages(gttptr_t index, size_t count) {
    freelist_add_range(&ggtt_alloc_space, index, count);
}



void ggtt_map_page(gttptr_t pageptr, physptr_t phys_ptr) {
    ggtt_base[pageptr >> GGTT_PTE_PFN_SHIFT] =
            GGTT_PRESENT_BIT | (phys_ptr & GGTT_PTE_ADDR_MASK);
}

void ggtt_map_pages(gttptr_t pageptr, physptr_t phys_ptr, size_t count) {
    for(size_t i = 0; i < count; i++) {
        ggtt_map_page(
            pageptr + (i * GTT_PAGE_SIZE),
            phys_ptr + (i * PAGE_SIZE_4K)
        );
    }
}



texture ggtt_load_texture(void* buffer, size_t size) {
    texture tex = {0};
    size_t pages = (size + PAGE_SIZE_4K - 1) / PAGE_SIZE_4K;
    if (!pages)
        return tex;

    physptr_t phys = pmm_alloc_pages(pages);
    if (!phys) {
        Sys_Error("ggtt_load_texture: cannot alloc phys pages\n");
        return tex;
    }

    gttptr_t gtt = ggtt_alloc_pages(pages);
    if (!gtt) {
        Sys_Error("ggtt_load_texture: cannot alloc gtt pages\n");
        return tex;
    }

    ggtt_map_pages(gtt, phys, pages);
    memcpy(PHYS_2_HHDM(phys), buffer, size);

    tex.gttaddr = gtt;
    tex.phys = phys;
    return tex;
}