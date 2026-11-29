#pragma once

#include <stdint.h>

static inline void mmio_write32(uintptr_t addr, uint32_t data) {
    if(addr)*(uint32_t*)addr =data;
}

static inline uint32_t mmio_read32(uintptr_t addr) {
    return *(uint32_t*)addr;
}
