#include "execve.h"

#include "asm/asm.h"
#include "config.h"
#include "cpu/gdt.h"
#include "debug/Logger.h"
#include "defines/container_of.h"
#include "defines/err_codes.h"
#include "defines/lists.h"
#include "executable/elf/elf.h"
#include "fork.h"
#include "memops.h"
#include "memory/memory.h"
#include "memory/mm.h"
#include "memory/pmm.h"
#include "scheduler/scheduler.h"
#include "string/string.h"
#include "vfs/fs.h"
#include "vfs/vfs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static int _install_fd_table(struct mm* mm, pcb_t* old_proc,
                             physptr_t* out_phys)
{
    *out_phys = 0;

    if (!old_proc->opened_file_table || !old_proc->opened_file_table_phys)
        return 0;

    physptr_t ft_phys = pmm_alloc_pages_zeroed(DEFAULT_FILE_TABLE_PAGES);
    if (!ft_phys)
        return -E_NOMEM;

    
    if (mm_map_phys(mm, DEFAULT_FILE_TABLE_START, ft_phys,
                    DEFAULT_FILE_TABLE_PAGES,
                    MM_PROT_READ | MM_PROT_WRITE, VM_OWNED) < 0) {
        pmm_free_pages(ft_phys, DEFAULT_FILE_TABLE_PAGES);
        return -E_INVAL;
    }

    struct vma* vma = mm_vma_add(
        mm, DEFAULT_FILE_TABLE_START,
        DEFAULT_FILE_TABLE_START + DEFAULT_FILE_TABLE_PAGES * MM_PAGE_SIZE,
        MM_PROT_READ | MM_PROT_WRITE, VM_OWNED);
    if (!vma) {
        mm_unmap(mm, DEFAULT_FILE_TABLE_START, DEFAULT_FILE_TABLE_PAGES);
        return -E_NOMEM;
    }

    
    file* src = (file*)PHYS_2_HHDM(old_proc->opened_file_table_phys);
    file* dst = (file*)PHYS_2_HHDM(ft_phys);

    for (size_t i = 0; i < DEFAULT_FILE_TABLE_ENTRIES; i++) {
        if (!src[i].f_inode)
            continue;
        dst[i] = src[i];
        /* keep src intact until exec success; old mm/table is discarded on success */
    }

    *out_phys = ft_phys;
    return 0;
}

int exec_elf_from_vfs(
    tcb_t* thread, const char* vfs_path,
    char** argv, char** envp, uint64_t rsp
) {
    (void)rsp;

    if (!thread || !thread->process)
        return -E_INVAL;

    pcb_t* proc = thread->process;

    if (proc == kernel_proc || !proc->mm || proc->mm == kernel_mm)
        return -E_INVAL;

    dentry* dent = kpath_lookup(root_dentry->inode, vfs_path);
    if (!dent)
        return -E_NOENT;

    struct mm* new_mm = mm_create();
    if (!new_mm)
        return -E_NOMEM;

    uint64_t entry;
    int ret = elf_load_into_mm(new_mm, vfs_path, &entry);
    if (ret < 0)
        goto fail;

    ret = scheduler_setup_user_heap(new_mm);
    if (ret < 0)
        goto fail;

    physptr_t new_ft_phys = 0;
    ret = _install_fd_table(new_mm, proc, &new_ft_phys);
    if (ret < 0)
        goto fail;

    uintptr_t user_rsp;
    stack_t stack;
    ret = scheduler_setup_user_stack(new_mm, argv, envp, &user_rsp, &stack);
    if (ret < 0)
        goto fail;

    cli();

    
    struct hlist_node* tn = proc->threads.first;
    while (tn) {
        tcb_t* t = container_of(tn, tcb_t, proc_list_node);
        struct hlist_node* next = tn->next;

        if (t != thread) {
            usthread_exit(t, -1);
            reap_us_thread(t);
        }
        tn = next;
    }

    struct mm* old_mm = proc->mm;

    proc->mm = new_mm;
    proc->cwd_i = dent->parent->inode;
    proc->opened_file_table = new_ft_phys ? DEFAULT_FILE_TABLE_START : 0;
    proc->opened_file_table_phys = new_ft_phys;

    
    cr3_set(new_mm->page_dir);
    mm_put(old_mm);

    thread->user_stack = stack;
    thread->in_signal = false;
    thread->pre_signal_k_rsp = 0;
    thread->signal_mask = 0;
    thread->recieved_thread_signals = 0;
    thread->claimed_process_signals = 0;
    thread->fs_base = 0;
    thread->gs_base = 0;

    wrmsr(MSR_FS_BASE, 0);
    wrmsr(MSR_GS_BASE, 0);

    for (int i = 0; i < 64; i++) {
        if (proc->signal_handlers_array[i] != (void*)1)
            proc->signal_handlers_array[i] = NULL;
    }
    proc->signals_bitmap = 0;

    thread->k_rsp = thread->kernel_stack.bottom;
    _build_user_stack_frame((uint64_t**)&thread->k_rsp, entry, user_rsp,
                            USER_CODE_SEGMENT, USER_DATA_SEGMENT);

    sti();

    yield_core((uintptr_t)thread->k_rsp);

    return 0;

fail:
    mm_put(new_mm);
    return ret;
}
