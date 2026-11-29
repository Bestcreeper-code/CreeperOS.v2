#pragma once

#include "arch/locks.h"
#include "defines/lists.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>


struct freelist_range {
    uintptr_t base;
    size_t size;
    struct list_head node;
};

struct freelist_space {
    struct freelist_range* pool;
    size_t pool_size;

    struct list_head head;
    struct list_head spare_nodes; 
    lock_t lock;
};


#define FREELIST_ALLOC_FAIL -1

uintptr_t freelist_alloc(
    struct freelist_space* fl, 
    size_t size
);

void freelist_free(
    struct freelist_space* fl, 
    uintptr_t start, 
    size_t size
);

bool freelist_add_range(
    struct freelist_space* fl, 
    uintptr_t start,
    size_t size
);

uintptr_t freelist_remove_range(
    struct freelist_space* fl, 
    uintptr_t start,
    size_t size
);

void freelist_init(
    struct freelist_space* fl,
    uintptr_t pool,
    size_t pool_size
);