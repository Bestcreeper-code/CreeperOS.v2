#include "arch/locks.h"
#include  "arch/mm.h"
#include "arch/x86_64/cpu/gdt.h"
#include "asm/asm.h"
#include "config.h"
#include "debug/Logger.h"
#include "debug/panic.h"
#include "defines/container_of.h"
#include "defines/err_codes.h"
#include "defines/lists.h"
#include "drivers/pit/pit.h"
#include "kthreads_switch.h"
#include "memops.h"
#include "memory/memory.h"
#include "memory/mm.h"
#include "memory/pmm.h"

#include "scheduler.h"
#include "printf/printf.h"
#include "string/string.h"
#include "vfs/vfs.h"

#include "defines/auxv.h"
#include <stddef.h>
#include <stdint.h>


struct mm* mm;

HLIST_HEAD(_scheduler_processes_list_head);

uint16_t process_list_depth = 1;

pcb_t* current_process;
tcb_t* current_thread;

pcb_t* kernel_proc;

HLIST_HEAD(scheduler_threads);

#define _TID_BITMAP_SIZE (MAX_TID / 64)

uint8_t task_switching_flag = 0;

uint64_t tid_bitmap[_TID_BITMAP_SIZE] = {[0 ... _TID_BITMAP_SIZE-1] = 0xFFFFFFFFULL};
int tid_bitmap_curr = 0;

volatile lock_t scheduler_lock = {0};


bool tid0_used = false;

tid_t _get_unused_tid() {
    spin_lock(&scheduler_lock);

    tid_t result = (tid_t)-1;

    for (int i = tid_bitmap_curr & ~(0x3F); i < _TID_BITMAP_SIZE; i++) {
        uint64_t* current = &tid_bitmap[i];


        if (!*current) continue;

        for (int j = tid_bitmap_curr & 0x3F; j < 64; j++) {
            
            if (tid0_used && i == 0 && j == 0) continue;

            if (*current & (1ULL << j)) {
                *current &= ~(1ULL << j);
                result = (tid_t)(i * 64 + j);
                goto done;
            }
        }
    }

done:
    spin_unlock(&scheduler_lock);
    return result;
}

void _free_tid(tid_t tid) {
    uint16_t index = tid / 64;
    uint8_t bit = tid % 64;

    if (index >= _TID_BITMAP_SIZE) return;

    spin_lock(&scheduler_lock);
    tid_bitmap[index] |= (1ULL << bit);
    spin_unlock(&scheduler_lock);
}

void* id_table[MAX_TID]; //NULL = unused

void* id_lookup(uint16_t id, id_kind_t* kind_out) {
    if (id >= MAX_TID) { if (kind_out) *kind_out = ID_NONE; return NULL; }
    uintptr_t raw = (uintptr_t)id_table[id];
    if (!raw) { if (kind_out) *kind_out = ID_NONE; return NULL; }
    if (kind_out) *kind_out = (raw & ID_TAG_MASK) ? ID_THREAD : ID_PROC;
    return (void*)(raw | ID_TAG_MASK); //set last bit since anyway will always be 1 in kernel address space
}




const char* _tcb_state_str(uint16_t state) {
    if (state & TCB_STATE_DEAD)     return "DEAD";
    if (state & TCB_STATE_ZOMBIE)        return "ZOMBIE";
    if (state & TCB_STATE_STARTING_UP) return "STARTING UP";
    if (state & TCB_STATE_RUNNABLE)     return "RUNNABLE";
    return "UNKNOWN";
}


#define SCHED_LOG_INTERVAL 2000U

static void _log_process_tree_recursive(pcb_t* p, const char* prefix, bool is_last) {
    Sys_log("%s%s%s (pid=%u)\n",
            prefix,
            is_last ? "L_" : "|_",
            p->name ? p->name : "(null)",
            (unsigned)p->pid);

    struct hlist_node* tn = p->threads.first;
    while (tn) {
        tcb_t* t = container_of(tn, tcb_t, proc_list_node);
        bool thread_is_last = (tn->next == NULL);

        Sys_log("%s%s  %s tid=%u [%s] [%c]\n",
                prefix,
                is_last ? "   " : "|  ",
                thread_is_last ? "L_" : "|_",
                (unsigned)t->tid,
                _tcb_state_str(t->state),
                t->dbg_in_syscall ? 'k':'u'
            );

        tn = tn->next;
    }

    struct hlist_node* cn = p->childs.first;
    while (cn) {
        pcb_t* child = container_of(cn, pcb_t, siblings_list_node);
        bool child_is_last = (cn->next == NULL);

        _log_process_tree_recursive(
            child,
            ({
                static char child_prefix[256];
                size_t len = strlen(prefix);

                if (len >= sizeof(child_prefix) - 4)
                    len = sizeof(child_prefix) - 4;

                memcpy(child_prefix, prefix, len);
                child_prefix[len++] = is_last ? ' ' : '|';
                child_prefix[len++] = ' ';
                child_prefix[len] = '\0';

                child_prefix;
            }),
            child_is_last
        );

        cn = cn->next;
    }
}

