#include "fork.h"

#include "arch/locks.h"
#include "arch/mm.h"
#include "config.h"
#include "debug/Logger.h"
#include "defines/container_of.h"
#include "defines/err_codes.h"
#include "defines/lists.h"
#include "memops.h"
#include "memory/memory.h"
#include "memory/mm.h"
#include "memory/pmm.h"
#include "scheduler/scheduler.h"
#include "string/string.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

pid_t fork_process(tcb_t* parent_thread, uint64_t parent_rsp)
{
    if (!parent_thread || !parent_thread->process)
        return -E_INVAL;
    if (!parent_rsp)
        return -E_INVAL;

    pcb_t* parent = parent_thread->process;
    if (parent == kernel_proc || !parent->mm || parent->mm == kernel_mm) {
        Sys_Error("fork: refusing to fork the kernel process\n");
        return -E_INVAL;
    }

    pcb_t* child = (pcb_t*)struct_kmalloc_align(pcb_t);
    if (!child) {
        Sys_Error("fork: unable to allocate child pcb\n");
        return -E_NOMEM;
    }
    memset(child, 0, sizeof(pcb_t));

    tid_t child_pid = _get_unused_tid();
    if (child_pid < 0) {
        Sys_Error("fork: no free pid available\n");
        aligned_free(child);
        return -E_NOMEM;
    }
    child->pid = child_pid;

    child->name = strdup(parent->name);
    if (!child->name) {
        _free_tid(child_pid);
        aligned_free(child);
        return -E_NOMEM;
    }

    child->uid = parent->uid;
    child->gid = parent->gid;
    child->parent = parent;
    child->threads.first = NULL;
    child->childs.first = NULL;
    child->signals_bitmap = parent->signals_bitmap;
    memcpy(child->signal_handlers_array, parent->signal_handlers_array,
           sizeof(child->signal_handlers_array));

    child->mm = mm_dup(parent->mm);
    if (!child->mm)
        goto fail_proc;

    // mm_dup() copied the fd-table VMA at the same VA with fresh pages
    child->opened_file_table = parent->opened_file_table;
    child->opened_file_table_phys =
        mm_virt_to_phys(child->mm, child->opened_file_table);
    child->cwd_i = parent->cwd_i;

    tcb_t* child_thread = (tcb_t*)struct_kmalloc_align(tcb_t);
    if (!child_thread)
        goto fail_mm;
    memset(child_thread, 0, sizeof(tcb_t));

    memcpy(child_thread->fp_state, parent_thread->fp_state,
           sizeof(child_thread->fp_state));

    child_thread->process = child;
    child_thread->fs_base = parent_thread->fs_base;
    child_thread->gs_base = parent_thread->gs_base;
    child_thread->signal_mask = parent_thread->signal_mask;

    void* k_stack = (void*)page_kalloc(DEFAULT_STACK_PAGE_AMOUNT + 1);
    if (!k_stack) {
        Sys_Error("fork: unable to allocate kernel stack\n");
        aligned_free(child_thread);
        goto fail_mm;
    }

    child_thread->kernel_stack.top = (uintptr_t)k_stack;
    child_thread->kernel_stack.bottom =
        (uintptr_t)k_stack + DEFAULT_STACK_PAGE_BYTES;
    child_thread->kernel_stack.size = DEFAULT_STACK_PAGE_BYTES;

    // user stack VMA was copied at the same VA by mm_dup()
    child_thread->user_stack = parent_thread->user_stack;

    child_thread->tid = _get_unused_tid();
    if (child_thread->tid < 0) {
        Sys_Error("fork: no free tid available for child thread\n");
        page_kfree((uintptr_t)k_stack, DEFAULT_STACK_PAGE_AMOUNT + 1);
        aligned_free(child_thread);
        goto fail_mm;
    }

    if (parent_rsp < parent_thread->kernel_stack.top ||
        parent_rsp >= parent_thread->kernel_stack.bottom) {
        Sys_Error("fork: rsp not within parent's kernel stack\n");
        _free_tid(child_thread->tid);
        page_kfree((uintptr_t)k_stack, DEFAULT_STACK_PAGE_AMOUNT + 1);
        aligned_free(child_thread);
        goto fail_mm;
    }

    size_t used = parent_thread->kernel_stack.bottom - parent_rsp;
    uintptr_t child_rsp = child_thread->kernel_stack.bottom - used;

    memcpy((void*)child_rsp, (void*)parent_rsp, used);

    process_stack_frame* child_frame = (process_stack_frame*)child_rsp;
    child_frame->rax = 0;  // fork() returns 0 in the child

    child_thread->k_rsp = child_rsp;
    child_thread->state = TCB_STATE_RUNNABLE;

    spin_lock(&scheduler_lock);

    hlist_add_head(&child_thread->proc_list_node, &child->threads);
    hlist_add_head(&child_thread->shed_list_node, &scheduler_threads);
    hlist_add_head(&child->proclist_node, &_scheduler_processes_list_head);
    hlist_add_head(&child->siblings_list_node, &parent->childs);

    id_table_set_proc(child->pid, child);
    id_table_set_thread(child_thread->tid, child_thread);

    process_list_depth++;
    spin_unlock(&scheduler_lock);

    Sys_Success("fork: pid %u -> child pid %u (tid %u)\n",
                (unsigned)parent->pid, (unsigned)child->pid,
                (unsigned)child_thread->tid);

    return child->pid;

fail_mm:
    mm_put(child->mm);
fail_proc:
    _free_tid(child->pid);
    kfree(child->name);
    aligned_free(child);
    return -E_NOMEM;
}
