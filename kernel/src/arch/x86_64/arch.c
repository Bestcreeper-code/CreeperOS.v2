#include "arch/arch.h"
#include "arch/x86_64/interrupts/apic.h"
#include "cpu/x87/fpu.h"
#include "debug/Logger.h"
#include "debug/panic.h"
#include  "arch/mm.h"
#include "asm/asm.h"
#include "defines/compiler_defs.h"
#include "interrupts/pic.h"
#include "cpu/cpu.h"
#include "cpu/gdt.h"
#include "cpu/idt.h"
#include "memory/memory.h"
#include "memory/pmm.h"
#include "mm/mm_arch.h"
#include "rtc/rtc.h"
#include "cpu/tsc_clk/tsc_clk.h"
#include <stdint.h>


GCC_ATTR((noreturn))
void arch_init(){
    Sys_log("Entering arch init\n");
    tsc_clk_init();
    rtc_init();
    
    register_cpu_features();
    
    init_gdt();
    idt_init();
    
    register_cpu_exceptions();

    fpu_init();
    
    //mem
    pmm_init();
    
    hhdm_init();
    
    vmm_kvma_init();
    

    pic_remap();
    lapic_init();
    


    Sys_Success("Paging set up\n");
    
    Sys_Debug("Setting up Kernel Stack.\n");
    
    uintptr_t allocated_stack_pages = page_kalloc(KERNEL_STACK_PAGE_AMOUNT+1, PTE_NX | PTE_WRITABLE);//+1 to besafe
    uintptr_t allocated_stack_top = (allocated_stack_pages + (PAGE_SIZE_4K*KERNEL_STACK_PAGE_AMOUNT));

    if (!allocated_stack_pages) {
        panic("Couldn't allocate kernel stack :(\n");
    }
    Sys_Success("kernel stack allocated\n");
    
    __asm__ volatile(
        "movq %0, %%rsp\n"
        :
        : "r"(allocated_stack_top)
    );
    Sys_Success("kernel stack switched to %lx\n",sp_get());
    init_tss(allocated_stack_top);
    
    
    
    void kmain();
    kmain();
    
}