void _log_all_processes() {
    Sys_log("process tree\n");
    Sys_log("-----------------------------------------------------------------------------------------------\n");

    struct hlist_node* pn = _scheduler_processes_list_head.first;
    while (pn) {
        pcb_t* p = container_of(pn, pcb_t, proclist_node);

        if (p->parent == NULL) {
            bool is_last = (pn->next == NULL);

            _log_process_tree_recursive(p, "", is_last);
        }

        pn = pn->next;
    }

    Sys_log("-----------------------------------------------------------------------------------------------\n\n");
}


static void _unlink_thread(tcb_t* t) {
    hlist_del(&t->shed_list_node);
    hlist_del(&t->proc_list_node);
}

static void _teardown_process(pcb_t* proc)
{
    hlist_del(&proc->proclist_node);
    process_list_depth--;

    if (proc->mm) mm_put(proc->mm);

    id_table_clear(proc->pid);
    kfree(proc->name);
    aligned_free(proc);
}



int kill_ktask(tcb_t* t) {
    if (!t) return -1;
    if (t->process != kernel_proc) {
        Sys_Error("kill_ktask: tid %u is not a kernel thread\n", t->tid);
        return -1;
    }

    Sys_log("ktask %u exited with code:%d\n", t->tid, t->exit_code);

    spin_lock(&scheduler_lock);
    _unlink_thread(t);
    id_table_clear(t->tid);
    spin_unlock(&scheduler_lock);

    _free_tid(t->tid);

    page_kfree(t->kernel_stack.top, ADDR_TO_PAGE(t->kernel_stack.size));

    kfree(t);
    return 0;
}


static void reaper_ktask() {
    while (true) {
        tcb_t* victim = NULL;

        spin_lock(&scheduler_lock);
        struct hlist_node* n = scheduler_threads.first;
        while (n) {
            tcb_t* t = container_of(n, tcb_t, shed_list_node);
            if (t->state & TCB_STATE_DEAD) { victim = t; break; }
            n = n->next;
        }
        spin_unlock(&scheduler_lock);

        if (victim) { kill_ktask(victim); continue; }

        pcb_t* orphan = NULL;
        
        spin_lock(&scheduler_lock);
        
        struct hlist_node* pn = _scheduler_processes_list_head.first;
        while (pn) {
            pcb_t* p = container_of(pn, pcb_t, proclist_node);
            if ((p->state & PCB_STATE_ZOMBIE) && !p->parent) { orphan = p; break; }
            pn = pn->next;
        }
        spin_unlock(&scheduler_lock);

        if (orphan) { reap_us_proc_threads(orphan); continue; }

        _yield();
    }
}


int scheduler_init() {
    Sys_Info("Initing PIT\n");
    pit_init();
    Sys_Info("Initing Scheduler\n");

    mm_init();

    // handmade kernel pcb
    kernel_proc = (pcb_t*)struct_kmalloc_align(pcb_t);
    if (!kernel_proc) {
        Sys_Error("scheduler_init: unable to allocate kernel_proc\n");
        return -1;
    }
    memset(kernel_proc, 0, sizeof(pcb_t));

    kernel_proc->pid  = 0;
    kernel_proc->name = strdup("Kernel");
    kernel_proc->mm   = kernel_mm;
    kernel_proc->uid  = 0;
    kernel_proc->gid  = 0;
    kernel_proc->threads.first = NULL;

    // handmade boot tcb
    tcb_t* boot_thread = (tcb_t*)struct_kmalloc_align(tcb_t);
    if (!boot_thread) {
        Sys_Error("scheduler_init: unable to allocate boot thread\n");
        kfree(kernel_proc->name);
        kfree(kernel_proc);
        return -1;
    }
    memset(boot_thread, 0, sizeof(tcb_t));

    *(uint32_t*)(boot_thread->fp_state + 24) = 0x1F80; // MXCSR 
    boot_thread->process = kernel_proc;
    boot_thread->tid     = 0; // reserved boot tid
    boot_thread->state   = TCB_STATE_RUNNABLE;

    tid0_used = true;

    hlist_add_head(&boot_thread->proc_list_node, &kernel_proc->threads);
    hlist_add_head(&boot_thread->shed_list_node, &scheduler_threads);
    hlist_add_head(&kernel_proc->proclist_node, &_scheduler_processes_list_head);
    id_table_set_proc(kernel_proc->pid, kernel_proc);
    process_list_depth = 1;

    current_thread  = boot_thread;
    current_process = kernel_proc;

    enable_scheduler();

#if !DISABLE_REAPER_KTHREAD    
    Sys_Debug("reaper tid = %04d\n", ktask_start(reaper_ktask, "reaper")->tid);
#endif

    Sys_Success("Scheduler Inited\n");
    return 0;
}

void enable_scheduler() { task_switching_flag = 1; }
void disable_scheduler() { task_switching_flag = 0; }



