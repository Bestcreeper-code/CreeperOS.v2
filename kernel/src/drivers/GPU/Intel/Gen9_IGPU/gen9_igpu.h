#pragma once

#include "drivers/GPU/Intel/gtt.h"
#include <stdbool.h>
#include <stdint.h>

extern volatile uint32_t* gtt_mmio_addr_virt;
extern volatile ggtt_pte* ggtt_base;

extern gttptr_t fb_gtt_addr;

int gen9_igpu_init(uint8_t bus, uint8_t device, uint8_t function);
int gen9_igpu_ringbuff_push(uint32_t* data, size_t dwords_amount, bool wait);
int gen9_igpu_batch_exec(gttptr_t addr, size_t dwords_amount, bool wait);
extern volatile bool gen9_igpu_is_init;