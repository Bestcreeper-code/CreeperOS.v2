#pragma once 



#include "drivers/GPU/Intel/gtt.h"
#include <stddef.h>
#include <stdint.h>

struct flanterm_context* flanterm_gen9_init(
    gttptr_t dst, uint32_t pitch, gttptr_t font,
    size_t font_w, size_t font_h,
    size_t width, size_t height,
    gpu_obj background_texture
);