void _build_kernel_stack_frame(uint64_t* stack_top, uint64_t entry) {
    uint64_t base = *stack_top;
    process_stack_frame* frame =
        (process_stack_frame*)(base - sizeof(process_stack_frame));

    memset(frame, 0, sizeof(process_stack_frame));

    frame->rip    = entry;
    frame->cs     = KERNEL_CODE_SEGMENT;
    frame->rflags = 0x202;
    frame->rsp    = base;
    frame->ss     = KERNEL_DATA_SEGMENT;

    *stack_top = (uint64_t)frame;
}

tcb_t* ktask_start(void* entry, char* name) {
    tcb_t* t = new_thread(NULL, entry, TCB_STATE_RUNNABLE);
    if (!t) {
        Sys_Error("ktask_start: unable to create thread '%s'\n", name);
        return NULL;
    }

    Sys_Debug("ktask_start: created ktask '%s' tid=%u\n", name, t->tid);
    return t;
}























static size_t _argv_len(char** arr) {
    size_t n = 0;
    if (arr) while (arr[n]) n++;
    return n;
}
static bool _setup_user_stack_args(void* k_stack_top, uint64_t u_stack_top,
                                    char** argv, char** envp,
                                    uint64_t* out_user_rsp) {
    size_t argc = _argv_len(argv);
    size_t envc = _argv_len(envp);

    size_t str_bytes = 0;
    for (size_t i = 0; i < argc; i++) str_bytes += strlen(argv[i]) + 1;
    for (size_t i = 0; i < envc; i++) str_bytes += strlen(envp[i]) + 1;

    size_t argc_bytes = sizeof(uint64_t);
    size_t argv_bytes = (argc + 1) * sizeof(uint64_t);
    size_t envp_bytes = (envc + 1) * sizeof(uint64_t);
    size_t auxv_bytes = 48 * sizeof(uint64_t); 

    size_t fixed_bytes = argc_bytes + argv_bytes + envp_bytes + auxv_bytes;

    
    size_t unaligned = fixed_bytes + str_bytes;
    size_t pad = (16 - (unaligned % 16)) % 16;

    size_t total = fixed_bytes + pad + str_bytes;
    if (total > DEFAULT_STACK_PAGE_BYTES) return false; //i swear if i hit that...

    uint8_t* base     = (uint8_t*)k_stack_top - total;
    uint64_t base_uva = u_stack_top - total;
    memset(base, 0, total);

    uint64_t* k_argc      = (uint64_t*)base;
    uint64_t* k_argv_ptrs = (uint64_t*)(base + argc_bytes);
    uint64_t* k_envp_ptrs = (uint64_t*)((uint8_t*)k_argv_ptrs + argv_bytes);
    uint64_t* k_auxv      = (uint64_t*)((uint8_t*)k_envp_ptrs + envp_bytes);
    uint8_t*  k_strings   = (uint8_t*)k_auxv + auxv_bytes + pad;
    uint64_t  strings_uva = base_uva + (fixed_bytes + pad);

    size_t str_off = 0;
    for (size_t i = 0; i < argc; i++) {
        size_t len = strlen(argv[i]) + 1;
        memcpy(k_strings + str_off, argv[i], len);
        k_argv_ptrs[i] = strings_uva + str_off;
        str_off += len;
    }
    k_argv_ptrs[argc] = 0;

    for (size_t i = 0; i < envc; i++) {
        size_t len = strlen(envp[i]) + 1;
        memcpy(k_strings + str_off, envp[i], len);
        k_envp_ptrs[i] = strings_uva + str_off;
        str_off += len;
    }
    k_envp_ptrs[envc] = 0;

	size_t k = 0;
    k_auxv[k++] = AT_PAGESZ; k_auxv[k++] = PAGE_SIZE_4K;
    k_auxv[k++] = AT_RANDOM; k_auxv[k++] = u_stack_top-16;
    k_auxv[k++] = AT_NULL;   k_auxv[k++] = 0;

    *k_argc = argc;
    *out_user_rsp = base_uva;
    return true;
}

