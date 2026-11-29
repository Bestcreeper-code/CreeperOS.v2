#pragma once

#include <stddef.h>
#include <stdint.h>



// void acquire_lock(size_t* addr, uint8_t bit);
// int try_acquire_lock(size_t* addr, uint8_t bit);

// void release_lock(size_t* addr, uint8_t bit);

#if defined(__x86_64__)

typedef struct {
    volatile uint32_t locked;
    unsigned long flags;
} lock_t;

static inline void spinlock_init(volatile lock_t* lock) {
    lock->locked = 0;
    lock->flags = 0;
}

static inline int try_lock(volatile lock_t* lock) {
    unsigned long flags;
    asm volatile("pushfq; pop %0; cli" : "=r"(flags) :: "memory");

    if (__atomic_exchange_n(&lock->locked, 1, __ATOMIC_ACQUIRE)) {
        asm volatile("push %0; popfq" :: "r"(flags) : "memory", "cc");
        return 0;
    }

    lock->flags = flags;
    return 1;
}

static inline void spin_lock(volatile lock_t* lock) {
    unsigned long flags;
    asm volatile("pushfq; pop %0; cli" : "=r"(flags) :: "memory");
    while (__atomic_exchange_n(&lock->locked, 1, __ATOMIC_ACQUIRE))
        __builtin_ia32_pause();
    lock->flags = flags;
}

static inline void spin_unlock(volatile lock_t* lock) {
    unsigned long flags = lock->flags;
    __atomic_store_n(&lock->locked, 0, __ATOMIC_RELEASE);
    if (flags & (1 << 9)) asm volatile("sti" ::: "memory");
}

#endif