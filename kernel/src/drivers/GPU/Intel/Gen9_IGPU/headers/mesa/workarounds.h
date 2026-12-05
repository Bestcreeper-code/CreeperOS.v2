#pragma once


#include <stdint.h>
#include <stdbool.h>
#include "debug/assert.h"


struct igpu_obj;
typedef struct igpu_obj __gen_user_data;

typedef struct {
   uint64_t offset;
} __gen_address_type;

static inline uint64_t __gen_address(__gen_user_data *data, void *location,
   __gen_address_type addr, uint64_t delta,
   uint32_t start, uint32_t end)
{
   return addr.offset + delta;
}

static inline uint64_t __gen_offset(uint64_t v, uint32_t start, uint32_t end)
{
   const uint32_t width = end - start + 1;
   const uint64_t mask = (width >= 64 ? ~0ull : ((1ull << width) - 1)) << start;
   assert((v & ~mask) == 0);
   (void)mask;
   return v;
}


static inline uint64_t util_bitpack_uint(uint64_t v, uint32_t start, uint32_t end)
{
   const uint32_t width = end - start + 1;
   assert(width >= 64 || v < (1ull << width));
   (void)width;
   return v << start;
}

#define util_bitpack_uint_nonzero util_bitpack_uint

static inline uint64_t util_bitpack_sint(int64_t v, uint32_t start, uint32_t end)
{
   const uint32_t width = end - start + 1;
   const uint64_t mask = width >= 64 ? ~0ull : (1ull << width) - 1;
   return ((uint64_t)v & mask) << start;
}

static inline uint32_t util_bitpack_float(float f)
{
   union { float f; uint32_t u; } x = { .f = f };
   return x.u;
}

/* round-half-away-from-zero, no libc */
static inline int64_t __igpu_round_to_i64(double x)
{
   return (int64_t)(x < 0.0 ? x - 0.5 : x + 0.5);
}

static inline uint64_t util_bitpack_ufixed(float v, uint32_t start, uint32_t end, uint32_t fract)
{
   return util_bitpack_uint((uint64_t)__igpu_round_to_i64((double)v * (double)(1ull << fract)),
                            start, end);
}

static inline uint64_t util_bitpack_sfixed(float v, uint32_t start, uint32_t end, uint32_t fract)
{
   return util_bitpack_sint(__igpu_round_to_i64((double)v * (double)(1ull << fract)),
                            start, end);
}