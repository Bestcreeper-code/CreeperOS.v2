#include "arch/arch.h"
#include  "arch/mm.h"
#include "arch/x86_64/scheduler/scheduler.h"
#include "asm/asm.h"
#include "debug/Logger.h"
#include "defines/types.h"
#include "drivers/GPU/Intel/Gen9_IGPU/flanterm/gpu_backend.h"
#include "drivers/GPU/Intel/Gen9_IGPU/gen9_igpu.h"
#include "drivers/GPU/Intel/Gen9_IGPU/headers/blt_commands.h"
#include "drivers/GPU/Intel/gtt.h"
#include "drivers/drivers.h"
#include "Flanterm/src/flanterm_backends/fb.h"
#include "Flanterm/src/flanterm.h"
#include "executable/elf/elf.h"
#include "initrd_parse/initrd.h"
#include "interrupts/apic.h"
#include "interrupts/interrupts.h"
#include "interrupts/ioapic.h"
#include "memory/memory.h"
#include "memory/pmm.h"
#include "requests.h"
#include "syscalls/syscall.h"
#include "timer/time.h"
#include "vfs/devfs.h"
#include "vfs/fs.h"
#include "vfs/ramfile.h"
#include "vfs/sysfs.h"
#include "vfs/vfs.h"

#include <limine.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct flanterm_context* ft_ctx;



void _kstart() {
    // Ensure the bootloader actually understands our base revision (see spec).
    if (LIMINE_BASE_REVISION_SUPPORTED(limine_base_revision) == false) {
        hcf();
    }

    // Ensure we got a framebuffer.
    if (framebuffer_request.response == NULL
     || framebuffer_request.response->framebuffer_count < 1) {
        hcf();
    }

    
    // Fetch the first framebuffer
    struct limine_framebuffer* framebuffer = framebuffer_request.response->framebuffers[0];

    struct limine_flanterm_fb_init_params* fl_init = flanterm_request.response->entries[0];
    
    ft_ctx = flanterm_fb_init(
        NULL,
        NULL,
        framebuffer->address, framebuffer->width, framebuffer->height, 
        framebuffer->pitch,
        framebuffer->red_mask_size, framebuffer->red_mask_shift,
        framebuffer->green_mask_size, framebuffer->green_mask_shift,
        framebuffer->blue_mask_size, framebuffer->blue_mask_shift,
        fl_init->canvas,
        fl_init->ansi_colours, fl_init->ansi_bright_colours,
        &fl_init->default_bg, &fl_init->default_fg,
        &fl_init->default_bg_bright, &fl_init->default_fg_bright,
        fl_init->font, 
        fl_init->font_width, fl_init->font_height,
        fl_init->font_spacing, 
        fl_init->font_scale_x, fl_init->font_scale_y,
        fl_init->margin, fl_init->rotation
    );
    serial_init();
        
    Sys_Success("fb init \r\n");
    
    
    
    
    Sys_Debug("Debug\n");
    Sys_Info("Info\n");
    Sys_Success("Success\n");
    Sys_Warning("Warning\n");
    Sys_Error("Error\n");
    Sys_Fatal("Fatal\n");

    arch_init();//calls kmain at the end
}


uint8_t test_image[] = {
    #embed "test_image.rgba"
};


void kmain() {
    cli();
    
    core_init();
    
    sysfs_init();
    devfs_init();

    
    //fs_init();
    scheduler_init();
    k_ramfile_mkdir("/tmp", 0666);
    
#if !DISABLE_LOGGER_KTHREAD
    log_queue_init();
    tcb_t* klogger_tcb = ktask_start(_log_manager_thread, "klogger");
    if(!klogger_tcb){
        Sys_Error("couldn't init logger thread\n");
    }else {
        Sys_Success("klogger started as tid:%d\n", klogger_tcb->tid);
    }
#endif
        
        
        
    initrd_init();
    
    dev_init();
    
    sti();
    
    char* test_argv[] = {
        NULL
    };
    
    char* test_envp[] = {
        NULL
    };
    
    uint32_t pitch = framebuffer_request.response->framebuffers[0]->pitch;
    uint32_t width = framebuffer_request.response->framebuffers[0]->width;
    uint32_t height = framebuffer_request.response->framebuffers[0]->height;
    
    
    
    
       
    
    

       
    
    load_elf_from_vfs("/initrd/initshell.elf",test_argv,test_envp);
    for(;;) ;
    // load_elf_from_vfs("/initrd/test.elf",test_argv,test_envp);
    
    hcf();
}