int scheduler_setup_user_stack(
    struct mm* mm, char** argv, char** envp,
    uintptr_t* out_user_rsp, stack_t* out_stack
) {
    if (!mm || !out_user_rsp)
        return -E_INVAL;

    uintptr_t stack_va = STACK_UPPER_USPACE_ADDR - DEFAULT_STACK_PAGE_BYTES;
    physptr_t phys = pmm_alloc_pages_zeroed(DEFAULT_STACK_PAGE_AMOUNT);
    if (!phys)
        return -E_NOMEM;

    if (mm_map_phys(mm, stack_va, phys, DEFAULT_STACK_PAGE_AMOUNT,
                    MM_PROT_READ | MM_PROT_WRITE,
                    VM_OWNED | VM_USER) < 0) {
        pmm_free_pages(phys, DEFAULT_STACK_PAGE_AMOUNT);
        return -E_INVAL;
    }

    struct vma* vma = mm_vma_add(mm, stack_va,
        stack_va + DEFAULT_STACK_PAGE_BYTES,
        MM_PROT_READ | MM_PROT_WRITE,
        VM_OWNED | VM_USER | VM_STACK | VM_GROWSDOWN);
    if (!vma) {
        mm_unmap(mm, stack_va, DEFAULT_STACK_PAGE_AMOUNT);
        return -E_NOMEM;
    }

    void* host_top = (uint8_t*)PHYS_2_HHDM(phys) + DEFAULT_STACK_PAGE_BYTES;

    if (!_setup_user_stack_args(host_top, STACK_UPPER_USPACE_ADDR,
                                argv, envp, out_user_rsp)) {
        mm_unmap(mm, stack_va, DEFAULT_STACK_PAGE_AMOUNT);
        return -E_NOMEM;
    }

    if (out_stack) {
        out_stack->top = stack_va;
        out_stack->bottom = stack_va + DEFAULT_STACK_PAGE_BYTES;
        out_stack->size = DEFAULT_STACK_PAGE_BYTES;
    }

    return 0;
}

void _build_user_stack_frame(uint64_t** stack_top, uint64_t entry,
                        uint64_t user_rsp, uint16_t cs, uint16_t ss) {
    uint64_t base = (uint64_t)*stack_top;
    process_stack_frame* frame =
        (process_stack_frame*)(base - sizeof(process_stack_frame));

    memset(frame, 0, sizeof(process_stack_frame));

    frame->rip = entry;
    frame->cs = cs;
    frame->rflags = 0x202;
    frame->rsp = user_rsp;
    frame->ss = ss;

    *stack_top = (uint64_t*)frame;
}

pcb_t* new_usproc(
    pcb_t* parent, void* entry, char* name,
    struct mm* mm, char** argv, char** envp
) {
    Sys_Debug("Starting user task '%s'(page_dir: %p)\n", name,
              mm ? (void*)mm->page_dir : NULL);

    if (!mm) {
        Sys_Error("task '%s': no address space provided\n", name);
        return NULL;
    }

    pcb_t* proc = (pcb_t*)struct_kmalloc_align(pcb_t);
    if (!proc) {
        mm_put(mm);
        return NULL;
    }
    memset(proc, 0, sizeof(pcb_t));

    tid_t pid = _get_unused_tid();
    if (pid < 0) {
        Sys_Error("task '%s': no free pid available\n", name);
        aligned_free(proc);
        mm_put(mm);
        return NULL;
    }

    proc->pid = pid;
    proc->name = strdup(name);
    if (!proc->name) {
        _free_tid(pid);
        aligned_free(proc);
        mm_put(mm);
        return NULL;
    }

    proc->uid = 0;
    proc->gid = 0;
    proc->threads.first = NULL;
    proc->parent = parent;
    proc->childs.first = NULL;
    proc->mm = mm;

    if (scheduler_setup_user_heap(mm) < 0) {
        Sys_Error("task '%s': unable to allocate user heap\n", name);
        goto fail_proc;
    }

    physptr_t ft_phys = pmm_alloc_pages_zeroed(DEFAULT_FILE_TABLE_PAGES);
    if (!ft_phys) {
        Sys_Error("task '%s': unable to allocate user file table\n", name);
        goto fail_proc;
    }

    if (mm_map_phys(mm, DEFAULT_FILE_TABLE_START, ft_phys,
                    DEFAULT_FILE_TABLE_PAGES,
                    MM_PROT_READ | MM_PROT_WRITE, VM_OWNED) < 0) {
        pmm_free_pages(ft_phys, DEFAULT_FILE_TABLE_PAGES);
        goto fail_proc;
    }

    struct vma* ft_vma = mm_vma_add(
        mm, DEFAULT_FILE_TABLE_START,
        DEFAULT_FILE_TABLE_START + DEFAULT_FILE_TABLE_PAGES * MM_PAGE_SIZE,
        MM_PROT_READ | MM_PROT_WRITE, VM_OWNED);
    if (!ft_vma) {
        Sys_Error("task '%s': unable to record user file table\n", name);
        goto fail_proc;
    }

    proc->opened_file_table = DEFAULT_FILE_TABLE_START;
    proc->opened_file_table_phys = ft_phys;
    proc->cwd_i = NULL;

    tcb_t* main_thread = (tcb_t*)struct_kmalloc_align(tcb_t);
    if (!main_thread) {
        Sys_Error("task '%s': unable to allocate main thread\n", name);
        goto fail_proc;
    }
    memset(main_thread, 0, sizeof(tcb_t));
    *(uint32_t*)(main_thread->fp_state + 24) = 0x1F80;
    main_thread->process = proc;

    void* k_stack = (void*)page_kalloc(DEFAULT_STACK_PAGE_AMOUNT + 1);
    if (!k_stack) {
        Sys_Error("task '%s': unable to allocate kernel stack\n", name);
        aligned_free(main_thread);
        goto fail_proc;
    }

    main_thread->kernel_stack.top = (uintptr_t)k_stack;
    main_thread->kernel_stack.bottom = (uintptr_t)k_stack + DEFAULT_STACK_PAGE_BYTES;
    main_thread->kernel_stack.size = DEFAULT_STACK_PAGE_BYTES;

    uintptr_t user_rsp;
    if (scheduler_setup_user_stack(mm, argv, envp, &user_rsp,
                                   &main_thread->user_stack) < 0) {
        Sys_Error("task '%s': unable to set up user stack\n", name);
        page_kfree((uintptr_t)k_stack, DEFAULT_STACK_PAGE_AMOUNT + 1);
        aligned_free(main_thread);
        goto fail_proc;
    }

    main_thread->tid = _get_unused_tid();
    if (main_thread->tid < 0) {
        Sys_Error("task '%s': no free tid available\n", name);
        page_kfree((uintptr_t)k_stack, DEFAULT_STACK_PAGE_AMOUNT + 1);
        aligned_free(main_thread);
        goto fail_proc;
    }

    main_thread->state = TCB_STATE_STARTING_UP;
    main_thread->k_rsp = main_thread->kernel_stack.bottom;

    _build_user_stack_frame(
        (uint64_t**)&main_thread->k_rsp, (uint64_t)entry, user_rsp,
        USER_CODE_SEGMENT, USER_DATA_SEGMENT
    );

    main_thread->fs_base = 0;
    main_thread->gs_base = 0;

    spin_lock(&scheduler_lock);

    hlist_add_head(&main_thread->proc_list_node, &proc->threads);
    hlist_add_head(&main_thread->shed_list_node, &scheduler_threads);
    hlist_add_head(&proc->proclist_node, &_scheduler_processes_list_head);
    if (parent)
        hlist_add_head(&proc->siblings_list_node, &parent->childs);

    id_table_set_proc(proc->pid, proc);
    id_table_set_thread(main_thread->tid, main_thread);

    process_list_depth++;
    spin_unlock(&scheduler_lock);

    Sys_Success("task '%s': created successfully\n", name);
    return proc;

fail_proc:
    mm_put(mm);
    _free_tid(proc->pid);
    kfree(proc->name);
    aligned_free(proc);
    return NULL;
}



