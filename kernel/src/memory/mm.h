#pragma once

#include "arch/locks.h"
#include "defines/lists.h"
#include "defines/types.h"
#include "memory/pmm.h"

#include <stdint.h>


#define MM_PAGE_SIZE PMM_PAGE_SIZE

#define VM_READ             (1u << 0)
#define VM_WRITE            (1u << 1)
#define VM_USER             (1u << 2)
#define VM_EXEC             (1u << 3)
#define VM_NOCACHE          (1u << 4)

#define VM_ALLOC_ON_FAULT   (1u << 8)
#define VM_MMIO             (1u << 9)
#define VM_DONTFORK         (1u << 10)

#define VM_OWNED            (1u << 11)
#define VM_COW              (1u << 12)

#define VM_GROWSDOWN        (1u << 13)
#define VM_SHARED           (1u << 14)
#define VM_ANON             (1u << 15)
#define VM_STACK            (1u << 16)

#define MM_PROT_NONE        0x0u
#define MM_PROT_READ        0x1u
#define MM_PROT_WRITE       0x2u
#define MM_PROT_EXEC        0x4u

#define MM_MMAP_BASE        0x0000000100000000ULL  // 4 GiB
#define MM_MMAP_TOP         0x00007FFFFFFFFFFFULL

struct vma {
    struct mm* mm;

    uintptr_t start, end;
    uint32_t prot;
    uint32_t flags;
    struct file* file;
    loff_t file_page_off;
    const struct vm_ops* ops;
    struct list_head node;
};

struct mm {
    physptr_t page_dir;
    struct list_head vma_list;
    uintptr_t brk_start, brk;
    uintptr_t mmap_base;
    lock_t lock;                // vma_list + brk/mmap_base
    atomic_t users;
};

extern struct mm* kernel_mm;

void mm_init();

struct mm* mm_create();
struct mm* mm_dup(struct mm* src);

void mm_get(struct mm* mm);
void mm_put(struct mm* mm);

struct vma* mm_find_vma(struct mm* mm, uintptr_t va);

struct vma* mm_vma_add(
    struct mm* mm,
    uintptr_t start, uintptr_t end,
    uint32_t prot, uint32_t flags
);

void mm_vma_remove(struct mm* mm, struct vma* vma);

physptr_t mm_virt_to_phys(struct mm* mm, uintptr_t va);

int mm_map_phys(
    struct mm* mm,
    uintptr_t va, physptr_t pa,
    size_t pages, uint32_t prot, uint32_t flags
);

int mm_alloc_anon(
    struct mm* mm,
    uintptr_t va, size_t pages,
    uint32_t prot, uint32_t flags
);

int mm_unmap(struct mm* mm, uintptr_t va, size_t pages);

int mm_protect(
    struct mm* mm,
    uintptr_t start, size_t len,
    uint32_t prot
);

uintptr_t mm_find_gap(
    struct mm* mm,
    uintptr_t start, uintptr_t limit,
    size_t pages
);

int vma_map_phys(
    struct vma* vma,
    size_t off,
    physptr_t pa,
    size_t len
);