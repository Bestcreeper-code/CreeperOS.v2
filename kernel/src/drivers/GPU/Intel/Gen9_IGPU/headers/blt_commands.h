#pragma once
#include <stdbool.h>
#include <stddef.h>
#include "cmd_common.h"
#include "drivers/GPU/Intel/Gen9_IGPU/headers/mesa/workarounds.h"
#include "drivers/GPU/Intel/gtt.h"



#define BLT_WRITE_ALPHA (1u << 21)
#define BLT_WRITE_RGB (1u << 20)
#define BLT_WRITE_RGBA (BLT_WRITE_ALPHA | BLT_WRITE_RGB)

#define BLT_COLOR_DEPTH_32 3
#define BLT_ROP_PATCOPY 0xF0
#define BLT_ROP_SRCCOPY 0xCC

#define BLT_CHROMA_MODE_SRC_KEY_SKIP 1







#define BLT_XY_SETUP_BLT BLT_OP(0x1)
#define BLT_XY_SETUP_CLIP_BLT BLT_OP(0x03)
#define BLT_XY_SETUP_MONO_PATTERN_SL_BLT BLT_OP(0x11)
#define BLT_XY_PIXEL_BLT BLT_OP(0x24)
#define BLT_XY_SCANLINES_BLT BLT_OP(0x25)
#define BLT_XY_TEXT_BLT BLT_OP(0x26)
#define BLT_XY_TEXT_IMMEDIATE_BLT BLT_OP(0x31)
#define BLT_COLOR_BLT BLT_OP(0x40)
#define BLT_SRC_COPY_BLT BLT_OP(0x43)
#define BLT_XY_PAT_BLT BLT_OP(0x51)
#define BLT_XY_MONO_PAT_BLT BLT_OP(0x52)
#define BLT_XY_FULL_BLT BLT_OP(0x55)
#define BLT_XY_FULL_MONO_SRC_BLT BLT_OP(0x56)
#define BLT_XY_FULL_MONO_PATTERN_BLT BLT_OP(0x57)
#define BLT_XY_FULL_MONO_PATTERN_MONO_SRC_BLT BLT_OP(0x58)
#define BLT_XY_MONO_PAT_FIXED_BLT BLT_OP(0x59)
#define BLT_XY_MONO_SRC_COPY_IMMEDIATE_BLT BLT_OP(0x71)

#define BLT_XY_PAT_BLT_IMMEDIATE BLT_OP(0x72)
#define BLT_XY_SRC_COPY_CHROMA_BLT BLT_OP(0x73)
#define BLT_XY_FULL_IMMEDIATE_PATTERN_BLT BLT_OP(0x74)
#define BLT_XY_FULL_MONO_SRC_IMMEDIATE_PATTERN_BLT BLT_OP(0x75)
#define BLT_XY_PAT_CHROMA_BLT BLT_OP(0x76)
#define BLT_XY_PAT_CHROMA_BLT_IMMEDIATE BLT_OP(0x77)







#define BLT_XY_COLOR_BLT BLT_OP(0x50)
#define BLT_XY_SRC_COPY_BLT BLT_OP(0x53)
#define BLT_XY_MONO_SRC_COPY_BLT BLT_OP(0x54)





#define GFX9_XY_COLOR_BLT_length 7
struct GFX9_XY_COLOR_BLT {
   bool WriteAlpha;
   bool WriteRGB;
   uint32_t ColorDepth;
   uint32_t RasterOperation;
   uint32_t DestinationPitch;
   int32_t DestinationX1;
   int32_t DestinationY1;
   int32_t DestinationX2;
   int32_t DestinationY2;
   __gen_address_type DestinationBaseAddress;
   uint32_t SolidPatternColor;
};