//exits
static void _usthread_exit_locked(tcb_t* t, int exit_code) {
    t->exit_code = exit_code;
    hlist_del(&t->shed_list_node);
    t->state = TCB_STATE_ZOMBIE;
}

void usthread_exit(tcb_t* t, int exit_code)
{
    if (!t || t->process == kernel_proc)
        return;

    spin_lock(&scheduler_lock);
    if (t->state & TCB_STATE_ZOMBIE) {
        spin_unlock(&scheduler_lock);
        return;
    }
    _usthread_exit_locked(t, exit_code);
    spin_unlock(&scheduler_lock);

    if (t->user_stack.top && t->process && t->process->mm) {
        mm_unmap(t->process->mm, t->user_stack.top,
                 t->user_stack.size / MM_PAGE_SIZE);
        t->user_stack = (stack_t){0};
    }
}


void usproc_exit(pcb_t* proc, int exit_code) {
    if (!proc || proc == kernel_proc) return;

    spin_lock(&scheduler_lock);
    if (proc->state & PCB_STATE_ZOMBIE) {
        spin_unlock(&scheduler_lock);
        return;
    }

    struct hlist_node* tn = proc->threads.first;
    while (tn) {
        tcb_t* t = container_of(tn, tcb_t, proc_list_node);
        if (!(t->state & TCB_STATE_ZOMBIE))
            _usthread_exit_locked(t, (t == current_thread) ? exit_code : -1);
        tn = tn->next;
    }
    proc->exit_code = exit_code;
    proc->state     = PCB_STATE_ZOMBIE;
    spin_unlock(&scheduler_lock);

    for (tn = proc->threads.first; tn; tn = tn->next)
        container_of(tn, tcb_t, proc_list_node)->user_stack = (stack_t){0};
}

//reapers
int reap_us_thread(tcb_t* t) {
    if (!t) return -1;
    pcb_t* proc = t->process;
    if (!proc || proc == kernel_proc) {
        Sys_Error("reap_us_thread: tid %u has no user process\n", t->tid);
        return -1;
    }
    if (!(t->state & TCB_STATE_ZOMBIE)) {
        Sys_Error("reap_us_thread: tid %u has not exited\n", t->tid);
        return -1;
    }
#if (DEBUG_REAPER)
    Sys_log("reaped thread %u (proc '%s') exit=%d\n", t->tid, proc->name, t->exit_code);
#endif
    spin_lock(&scheduler_lock);
    hlist_del(&t->proc_list_node);
    id_table_clear(t->tid);
    bool proc_empty = (proc->threads.first == NULL);
    spin_unlock(&scheduler_lock);

    _free_tid(t->tid);
    page_kfree(t->kernel_stack.top, ADDR_TO_PAGE(t->kernel_stack.size));
    aligned_free(t);// TOFIX

    if (proc_empty && (proc->state & PCB_STATE_ZOMBIE))
        reap_us_proc(proc);

    return 0;
}

