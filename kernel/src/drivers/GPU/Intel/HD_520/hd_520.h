#pragma once

#include "drivers/GPU/Intel/gtt.h"
#include <stdint.h>

extern volatile uint32_t* gtt_mmio_addr_virt;
extern volatile ggtt_pte* ggtt_base;

extern gttptr_t fb_gtt_addr;

int hd520_init(uint8_t bus, uint8_t device, uint8_t function);
int ringbuff_push(uint32_t* data, size_t dwords_amount);