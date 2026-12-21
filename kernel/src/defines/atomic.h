#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "defines/types.h"

static inline uint32_t atomic_read(const atomic_t* a)
{
    return __atomic_load_n(a, __ATOMIC_RELAXED);
}

static inline void atomic_set(atomic_t* a, uint32_t x)
{
    __atomic_store_n(a, x, __ATOMIC_RELAXED);
}

static inline void atomic_inc(atomic_t* a)
{
    __atomic_fetch_add(a, 1, __ATOMIC_RELAXED);
}

static inline void atomic_dec(atomic_t* a)
{
    __atomic_fetch_sub(a, 1, __ATOMIC_RELAXED);
}

static inline uint32_t atomic_add_return(atomic_t* a, uint32_t x)
{
    return __atomic_add_fetch(a, x, __ATOMIC_ACQ_REL);
}

static inline uint32_t atomic_sub_return(atomic_t* a, uint32_t x)
{
    return __atomic_sub_fetch(a, x, __ATOMIC_ACQ_REL);
}

static inline bool atomic_dec_and_test(atomic_t* a)
{
    return __atomic_sub_fetch(a, 1, __ATOMIC_ACQ_REL) == 0;
}

static inline bool atomic_cmpxchg(atomic_t* a, atomic_t* expected, uint32_t desired)
{
    return __atomic_compare_exchange_n(a, expected, desired, false,
                                       __ATOMIC_ACQ_REL, __ATOMIC_RELAXED);
}