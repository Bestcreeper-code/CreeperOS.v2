#pragma once 




#include "Flanterm/src/flanterm_private.h"
#include "drivers/GPU/Intel/gtt.h"
#include <stddef.h>
#include <stdint.h>

struct flanterm_gen9_context {
    struct flanterm_context term;
    uint32_t* batch;
    size_t batch_i, batch_cap;
    void (*submit)(uint32_t* batch, size_t dwords);
    gttptr_t dst, font;
    uint32_t pitch;
    size_t font_w, font_h;
    size_t offset_x, offset_y;
    uint32_t fg, bg, saved_fg, saved_bg;
    size_t cursor_x, cursor_y, saved_x, saved_y;
    
    gpu_obj text_texture;
    gpu_obj background_texture;
};