static inline void
GFX9_XY_COLOR_BLT_pack(__gen_user_data* data, void* restrict dst,
                       const struct GFX9_XY_COLOR_BLT* restrict values)
{
   uint32_t* restrict dw = dst;

   dw[0] = BLT_XY_COLOR_BLT | CMD_LEN(GFX9_XY_COLOR_BLT_length) |
      util_bitpack_uint(values->WriteRGB, 20, 20) |
      util_bitpack_uint(values->WriteAlpha, 21, 21);

   dw[1] =
      util_bitpack_uint(values->DestinationPitch, 0, 15) |
      util_bitpack_uint(values->RasterOperation, 16, 23) |
      util_bitpack_uint(values->ColorDepth, 24, 25);

   dw[2] =
      util_bitpack_sint(values->DestinationX1, 0, 15) |
      util_bitpack_sint(values->DestinationY1, 16, 31);

   dw[3] =
      util_bitpack_sint(values->DestinationX2, 0, 15) |
      util_bitpack_sint(values->DestinationY2, 16, 31);

   const uint64_t v4_address =
      __gen_address(data, &dw[4], values->DestinationBaseAddress, 0, 0, 63);
   dw[4] = v4_address;
   dw[5] = v4_address >> 32;

   dw[6] = util_bitpack_uint(values->SolidPatternColor, 0, 31);
}





#define GFX9_XY_SRC_COPY_BLT_length 10
struct GFX9_XY_SRC_COPY_BLT {
   bool WriteAlpha;
   bool WriteRGB;
   uint32_t ColorDepth;
   uint32_t RasterOperation;
   uint32_t DestinationPitch;
   int32_t DestinationX1;
   int32_t DestinationY1;
   int32_t DestinationX2;
   int32_t DestinationY2;
   __gen_address_type DestinationBaseAddress;
   int32_t SourceX1;
   int32_t SourceY1;
   uint32_t SourcePitch;
   __gen_address_type SourceBaseAddress;
};

static inline void
GFX9_XY_SRC_COPY_BLT_pack(__gen_user_data* data, void* restrict dst,
                          const struct GFX9_XY_SRC_COPY_BLT* restrict values)
{
   uint32_t* restrict dw = dst;

   dw[0] = BLT_XY_SRC_COPY_BLT | CMD_LEN(GFX9_XY_SRC_COPY_BLT_length) |
      util_bitpack_uint(values->WriteRGB, 20, 20) |
      util_bitpack_uint(values->WriteAlpha, 21, 21);

   dw[1] =
      util_bitpack_uint(values->DestinationPitch, 0, 15) |
      util_bitpack_uint(values->RasterOperation, 16, 23) |
      util_bitpack_uint(values->ColorDepth, 24, 25);

   dw[2] =
      util_bitpack_sint(values->DestinationX1, 0, 15) |
      util_bitpack_sint(values->DestinationY1, 16, 31);

   dw[3] =
      util_bitpack_sint(values->DestinationX2, 0, 15) |
      util_bitpack_sint(values->DestinationY2, 16, 31);

   const uint64_t dest_address =
      __gen_address(data, &dw[4], values->DestinationBaseAddress, 0, 0, 63);
   dw[4] = dest_address;
   dw[5] = dest_address >> 32;

   dw[6] =
      util_bitpack_sint(values->SourceX1, 0, 15) |
      util_bitpack_sint(values->SourceY1, 16, 31);

   dw[7] = util_bitpack_uint(values->SourcePitch, 0, 15);

   const uint64_t src_address =
      __gen_address(data, &dw[8], values->SourceBaseAddress, 0, 0, 63);
   dw[8] = src_address;
   dw[9] = src_address >> 32;
}





#define GFX9_XY_MONO_SRC_COPY_BLT_length 10
struct GFX9_XY_MONO_SRC_COPY_BLT {
   bool WriteAlpha;
   bool WriteRGB;
   uint32_t MonoSourceBitOffset;
   uint32_t ColorDepth;
   uint32_t RasterOperation;
   uint32_t DestinationPitch;
   bool MonoSourceTransparent;
   int32_t DestinationX1;
   int32_t DestinationY1;
   int32_t DestinationX2;
   int32_t DestinationY2;
   __gen_address_type DestinationBaseAddress;
   __gen_address_type SourceBaseAddress;
   uint32_t BackgroundColor;
   uint32_t ForegroundColor;
};