int reap_us_proc(pcb_t* proc) {
    if (!proc || proc == kernel_proc) return -1;
    if (!(proc->state & PCB_STATE_ZOMBIE)) {
        Sys_Error("reap_us_proc: proc '%s' has not exited\n", proc->name);
        return -1;
    }
    if (proc->threads.first) {
        Sys_Error("reap_us_proc: proc '%s' still has un-reaped threads\n", proc->name);
        return -1;
    }

    spin_lock(&scheduler_lock);
    hlist_del(&proc->proclist_node);
    if (proc->parent) hlist_del(&proc->siblings_list_node);
    process_list_depth--;
    id_table_clear(proc->pid);
    spin_unlock(&scheduler_lock);

    if (proc->mm) mm_put(proc->mm);

    _free_tid(proc->pid);
    kfree(proc->name);
    aligned_free(proc);
    return 0;

}

void reap_us_proc_threads(pcb_t* proc) {
    struct hlist_node* tn;
    while ((tn = proc->threads.first))
        reap_us_thread(container_of(tn, tcb_t, proc_list_node));
}









    
    











tcb_t* new_thread(pcb_t* proc, void* entry, uint16_t starting_state) {
    bool is_kthread = (proc == NULL);
    if (is_kthread) proc = kernel_proc;

    tcb_t* new_thread = (tcb_t*)struct_kmalloc_align(tcb_t);
    if (!new_thread) return NULL;
    memset(new_thread, 0, sizeof(tcb_t));

    *(uint32_t*)(new_thread->fp_state + 24) = 0x1F80; // MXCSR def
    new_thread->process = proc;

    size_t kstack_amount = DEFAULT_STACK_PAGE_AMOUNT;
    physptr_t kstack_pages = page_kalloc(kstack_amount);
    if (!kstack_pages) {
        kfree(new_thread);
        return NULL;
    }

    new_thread->kernel_stack.top    = kstack_pages;
    new_thread->kernel_stack.bottom = kstack_pages + DEFAULT_STACK_PAGE_BYTES;
    new_thread->kernel_stack.size   = DEFAULT_STACK_PAGE_BYTES;

    new_thread->tid = _get_unused_tid();
    if (new_thread->tid < 0) {
        page_kfree(kstack_pages, kstack_amount);
        kfree(new_thread);
        return NULL;
    }

    new_thread->state = starting_state;
    new_thread->k_rsp = new_thread->kernel_stack.bottom;

    if (is_kthread) {
        // no ustack, kernel stack frame(kernel segments)
        _build_kernel_stack_frame(&new_thread->k_rsp, (uint64_t)entry);
        new_thread->user_stack = (stack_t){0};
    } else {
        physptr_t user_stack_phys = pmm_alloc_pages_zeroed(DEFAULT_STACK_PAGE_AMOUNT);
        if (!user_stack_phys) {
            _free_tid(new_thread->tid);
            page_kfree(kstack_pages, kstack_amount);
            aligned_free(new_thread);
            return NULL;
        }

        uintptr_t user_stack_va = mm_find_gap(proc->mm,
            STACK_LOWER_USPACE_ADDR, STACK_UPPER_USPACE_ADDR,
            DEFAULT_STACK_PAGE_AMOUNT);

        if (!user_stack_va) {
            pmm_free_pages(user_stack_phys, DEFAULT_STACK_PAGE_AMOUNT);
            _free_tid(new_thread->tid);
            page_kfree(kstack_pages, kstack_amount);
            aligned_free(new_thread);
            return NULL;
        }

        if (mm_map_phys(
                proc->mm, user_stack_va, user_stack_phys,
                DEFAULT_STACK_PAGE_AMOUNT,
                MM_PROT_READ | MM_PROT_WRITE,
                VM_OWNED | VM_USER
            ) < 0) {
                pmm_free_pages(user_stack_phys, DEFAULT_STACK_PAGE_AMOUNT);
                _free_tid(new_thread->tid);
                page_kfree(kstack_pages, kstack_amount);
                aligned_free(new_thread);
                return NULL;
        }

        struct vma* vma = mm_vma_add(proc->mm, user_stack_va,
            user_stack_va + DEFAULT_STACK_PAGE_BYTES,
            MM_PROT_READ | MM_PROT_WRITE,
            VM_OWNED | VM_USER | VM_STACK | VM_GROWSDOWN);

        if (!vma) {
            mm_unmap(proc->mm, user_stack_va, DEFAULT_STACK_PAGE_AMOUNT);
            _free_tid(new_thread->tid);
            page_kfree(kstack_pages, kstack_amount);
            aligned_free(new_thread);
            return NULL;
        }

        new_thread->user_stack.top = user_stack_va;
        new_thread->user_stack.bottom =
            user_stack_va + DEFAULT_STACK_PAGE_BYTES;
        new_thread->user_stack.size = DEFAULT_STACK_PAGE_BYTES;

        // the stack grows down from the high end
        _build_user_stack_frame(
            (uint64_t**)&new_thread->k_rsp,
            (uint64_t)entry,
            user_stack_va + DEFAULT_STACK_PAGE_BYTES,
            USER_CODE_SEGMENT,
            USER_DATA_SEGMENT
        );
    }


    spin_lock(&scheduler_lock);
    hlist_add_head(&new_thread->proc_list_node, &proc->threads);
    hlist_add_head(&new_thread->shed_list_node, &scheduler_threads);
    id_table_set_thread(new_thread->tid, new_thread);
    spin_unlock(&scheduler_lock);

    return new_thread;
}



















