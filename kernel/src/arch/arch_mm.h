#pragma once

#include "memory/pmm.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

physptr_t arch_pml4_create();
physptr_t arch_pml4_kernel();
void arch_pml4_free(physptr_t pml4_phys);
bool arch_pml4_is_current(physptr_t pml4_phys);

int arch_map_pages(physptr_t pml4_phys, uintptr_t va, physptr_t pa,
                   size_t pages, uint32_t prot, uint32_t vm_flags);
void arch_unmap_pages(physptr_t pml4_phys, uintptr_t va, size_t pages);
void arch_protect_pages(physptr_t pml4_phys, uintptr_t va, size_t pages,
                        uint32_t prot, uint32_t vm_flags);

void arch_kmap_pages(uintptr_t va, physptr_t pa, size_t pages);
void arch_kunmap_pages(uintptr_t va, size_t pages);
void arch_map_mmio_pages(uintptr_t va, physptr_t pa, size_t pages);

physptr_t arch_virt_to_phys(physptr_t pml4_phys, uintptr_t va);
void arch_copy_pages(physptr_t dst, physptr_t src, size_t pages);