static inline void
GFX9_XY_MONO_SRC_COPY_BLT_pack(__gen_user_data* data, void* restrict dst,
                               const struct GFX9_XY_MONO_SRC_COPY_BLT* restrict values)
{
   uint32_t* restrict dw = dst;

   dw[0] = BLT_XY_MONO_SRC_COPY_BLT | CMD_LEN(GFX9_XY_MONO_SRC_COPY_BLT_length) |
      util_bitpack_uint(values->WriteRGB, 20, 20) |
      util_bitpack_uint(values->WriteAlpha, 21, 21) |
      util_bitpack_uint(values->MonoSourceBitOffset, 17, 19);

   dw[1] =
      util_bitpack_uint(values->DestinationPitch, 0, 15) |
      util_bitpack_uint(values->RasterOperation, 16, 23) |
      util_bitpack_uint(values->ColorDepth, 24, 25) |
      util_bitpack_uint(values->MonoSourceTransparent, 29, 29);

   dw[2] =
      util_bitpack_sint(values->DestinationX1, 0, 15) |
      util_bitpack_sint(values->DestinationY1, 16, 31);

   dw[3] =
      util_bitpack_sint(values->DestinationX2, 0, 15) |
      util_bitpack_sint(values->DestinationY2, 16, 31);

   const uint64_t dest_address =
      __gen_address(data, &dw[4], values->DestinationBaseAddress, 0, 0, 63);
   dw[4] = dest_address;
   dw[5] = dest_address >> 32;

   const uint64_t src_address = __gen_address(data, &dw[6], values->SourceBaseAddress, 0, 0, 63);
   dw[6] = src_address;
   dw[7] = src_address >> 32;

   dw[8] = util_bitpack_uint(values->BackgroundColor, 0, 31);
   dw[9] = util_bitpack_uint(values->ForegroundColor, 0, 31);
}


#define GFX9_XY_SRC_COPY_CHROMA_BLT_length 12
struct GFX9_XY_SRC_COPY_CHROMA_BLT {
   bool WriteAlpha;
   bool WriteRGB;
   uint32_t TransparencyRangeMode;
   uint32_t ColorDepth;
   uint32_t RasterOperation;
   uint32_t DestinationPitch;
   int32_t DestinationX1;
   int32_t DestinationY1;
   int32_t DestinationX2;
   int32_t DestinationY2;
   __gen_address_type DestinationBaseAddress;
   int32_t SourceX1;
   int32_t SourceY1;
   uint32_t SourcePitch;
   __gen_address_type SourceBaseAddress;
   uint32_t TransparencyColorLow;
   uint32_t TransparencyColorHigh;
};

static inline void
GFX9_XY_SRC_COPY_CHROMA_BLT_pack(__gen_user_data* data, void* restrict dst,
                                 const struct GFX9_XY_SRC_COPY_CHROMA_BLT* restrict values)
{
   uint32_t* restrict dw = dst;

   dw[0] = BLT_XY_SRC_COPY_CHROMA_BLT | CMD_LEN(GFX9_XY_SRC_COPY_CHROMA_BLT_length) |
      util_bitpack_uint(values->WriteRGB, 20, 20) |
      util_bitpack_uint(values->WriteAlpha, 21, 21) |
      util_bitpack_uint(values->TransparencyRangeMode, 17, 19);

   dw[1] =
      util_bitpack_uint(values->DestinationPitch, 0, 15) |
      util_bitpack_uint(values->RasterOperation, 16, 23) |
      util_bitpack_uint(values->ColorDepth, 24, 25);

   dw[2] =
      util_bitpack_sint(values->DestinationX1, 0, 15) |
      util_bitpack_sint(values->DestinationY1, 16, 31);

   dw[3] =
      util_bitpack_sint(values->DestinationX2, 0, 15) |
      util_bitpack_sint(values->DestinationY2, 16, 31);

   const uint64_t dest_address =
      __gen_address(data, &dw[4], values->DestinationBaseAddress, 0, 0, 63);
   dw[4] = dest_address;
   dw[5] = dest_address >> 32;

   dw[6] =
      util_bitpack_sint(values->SourceX1, 0, 15) |
      util_bitpack_sint(values->SourceY1, 16, 31);

   dw[7] = util_bitpack_uint(values->SourcePitch, 0, 15);

   const uint64_t src_address =
      __gen_address(data, &dw[8], values->SourceBaseAddress, 0, 0, 63);
   dw[8] = src_address;
   dw[9] = src_address >> 32;

   dw[10] = util_bitpack_uint(values->TransparencyColorLow, 0, 31);
   dw[11] = util_bitpack_uint(values->TransparencyColorHigh, 0, 31);
}