extern uint8_t fpu_enabled;
void* sched_next_process_core(uint64_t saved_rsp) {
    if (!try_lock(&scheduler_lock)) {
        return (void*)saved_rsp;//later would be other probably 
    }
    tcb_t* current = current_thread;
    current->k_rsp = saved_rsp;

    current->fs_base = rdmsr(MSR_FS_BASE);
    current->gs_base = rdmsr(MSR_GS_BASE);
    if (fpu_enabled) {
        fxsave_state(current->fp_state);
    }

#if SCHEDULER_PROC_LIST_DEBUG
    static uint32_t _tick = 0;
    if (++_tick >= SCHED_LOG_INTERVAL) {
        _tick = 0;
        _log_all_processes();
    }
#endif
    
    struct hlist_node* next_node = current->shed_list_node.next;
    tcb_t* next = NULL;

    while (true) {
        if (!next_node)
            next_node = scheduler_threads.first;

        if (!next_node) {
            next = current;
            break;
        }

        tcb_t* cand = container_of(next_node, tcb_t, shed_list_node);

        if (cand->state & TCB_STATE_RUNNABLE) {
            next = cand;
            break;
        }

        if (next_node == &current->shed_list_node) {
            next = current;
            break;
        }

        next_node = next_node->next;
    }

    current_thread = next;
    current_process = next->process;

    cr3_set(next->process->mm->page_dir);

    

    wrmsr(MSR_FS_BASE, next->fs_base);
    wrmsr(MSR_GS_BASE, next->gs_base);
    if (fpu_enabled) {
        fxrstor_state(next->fp_state);
    }

    set_tss_sp(next->kernel_stack.bottom);
    
    spin_unlock(&scheduler_lock);
    
    return (void*)next->k_rsp;
}

extern void _ret_to_next_process(void* rsp);

void yield_core(uintptr_t sp) {
    current_thread->dbg_in_syscall = false;
    _ret_to_next_process(sched_next_process_core(sp));
}


void _kernel_yield();

void _yield() {
    if(task_switching_flag) _kernel_yield();
}































//debug 




#define PROC_LOG_BUF_SIZE   4096
#define STACK_DUMP_BYTES 256

static void _append_stack_hexdump(char* buf, size_t* off, size_t cap,
                                   const char* label, uintptr_t start_vaddr) {
    int n = sprintf_(buf + *off, "    %s @ 0x%016llx:\n",
                      label, (unsigned long long)start_vaddr);
    if (n > 0) *off += (size_t)n;

    uint64_t* words = (uint64_t*)start_vaddr;
    int rows = (STACK_DUMP_BYTES / 8) / 4;

    for (int row = 0; row < rows; row++) {
        if (*off + 128 >= cap) return; 

        n = sprintf_(buf + *off, "      0x%016llx:",
                      (unsigned long long)(start_vaddr + row * 32));
        if (n > 0) *off += (size_t)n;

        for (int col = 0; col < 4; col++) {
            n = sprintf_(buf + *off, " %016llx",
                          (unsigned long long)words[row * 4 + col]);
            if (n > 0) *off += (size_t)n;
        }

        n = sprintf_(buf + *off, "\n");
        if (n > 0) *off += (size_t)n;
    }
}

