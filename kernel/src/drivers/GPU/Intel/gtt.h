#pragma once


#include "memory/pmm.h"
#include <stddef.h>
#include <stdint.h>


#define GGTT_PRESENT_BIT 1<<0
#define GGTT_PTE_PFN_SHIFT   12

#define GTT_PAGE_SIZE 0x1000ULL
#define GTT_PAGE_MASK (~(GTT_PAGE_SIZE - 1))

#define GGTT_PTE_ADDR_MASK 0x7FFFFFF000ULL //38:12

#define GGTT_SIZE (GTTMMIO_SIZE - GTTMMIO_GGTT_OFFSET)  // 8MB
#define GGTT_ENTRY_SIZE 8
#define GGTT_PAGE_AMOUNT (GGTT_SIZE / GGTT_ENTRY_SIZE)

typedef uintptr_t gttptr_t;
typedef uint64_t ggtt_pte;
    
static inline gttptr_t ggtt_pte_addr(ggtt_pte pte) {
    return pte & GGTT_PTE_ADDR_MASK;
}



void ggtt_alloc_init(gttptr_t stolen_page_base, size_t stolen_page_amount);

gttptr_t ggtt_alloc_pages(size_t count);
void ggtt_free_pages(gttptr_t index, size_t count);

void ggtt_map_page(gttptr_t pageptr, physptr_t phys_ptr);
void ggtt_map_pages(gttptr_t pageptr, physptr_t phys_ptr, size_t count);


typedef struct {
    gttptr_t gttaddr;
    physptr_t phys;
    uint32_t width;
    uint32_t height;
} texture;

texture ggtt_load_texture(void* buffer, size_t size);