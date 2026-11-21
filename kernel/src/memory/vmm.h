#pragma once
#include "defines/types.h"
#include "defines/lists.h"
#include "memory/pmm.h"
#include <stdint.h>


#pragma once 

//map types
#define VM_READ             (1ULL << 0)
#define VM_WRITE            (1ULL << 1)
#define VM_USER             (1ULL << 2)
#define VM_EXEC             (1ULL << 3)
#define VM_NOCACHE          (1ULL << 4)

#define VM_ALLOC_ON_FAULT   (1ULL << 8)
#define VM_MMIO             (1ULL << 9)
#define VM_DONTFORK         (1ULL << 10)

#define VM_OWNED            (1ULL << 11)
#define VM_COW              (1ULL << 12)


struct vma {
    uintptr_t start, end;
    uint32_t prot;
    uint32_t flags;
    struct file* file;
    loff_t file_page_off;
    const struct vm_ops* ops;
    struct list_head node;
};

struct mm {
    physptr_t pml4;
    struct list_head vmas;
    uintptr_t brk_start, brk;
    uintptr_t mmap_base;
    uint32_t lock;
    atomic_t users;
};