void log_process_full(pcb_t* proc) {
    if (!proc) return;

    static char buf[PROC_LOG_BUF_SIZE];
    size_t off = 0;
    int n;

    cli();
    spin_lock(&scheduler_lock);

    n = sprintf_(buf + off,
        "=================================================================================================\n"
        "PROCESS DUMP: pid=%u name=%s state=0x%04x exit_code=%d uid=%u gid=%u\n"
        "  parent=%p (pid=%d)\n"
        "  page_dir=0x%016llx\n"
        "  brk:    start=0x%016llx current=0x%016llx mmap_base=0x%016llx\n"
        "  files:  opened_file_table=0x%016llx cwd_i=%p\n"
        "  threads_head=%p  children_head=%p\n",
        (unsigned)proc->pid,
        proc->name ? proc->name : "(null)",
        (unsigned)proc->state,
        proc->exit_code,
        (unsigned)proc->uid,
        (unsigned)proc->gid,
        (void*)proc->parent,
        proc->parent ? (int)proc->parent->pid : -1,
        (unsigned long long)proc->mm->page_dir,
        (unsigned long long)proc->mm->brk_start,
        (unsigned long long)proc->mm->brk,
        (unsigned long long)proc->mm->mmap_base,
        (unsigned long long)proc->opened_file_table,
        (void*)proc->cwd_i,
        (void*)proc->threads.first,
        (void*)proc->childs.first
    );
    if (n > 0) off += (size_t)n;

    int tcount = 0;
    struct hlist_node* tn = proc->threads.first;

    while (tn) {
        tcb_t* t = container_of(tn, tcb_t, proc_list_node);
        tcount++;

        n = sprintf_(buf + off,
            "-------------------------------------------------------------------------------------------\n"
            "  THREAD tid=%u state=0x%04x (%s) exit_code=%d\n"
            "    k_rsp=0x%016llx\n"
            "    kernel_stack: top=0x%016llx bottom=0x%016llx size=0x%016llx\n"
            "    user_stack:   top=0x%016llx bottom=0x%016llx size=0x%016llx\n"
            "    fs_base=0x%016llx gs_base=0x%016llx\n",
            (unsigned)t->tid,
            (unsigned)t->state,
            _tcb_state_str(t->state),
            t->exit_code,
            (unsigned long long)t->k_rsp,
            (unsigned long long)t->kernel_stack.top,
            (unsigned long long)t->kernel_stack.bottom,
            (unsigned long long)t->kernel_stack.size,
            (unsigned long long)t->user_stack.top,
            (unsigned long long)t->user_stack.bottom,
            (unsigned long long)t->user_stack.size,
            (unsigned long long)t->fs_base,
            (unsigned long long)t->gs_base);
        if (n > 0) off += (size_t)n;

        n = sprintf_(buf + off, "    fp_state[0:32]:");
        if (n > 0) off += (size_t)n;
        uint8_t* fp = (uint8_t*)t->fp_state;
        for (int i = 0; i < 32; i++) {
            n = sprintf_(buf + off, " %02x", fp[i]);
            if (n > 0) off += (size_t)n;
        }
        n = sprintf_(buf + off, "\n");
        if (n > 0) off += (size_t)n;

        if (off + 1024 >= PROC_LOG_BUF_SIZE) { Sys_log("%s",buf); off = 0; }

        if (t->k_rsp) _append_stack_hexdump(buf, &off, PROC_LOG_BUF_SIZE,
                                   "kernel stack (from k_rsp)", t->k_rsp);

        if (t->user_stack.top && proc->mm) {
            physptr_t phys = mm_virt_to_phys(proc->mm, t->user_stack.top);
            if (phys) {
                _append_stack_hexdump(
                    buf, &off, PROC_LOG_BUF_SIZE,
                    "user stack (phys, HHDM view)",
                    (uintptr_t)PHYS_2_HHDM(phys)
                );
            }
        }


        if (off + 1024 >= PROC_LOG_BUF_SIZE) { Sys_log("%s",buf); off = 0; }

        tn = tn->next;
    }

    n = sprintf_(buf + off,
        "  total_threads=%d\n"
        "=================================================================================================\n\n",
        tcount);
    if (n > 0) off += (size_t)n;

    Sys_log("%s", buf);

    spin_unlock(&scheduler_lock);
    sti();
}

static void _log_process_tree_rec(pcb_t* proc)
{
    if (!proc) return;

    log_process_full(proc);
    struct hlist_node* cn = proc->childs.first;

    while (cn) {
        pcb_t* child = container_of(cn, pcb_t, siblings_list_node);

        struct hlist_node* next = cn->next;

        _log_process_tree_rec(child);

        cn = next;
    }
}

void _log_process_tree()
{
    struct hlist_node* pn = _scheduler_processes_list_head.first;
    while (pn) {
        pcb_t* proc = container_of(pn, pcb_t, proclist_node);

        struct hlist_node* next = pn->next;

        if (!proc->parent)
            _log_process_tree_rec(proc);

        pn = next;
    }
}

__attribute__((noreturn))
void kill_current_process(cpu_registers_t* regs, int exit_code, const char* reason) {
    if (!current_process || IS_KTHREAD(current_thread)) {
        Sys_Fatal("Kernel task fault: %s rip=%#lx\n", reason, regs->rip);
        panic(reason);
    }

    Sys_Error("Process %d killed: %s (%s, rip=%#lx)\n",
              current_process->pid, reason, RING_TO_STR(regs->cs), regs->rip);

    usproc_exit(current_process, exit_code);
    for (;;) yield_core(regs->rsp);
}

int scheduler_setup_user_heap(struct mm* mm)
{
    if (!mm)
        return -E_INVAL;

    mm->brk_start = DEFAULT_USER_HEAP_START;
    mm->brk = DEFAULT_USER_HEAP_END;

    return mm_alloc_anon(
        mm, DEFAULT_USER_HEAP_START, DEFAULT_USER_HEAP_PAGES,
        MM_PROT_READ | MM_PROT_WRITE,
        VM_OWNED | VM_USER
    );
}