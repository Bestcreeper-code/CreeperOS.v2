#include "arch/locks.h"
#include  "arch/mm.h"
#include "asm/asm.h"
#include "build.h"
#include "config.h"
#include "cpu/gdt.h"
#include "debug/Logger.h"
#include "defines/compiler_defs.h"
#include "defines/container_of.h"
#include "defines/err_codes.h"
#include "defines/types.h"
#include "drivers/drivers.h"
#include "executable/elf/execve.h"
#include "executable/elf/fork.h"
#include "memory/memory.h"
#include "memory/mm.h"
#include "memory/pmm.h"

#include "rtc/rtc.h"
#include "scheduler/scheduler.h"
#include "string/string.h"

#include "timer/time.h"
#include "timer/timers.h"
#include "syscall.h"
#include "vfs/fs.h"
#include "vfs/vfs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>







#define MSR_STAR            0xC0000081
#define MSR_LSTAR           0xC0000082
#define MSR_SYSCALL_MASK    0xC0000084
#define MSR_EFER            0xC0000080

extern void _syscall_entry();

int syscall_init() {

    wrmsr(MSR_EFER, rdmsr(MSR_EFER) | 1);

    uint64_t star = ((uint64_t)(USER_CODE_SEGMENT - 16) << 48) |
                    ((uint64_t)(KERNEL_CODE_SEGMENT)     << 32);
    wrmsr(MSR_STAR, star);

    wrmsr(MSR_LSTAR, (uint64_t)_syscall_entry);
    wrmsr(MSR_SYSCALL_MASK, (1 << 9) | (1 << 10)); // IF | DF

    // void _int80_handler();
    // setup_interrupt_vector(0x80, _int80_handler, IRQ_FLAG_USER );
    return 0;
}
REGISTER_DRIVER_CORE(syscalls, syscall_init);




static char** _copy_user_strv(const __user char* const uarr[])
{
    if (!uarr) return NULL;

    __user char* uptrs[EXEC_ARGV_MAX];
    size_t n = 0;

    for (; n < EXEC_ARGV_MAX; n++) {
        __user char* p;
        if (copy_from_user(&p, (const __user void*)&uarr[n], sizeof(p)) != 0)
            return NULL;
        if (!p) break;
        uptrs[n] = p;
    }

    char** out = kmalloc((n + 1) * sizeof(char*));
    if (!out) return NULL;

    for (size_t i = 0; i < n; i++) {
        char* kstr = kmalloc(EXEC_ARG_MAXLEN);
        if (!kstr) {
            for (size_t j = 0; j < i; j++) kfree(out[j]);
            kfree(out);
            return NULL;
        }
        if (strncpy_from_user(kstr, (const __user char*)uptrs[i], EXEC_ARG_MAXLEN) < 0)
            kstr[EXEC_ARG_MAXLEN - 1] = '\0';
        out[i] = kstr;
    }
    out[n] = NULL;
    return out;
}

static void _free_strv(char** v)
{
    if (!v) return;
    for (size_t i = 0; v[i]; i++) kfree(v[i]);
    kfree(v);
}

static struct inode* resolve_at(int dfd, const char* kpath)
{
    if (kpath[0] == '/')
        return path_resolve_start(kpath);

    if (dfd == AT_FDCWD)
        return current_process->cwd_i;

    if (dfd < 0 || dfd >= DEFAULT_FILE_TABLE_ENTRIES)
        return NULL;

    if (!current_process->opened_file_table)
        return NULL;

    file* table = (file*)current_process->opened_file_table;

    if (!table[dfd].f_inode)
        return NULL;

    if (!S_ISDIR(table[dfd].f_inode->i_mode))
        return NULL;

    return table[dfd].f_inode;
}

ssize_t syscall_handler(
    register_t rax, //syscall number
    register_t rdi, //arg1
    register_t rsi, //arg2
    register_t rdx, //arg3
    register_t r10, //arg4
    register_t r8,  //arg5
    register_t r9,  //arg6
    register_t rsp  //stack ptr
) {
    current_thread->dbg_in_syscall = true;
#if (SYSCALL_DEBUG)
    Sys_Debug("(%s:%d)syscall: rax=%#lx, rdi=%#lx, rsi=%#lx, rdx=%#lx, r10=%#lx, r8=%#lx, r9=%#lx, rsp=%#lx \n",
        current_process->name, current_thread->tid ,rax, rdi, rsi, rdx, r10, r8, r9, rsp);
#endif

    ssize_t ret;

    switch (rax) {

        case SYS_READ: // sys_read
            ret = sys_read(rdi, (__user void*)rsi, rdx);
            break;

        case SYS_WRITE: // sys_write
            ret = sys_write(rdi, (const __user void*)rsi, rdx);
            break;

        case SYS_OPEN: // sys_open
            ret = sys_open((const __user char*)rdi, rsi, rdx);
            break;

        case SYS_CLOSE: // sys_close
            ret = sys_close(rdi);
            break;

        case SYS_LSEEK:
            ret = sys_lseek(rdi, rsi, rdx);
            break;

        case SYS_MMAP:
            ret = (ssize_t)sys_mmap(rdi, rsi, rdx, r10, r8, r9);
            break;
        
        case SYS_MPROTECT:
            ret = sys_mprotect(rdi, rsi, rdx);
            break;
        
        case SYS_MUNMAP:
            ret = sys_munmap(rdi, rsi);
            break;

        case SYS_BRK:
            ret = sys_brk(rdi);
            break;
        
        case SYS_ACCESS: // sys_access
            ret = sys_access((const __user char*)rdi, rsi);
            break;

        case SYS_SCHED_YIELD: // sys_sched_yield
            yield_core(rsp);
            ret = 0;
            break;

        case SYS_DUP: // sys_dup
            ret = sys_dup(rdi);
            break;

        case SYS_DUP2: // sys_dup2
            ret = sys_dup2(rdi, rsi);
            break;

        case SYS_GETPID:
            ret = sys_getpid();
            break;
            
        case SYS_FORK:
            ret = sys_fork(rsp);
            break;
            
        case SYS_EXECVE:
            ret = sys_execve(
                (const __user char* )rdi,
                (const __user char**)rsi,
                (const __user char**)rdx,
                rsp
            );
            break;
            
        case SYS_EXIT: // sys_exit
            sys_exit(rdi, rsp);
            //i swear... if that ret =s there is a big issue
            ret = 0;
            break;

        case SYS_WAIT4: // sys_wait4
            ret = sys_wait4(rdi, (__user int*)rsi, rdx, (__user void*)r10, rsp);
            break;
            
        case SYS_UNAME:
            ret = sys_uname((__user struct utsname*)rdi);
            break;

        case SYS_GETCWD:
            ret = (ssize_t)sys_getcwd((__user char*)rdi, rsi);
            break;

        case SYS_CHDIR: // sys_chdir
            ret = sys_chdir((const __user char*)rdi);
            break;
            
        case SYS_MKDIR: // sys_mkdir
            ret = sys_mkdir((const __user char*)rdi, rsi);
            break;

        case SYS_RMDIR: // sys_rmdir
            ret = sys_rmdir((const __user char*)rdi);
            break;

        case SYS_CREATE: // sys_creat
            ret = sys_create((const __user char*)rdi, rsi);
            break;

        case SYS_UNLINK: // sys_unlink
            ret = sys_unlink((const __user char*)rdi);
            break;
        
        case SYS_GETUID:
            ret = sys_getuid();
            break;

        case SYS_GETGID:
            ret = sys_getgid();
            break;

        case SYS_SETUID:
            ret = sys_setuid(rdi);
            break;

        case SYS_SETGID:
            ret = sys_setgid(rdi);
            break;
           
        case SYS_GETGROUPS: 
            ret = sys_getgroups((size_t)rdi, (__user gid_t*)rsi);
            break;

        case SYS_SETGROUPS: 
            ret = sys_getgroups((size_t)rdi, (__user gid_t*)rsi);
            break;

        case SYS_ARCH_PRCTL:
            ret = sys_arch_prctl(rdi, (unsigned long*) rsi);
            break;
        case SYS_GETTID:
            ret = sys_gettid();
            break;

        case SYS_GETDENTS64: // sys_getdents64
            ret = sys_getdents64(rdi, (__user void*)rsi, rdx);
            break;
        
        case SYS_CLOCK_GETTIME:
            ret = sys_clock_gettime(rdi, (__user timespec*)rsi);
            break;

        case SYS_OPENAT: // sys_openat
            ret = sys_openat(rdi, (const __user char*)rsi, rdx, r10);
            break;

        case SYS_MKDIRAT: // sys_mkdirat
            ret = sys_mkdirat(rdi, (const __user char*)rsi, rdx);
            break;

        case SYS_UNLINKAT: // sys_unlinkat
            ret = sys_unlinkat(rdi, (const __user char*)rsi, rdx);
            break;
        
        default:
#if (SYSCALL_DEBUG)
            Sys_Error("Unknown syscall: %lx\n", rax);
#endif
            ret = -E_INVAL;
    }
    
    current_thread->dbg_in_syscall = false;
    return ret;
}





int sys_open(
    const __user char* filename,
    int flags,
    int mode
) {
#if (SYSCALL_DEBUG ==2)
    Sys_Debug("open called: filename=%p, flags=%x, mode=%o\n",
        (void*)filename, (unsigned)flags, (unsigned)mode);
#endif

    if (!filename)
        return -E_INVAL;

    if (!current_process->opened_file_table)
        return -E_INVAL;

    char kpath[PATH_MAX];
    strncpy_from_user(kpath, (const __user char*)filename, sizeof(kpath));

    struct inode* start = path_resolve_start(kpath);
    if (!start)
        return -E_INVAL;

    
    file* table = (file*)current_process->opened_file_table;
    int fd = -1;
    
    for (int i = 3; i < DEFAULT_FILE_TABLE_ENTRIES; i++) {
        if (!table[i].f_inode) { fd = i; break; }
    }
    if (fd < 0)
        return -E_INVAL;

    struct dentry* d = kpath_lookup(start, kpath);

    if (!d) {
        if (!(flags & O_CREAT))
            return -E_INVAL;

        int ret = kpath_create(start, kpath, (umode_t)mode | S_IFREG, false);
        if (ret < 0)
            return ret;

        d = kpath_lookup(start, kpath);
        if (!d)
            return -E_INVAL;
    }

    table[fd].f_inode      = d->inode;
    table[fd].f_pos        = 0;
    table[fd].f_flags      = (uint32_t)flags;
    table[fd].f_ops        = d->inode->i_fop;
    table[fd].private_data = NULL;

    atomic_fetch_add(&d->inode->i_count, 1);

    if (table[fd].f_ops && table[fd].f_ops->open) {
        int ret = table[fd].f_ops->open(d->inode, &table[fd]);
        if (ret < 0) {
            atomic_fetch_sub(&d->inode->i_count, 1);
            table[fd].f_inode = NULL;
            table[fd].f_ops   = NULL;
            return ret;
        }
    }

    return fd;
}


ssize_t sys_read(
    int fd,
    __user void* buf,
    size_t count
) {
#if (SYSCALL_DEBUG ==2)
    Sys_Debug("read called: fd=%d, buf=%p, count=%ld\n",
        (int)fd, (void*)buf, count);
#endif

    if (!buf)
        return -E_INVAL;

    if (!current_process->opened_file_table)
        return -E_INVAL;

    if (fd >= DEFAULT_FILE_TABLE_ENTRIES)
        return -E_INVAL;

    file* fil = &((file*)current_process->opened_file_table)[fd];

    if (!fil->f_inode || !fil->f_ops || !fil->f_ops->read)
        return -E_INVAL;

    char* kbuf = kmalloc(count);
    if (!kbuf)
        return -E_NOMEM;

    int ret = -E_ACCES;

    unsigned int access = fil->f_flags & O_ACCMODE;
    if (access == O_RDONLY || access == O_RDWR)
        ret = fil->f_ops->read(fil, kbuf, count, &fil->f_pos);

    if (ret > 0) {
        if (copy_to_user((void __user*)buf, kbuf, ret) != 0) {
            kfree(kbuf);
            return -E_FAULT;
        }
    }

    kfree(kbuf);

    return ret;
}

ssize_t sys_write(
    int fd,
    const __user void* buf,
    size_t count
) {
#if (SYSCALL_DEBUG ==2)
    Sys_Debug("write called: fd=%d, buf=%p, count=%ld\n",
        (int)fd, (void*)buf, count);
#endif
    file* table = (file*)current_process->opened_file_table;
    if (fd == 1 && !table[1].f_inode) {
        Sys_log_NoPos("%.*s",(int)count, (char*)buf);
        return count;
    } else if(fd == 2 && !table[2].f_inode) {
        Sys_log_NoPos(ESC_RED"%.*s\n"ESC_RESET,(int)count, (char*)buf);
        return count;
    }

    if (!buf)
        return -E_INVAL;

    if (!current_process->opened_file_table)
        return -E_INVAL;

    if (fd >= DEFAULT_FILE_TABLE_ENTRIES)
        return -E_INVAL;
    
    file* fil = &((file*)current_process->opened_file_table)[fd];

    if (!fil->f_inode || !fil->f_ops || !fil->f_ops->write)
        return -E_INVAL;

    char* kbuf = kmalloc(count);
    if (!kbuf)
        return -E_NOMEM;

    if (copy_from_user(kbuf, (const void __user*)buf, count) != 0) {
        kfree(kbuf);
        return -E_FAULT;
    }

    int ret = -E_ACCES;

    unsigned int access = fil->f_flags & O_ACCMODE;
    if (access == O_WRONLY || access == O_RDWR)
        ret = fil->f_ops->write(fil, kbuf, count, &fil->f_pos);

    kfree(kbuf);

    return ret;
}


int sys_close(
    int fd
) {
#if (SYSCALL_DEBUG ==2)
    Sys_Debug("close called: fd=%d\n", (int)fd);
#endif

    if (!current_process->opened_file_table)
        return -E_INVAL;

    if (fd >= DEFAULT_FILE_TABLE_ENTRIES)
        return -E_INVAL;

    file* fil = &((file*)current_process->opened_file_table)[fd];

    if (!fil->f_inode)
        return -E_INVAL;

    int ret = 0;
    if (fil->f_ops && fil->f_ops->release)
        ret = fil->f_ops->release(fil->f_inode, fil);

    if (fil->f_inode)
        atomic_fetch_sub(&fil->f_inode->i_count, 1);

    fil->f_inode     = NULL;
    fil->f_ops       = NULL;
    fil->f_pos       = 0;
    fil->f_flags     = 0;
    fil->private_data = NULL;

    return ret;
}



loff_t sys_lseek(
    unsigned int fd,
    loff_t offset,
    unsigned int origin
) {
    if(fd<3) return -E_SPIPE;

    if (!current_process->opened_file_table)
        return -E_INVAL;

    if (fd >= DEFAULT_FILE_TABLE_ENTRIES)
        return -E_INVAL;

    file* fil = &((file*)current_process->opened_file_table)[fd];

    if (!fil->f_inode )
        return -E_INVAL;

    if(fil->f_ops && fil->f_ops->lseek) return fil->f_ops->lseek(fil, offset, origin);
    return -E_INVAL;
    
}


void* sys_mmap(uintptr_t addr, size_t len, unsigned long prot,
               unsigned long flags, unsigned long fd, loff_t off)
{
    uint64_t ret = -E_INVAL;

    size_t pages = (len + MM_PAGE_SIZE - 1) / MM_PAGE_SIZE; 

    if (!current_process || !current_process->mm)
        return (void*)-E_INVAL;

    if (flags & MAP_ANONYMOUS) {
        struct mm* mm = current_process->mm;
        size_t pages = (len + MM_PAGE_SIZE - 1) / MM_PAGE_SIZE;
        if (!pages)
            return (void*)-E_INVAL;

        uintptr_t size = pages * MM_PAGE_SIZE;
        uintptr_t va;

        if (flags & MAP_FIXED) {
            if (addr & (MM_PAGE_SIZE - 1)) return (void*)-E_INVAL;
            va = addr;
            if (mm_find_gap(mm, va, va + size, pages) != va) return (void*)-E_INVAL;
        } else {
            (void)addr;
            va = mm_find_gap(mm, mm->mmap_base, MM_MMAP_TOP, pages);
            if (!va) return (void*)-E_NOMEM;
        }

        uint32_t vma_prot = 0;
        if (prot & PROT_READ)
            vma_prot |= MM_PROT_READ;
        if (prot & PROT_WRITE)
            vma_prot |= MM_PROT_WRITE;
        if (prot & PROT_EXEC)
            vma_prot |= MM_PROT_EXEC;
        if (vma_prot == 0)
            vma_prot = MM_PROT_READ | MM_PROT_WRITE;

        if (mm_alloc_anon(mm, va, pages, vma_prot,
                          VM_OWNED | VM_ANON | VM_USER) < 0)
            return (void*)-E_NOMEM;

        if (va + size > mm->mmap_base)
            mm->mmap_base = va + size;
        return (void*)va;
    } else { // fd mmap
        if (!pages || (off & (MM_PAGE_SIZE - 1)))
            return (void*)-E_INVAL;

        
        if (fd >= DEFAULT_FILE_TABLE_ENTRIES)
            return (void*)-E_BADF;
        
        if (!current_process->opened_file_table)
            return (void*)-E_INVAL;

        file* fil = &((file*)current_process->opened_file_table)[fd];
        if (!fil->f_ops || !fil->f_ops->mmap) return (void*)-E_NODEV;

        struct mm* mm = current_process->mm;
        uintptr_t size = pages * MM_PAGE_SIZE;

        uintptr_t gap_base = mm_find_gap(mm, mm->mmap_base, MM_MMAP_TOP, pages);
        if (!gap_base) return (void*)-E_NOMEM;

        uint32_t vma_prot = 0;
        if (prot & PROT_READ) vma_prot |= MM_PROT_READ;
        if (prot & PROT_WRITE) vma_prot |= MM_PROT_WRITE;
        if (prot & PROT_EXEC) vma_prot |= MM_PROT_EXEC;

        uint32_t vma_flags = VM_USER | ((flags & MAP_SHARED) ? VM_SHARED : VM_COW);

        struct vma* range = mm_vma_add(mm, gap_base, gap_base + size, vma_prot, vma_flags);
        if (!range) return (void*)-E_NOMEM;

        range->file = fil;
        range->file_page_off = off / MM_PAGE_SIZE;

        int err = fil->f_ops->mmap(fil, range);
        if (err != 0) {
            mm_vma_remove(mm, range);
            return (void*)(intptr_t)err;
        }

        if (gap_base + size > mm->mmap_base) mm->mmap_base = gap_base + size;

        return (void*)gap_base;
    }
}



int sys_mprotect(uintptr_t start, size_t len, unsigned long prot)
{
    struct mm* mm = current_process ? current_process->mm : NULL;
    if (!mm)
        return -E_INVAL;

    uint32_t mm_prot = 0;
    if (prot & PROT_READ)
        mm_prot |= MM_PROT_READ;
    if (prot & PROT_WRITE)
        mm_prot |= MM_PROT_WRITE;
    if (prot & PROT_EXEC)
        mm_prot |= MM_PROT_EXEC;

    return mm_protect(mm, start, len, mm_prot);
}



int sys_munmap(uintptr_t addr, size_t len)
{
    if (!current_process || !current_process->mm)
        return -E_INVAL;

    uintptr_t start = addr & ~(MM_PAGE_SIZE - 1);
    uintptr_t end =
        (addr + len + MM_PAGE_SIZE - 1) & ~(MM_PAGE_SIZE - 1);

    if (end <= start)
        return 0;

    return mm_unmap(current_process->mm, start,
                    (end - start) / MM_PAGE_SIZE);
}



uintptr_t sys_brk(size_t brk)
{
    struct mm* mm = current_process->mm;
    if (!mm)
        return (uintptr_t)-E_INVAL;

    if (brk == 0)
        return mm->brk;

    if (brk < mm->brk_start)
        return (uintptr_t)-E_INVAL;

    uintptr_t old_page = (mm->brk + MM_PAGE_SIZE - 1) & ~(MM_PAGE_SIZE - 1);
    uintptr_t new_page = (brk + MM_PAGE_SIZE - 1) & ~(MM_PAGE_SIZE - 1);

    if (new_page > old_page) {
        size_t pages = (new_page - old_page) / MM_PAGE_SIZE;

        physptr_t phys = pmm_alloc_pages_zeroed(pages);
        if (!phys)
            return (uintptr_t)-E_NOMEM;

        if (mm_map_phys(mm, old_page, phys, pages,
                        MM_PROT_READ | MM_PROT_WRITE,
                        VM_OWNED | VM_USER) < 0) {
            pmm_free_pages(phys, pages);
            return (uintptr_t)-E_INVAL;
        }

        
        struct vma* heap_vma = (old_page > mm->brk_start) 
            ? mm_find_vma(mm, old_page - 1) : NULL;

        if (heap_vma && heap_vma->end == old_page &&
            (heap_vma->flags & VM_OWNED) &&
            heap_vma->prot == (MM_PROT_READ | MM_PROT_WRITE)) {
            heap_vma->end = new_page;
        } else {
            heap_vma = mm_vma_add(mm, old_page, new_page,
                                  MM_PROT_READ | MM_PROT_WRITE,
                                  VM_OWNED | VM_USER);
            if (!heap_vma) {
                mm_unmap(mm, old_page, pages);
                return (uintptr_t)-E_NOMEM;
            }
        }
    } else if (new_page < old_page) {
        mm_unmap(mm, new_page, (old_page - new_page) / MM_PAGE_SIZE);
    }

    mm->brk = brk;
    return brk;
}










pid_t sys_getpid() {
    return current_process->pid;
}


pid_t sys_fork(register_t rsp) {
    
    pid_t pid = fork_process(current_thread, rsp);
    // id_kind_t e;
    // sleep_ms(1000);
    // sleep_ms(1000);
    // ((tcb_t*)id_lookup(6,&e))->state=TCB_STATE_RUNNABLE;
    if(pid < 1) return -E_NOMEM;
    // id_kind_t kind_out;
    // Sys_Warning("fork %d     %d\n",(int)pid, ((pcb_t*)id_lookup(pid+1, &kind_out))->state);
    return pid;
}

int sys_execve(
    const __user char* filename,
    const __user char* argv[],
    const __user char* envp[],
    register_t rsp
) {
    if (!filename || !rsp)
        return -E_INVAL;

    char kpath[PATH_MAX];
    if (strncpy_from_user(kpath, (const __user char*)filename, sizeof(kpath)) < 0)
        return -E_INVAL;

    char** kargv = _copy_user_strv(argv);
    char** kenvp = _copy_user_strv(envp);

    int ret = exec_elf_from_vfs(current_thread, kpath, kargv, kenvp, rsp);
    Sys_Warning("exec %d\n",(int)ret);
    _free_strv(kargv);
    _free_strv(kenvp);

    return ret;
}


void sys_exit(
    int code,
    register_t rsp
) {
    usproc_exit(current_process, code);
    yield_core(rsp);
}

pid_t sys_wait4(
    pid_t pid,
    __user int* wstatus,
    int options,
    __user struct rusage* rusage,
    register_t rsp
) {
    (void)rusage; // TODO

    pcb_t* parent = current_process;
    if (parent->pid == 0) return -E_CHILD;

    if (pid == 0 || pid < -1) {
        
        return -E_INVAL;
    }

    if (pid > 0) {
        id_kind_t kind;
        void* obj = id_lookup(pid, &kind);
        if (!obj || kind != ID_PROC || ((pcb_t*)obj)->parent != parent)
            return -E_CHILD;
    }

    while (true) {
        pcb_t* zombie = NULL;
        bool has_matching_child = false;

        spin_lock(&scheduler_lock);
        struct hlist_node* cn = parent->childs.first;
        while (cn) {
            pcb_t* c = container_of(cn, pcb_t, siblings_list_node);
            if (pid == -1 || c->pid == pid) {
                has_matching_child = true;
                if (c->state & PCB_STATE_ZOMBIE) { zombie = c; break; }
            }
            
            cn = cn->next;
        }
        spin_unlock(&scheduler_lock);

        if (zombie) {
            pid_t ret_pid   = zombie->pid;
            int exit_code = zombie->exit_code;
            if (wstatus)
                copy_to_user(wstatus, &exit_code, sizeof(exit_code));
            reap_us_proc_threads(zombie);


            return ret_pid;
        }

        if (!has_matching_child) return -E_CHILD;

        if (options & WNOHANG) return 0;
        
        _yield();
    }

}


int sys_uname(
    __user struct utsname* ptr
) {
    RET_IF(!ptr, -E_INVAL);
    const static struct utsname machine_kernel_utsname = {
        .sysname = KERNEL_NAME,
        .machine = MACHINE_ARCH,
        .release = KERNEL_RELEASE,
        .version = KERNEL_VERSION,
        .nodename = "pc-unimpl"
    };

    copy_to_user(ptr, &machine_kernel_utsname, sizeof(machine_kernel_utsname));
    return 0;
}




char* sys_getcwd(
    __user char* buf,
    unsigned long size
) {
    if (!buf || size == 0)
        return (char*)-E_INVAL;

    if (!current_process->cwd_i)
        return (char*)-E_INVAL;

    char* path = kpath_reverse(current_process->cwd_i->i_dentry);
    if (!path)
        return (char*)-E_NOMEM;

    size_t len = strlen(path) + 1;

    if (len > size) {
        kfree(path);
        return (char*)-E_RANGE;
    }

    if (copy_to_user(buf, path, len) != 0) {
        kfree(path);
        return (char*)-E_FAULT;
    }

    kfree(path);
    return (char*)buf;
}


int sys_mkdir(
    const __user char* path,
    int mode
) {
#if (SYSCALL_DEBUG == 2)
    Sys_Debug("mkdir called: path=%p, mode=%o\n", (void*)path, (unsigned)mode);
#endif

    if (!path)
        return -E_INVAL;

    char kpath[PATH_MAX];
    strncpy_from_user(kpath, (const __user char*)path, sizeof(kpath));
    

    struct inode* start = path_resolve_start(kpath);
    if (!start)
        return -E_INVAL;

    return kpath_mkdir(start, kpath, (umode_t)mode);
}


int sys_create(
    const __user char* path,
    int mode
) {
#if (SYSCALL_DEBUG == 2)
    Sys_Debug("create called: path=%p, mode=%o\n", (void*)path, (unsigned)mode);
#endif

    if (!path)
        return -E_INVAL;

    char kpath[PATH_MAX];
    strncpy_from_user(kpath, (const __user char*)path, sizeof(kpath));
    

    struct inode* start = path_resolve_start(kpath);
    if (!start)
        return -E_INVAL;

    return kpath_create(start, kpath, (umode_t)mode, false);
}

int sys_rmdir(
    const __user char* path
) {
#if (SYSCALL_DEBUG ==2)
    Sys_Debug("rmdir called: path=%p\n", (void*)path);
#endif

    if (!path)
        return -E_INVAL;

    char kpath[PATH_MAX];
    copy_from_user(kpath, (const __user void*)path, sizeof(kpath));
    
    struct inode* start = path_resolve_start(kpath);
    if (!start)
        return -E_INVAL;

    char* parent_path;
    char* name;
    int err = split_path(kpath, &parent_path, &name);
    if (err)
        return err;

    int ret = kpath_rmdir(start, parent_path, name);

    kfree(parent_path);
    kfree(name);
    return ret;
}

int sys_unlink(
    const __user char* path
) {
#if (SYSCALL_DEBUG ==2)
    Sys_Debug("unlink called: path=%p\n", (void*)path);
#endif

    if (!path)
        return -E_INVAL;

    char kpath[PATH_MAX];
    copy_from_user(kpath, (const __user void*)path, sizeof(kpath));
    

    struct inode* start = path_resolve_start(kpath);
    if (!start)
        return -E_INVAL;

    char* parent_path;
    char* name;
    int err = split_path(kpath, &parent_path, &name);
    if (err)
        return err;

    int ret = path_unlink(start, parent_path, name);

    kfree(parent_path);
    kfree(name);
    return ret;
}


int sys_getuid() {
    return current_process->uid;
}

int sys_getgid() {
    return current_process->gid;
}

int sys_setuid(uid_t uid){
    if (current_process->uid != 0 && current_process->uid != uid)
        return -E_PERM;
    current_process->uid = uid;
    return 0;
}

int sys_setgid(gid_t gid) {
    if (current_process->uid != 0 && !groups_list_has(gid, current_process)){
        return -E_PERM;
    }
    current_process->gid = gid;
    return 0;
}

int sys_getgroups(
    size_t size,
    __user gid_t* list
) {
    int grp_size = sizeof(gid_t) * current_process->ngroups;
    int copy_size = (size < grp_size) ? size : grp_size;

    copy_to_user(list, current_process->groups, copy_size);

    return current_process->ngroups;
}

int sys_setgroups(
    size_t size,
    __user gid_t* list
) {
    if (current_process->uid != 0)
        return -E_PERM;

    void* buff = kmalloc(size);
    if (!buff)
        return -E_NOMEM;

    copy_from_user(buff, list, size);

    kfree(current_process->groups);
    
    current_process->groups = (kgid_t*)buff;
    current_process->ngroups = size / sizeof(kgid_t);
    return 0;
}



int sys_chdir(
    const __user char* path
) {
#if (SYSCALL_DEBUG == 2)
    Sys_Debug("chdir called: path=%p\n", (void*)path);
#endif

    if (!path)
        return -E_INVAL;

    char kpath[PATH_MAX];
    copy_from_user(kpath, (const __user void*)path, sizeof(kpath));

    struct inode* start = path_resolve_start(kpath);
    if (!start)
        return -E_INVAL;

    struct dentry* d = kpath_lookup(start, kpath);
    if (!d)
        return -E_NOENT;

    if (!S_ISDIR(d->inode->i_mode))
        return -E_NOTDIR;

        current_process->cwd_i = d->inode;

    return 0;
}


int sys_dup(
    int oldfd
) {
    if (!current_process->opened_file_table)
        return -E_INVAL;

    if (oldfd < 0 || oldfd >= DEFAULT_FILE_TABLE_ENTRIES)
        return -E_INVAL;

    file* table = (file*)current_process->opened_file_table;

    if (!table[oldfd].f_inode)
        return -E_INVAL;

    int newfd = -1;
    for (int i = 0; i < DEFAULT_FILE_TABLE_ENTRIES; i++) {
        if (!table[i].f_inode) { newfd = i; break; }
    }
    if (newfd < 0)
        return -E_MFILE;

    table[newfd] = table[oldfd];
    atomic_fetch_add(&table[oldfd].f_inode->i_count, 1);

    return newfd;
}


int sys_dup2(
    int oldfd,
    int newfd
) {
    if (!current_process->opened_file_table)
        return -E_INVAL;

    if (oldfd < 0 || oldfd >= DEFAULT_FILE_TABLE_ENTRIES ||
        newfd < 0 || newfd >= DEFAULT_FILE_TABLE_ENTRIES)
        return -E_INVAL;

    file* table = (file*)current_process->opened_file_table;

    if (!table[oldfd].f_inode)
        return -E_INVAL;

    if (oldfd == newfd)
        return newfd;

    
    if (table[newfd].f_inode) {
        if (table[newfd].f_ops && table[newfd].f_ops->release)
            table[newfd].f_ops->release(table[newfd].f_inode, &table[newfd]);
        atomic_fetch_sub(&table[newfd].f_inode->i_count, 1);
    }

    table[newfd] = table[oldfd];
    atomic_fetch_add(&table[oldfd].f_inode->i_count, 1);

    return newfd;
}

#define F_OK 0
#define X_OK 1
#define W_OK 2
#define R_OK 4

int sys_access(
    const __user char* path,
    int mode
) {
#if (SYSCALL_DEBUG == 2)
    Sys_Debug("access called: path=%p, mode=%o\n", (void*)path, (unsigned)mode);
#endif

    if (!path)
        return -E_INVAL;

    char kpath[PATH_MAX];
    copy_from_user(kpath, (const __user void*)path, sizeof(kpath));

    struct inode* start = path_resolve_start(kpath);
    if (!start)
        return -E_INVAL;

    struct dentry* d = kpath_lookup(start, kpath);
    if (!d)
        return -E_NOENT;

    struct inode* inode = d->inode;

    
    if (mode == F_OK)
        return 0;

    kuid_t uid = current_process->uid;
    kgid_t gid = current_process->gid;

    umode_t perm_bits;

    if (uid == 0) {
        
        perm_bits = S_IRUSR | S_IWUSR | S_IXUSR | S_IXGRP | S_IXOTH;
    } else if (uid == inode->i_uid) {
        perm_bits = (inode->i_mode & S_IRWXU) >> 6;
        perm_bits <<= 6; 
        perm_bits = (inode->i_mode & S_IRWXU);
    } else if (gid == inode->i_gid) {
        perm_bits = (inode->i_mode & S_IRWXG) << 3; 
    } else {
        perm_bits = (inode->i_mode & S_IRWXO) << 6; 
    }

    

    if ((mode & R_OK) && !(perm_bits & S_IRUSR))
        return -E_ACCES;

    if ((mode & W_OK) && !(perm_bits & S_IWUSR))
        return -E_ACCES;

    if ((mode & X_OK) && !(perm_bits & S_IXUSR))
        return -E_ACCES;

    return 0;
}

long sys_arch_prctl(
    int code,
    unsigned long* addr
) {
    switch (code) {
        case ARCH_PRCTL_SET_FS:{
            wrmsr(MSR_FS_BASE, (uint64_t)addr);
            return 0;
        }
    
    }
    return -E_INVAL;
}

long sys_gettid() {
    return current_thread->tid;
}






ssize_t sys_getdents64(
    unsigned int fd,
    __user void* dirp,
    size_t count
) {
#if (SYSCALL_DEBUG == 2)
    Sys_Debug("getdents64 called: fd=%u, dirp=%p, count=%zu\n", fd, dirp, count);
#endif

    if (!dirp || count == 0)
        return -E_INVAL;

    if (!current_process->opened_file_table)
        return -E_INVAL;

    if (fd >= DEFAULT_FILE_TABLE_ENTRIES)
        return -E_INVAL;

    file* fil = &((file*)current_process->opened_file_table)[fd];

    if (!fil->f_inode)
        return -E_INVAL;

    char* kbuf = kmalloc(count);
    if (!kbuf)
        return -E_NOMEM;

    ssize_t ret = vfs_getdents64(fil, kbuf, count);

    if (ret > 0 && copy_to_user(dirp, kbuf, ret) != 0) {
        kfree(kbuf);
        return -E_FAULT;
    }

    kfree(kbuf);
    return ret;
}


int sys_clock_gettime(
    const clockid_t which_clock,
    __user timespec* tim_sp
) {
    timespec ts;

    switch (which_clock) {
        case CLOCK_BOOTTIME:
        case CLOCK_MONOTONIC:
        case CLOCK_MONOTONIC_COARSE:
        case CLOCK_MONOTONIC_RAW: {
            uint64_t us = timer_get_us();

            ts.tv_sec  = us / 1000000ULL;
            ts.tv_nsec = (us % 1000000ULL) * 1000ULL;
            break;
        }

        case CLOCK_REALTIME:
        case CLOCK_REALTIME_COARSE: {
            uint64_t sec = get_unixtime();

            ts.tv_sec  = sec;
            ts.tv_nsec = 0;
            break;
        }

        default:
            return -E_INVAL;
    }

    copy_to_user(tim_sp, &ts, sizeof(ts));
    return 0;
}

int sys_openat(
    int dfd,
    const __user char* filename,
    int flags,
    int mode
) {
#if (SYSCALL_DEBUG ==2)
    Sys_Debug("openat called: dfd=%d, filename=%p, flags=%x, mode=%o\n",
        dfd, (void*)filename, (unsigned)flags, (unsigned)mode);
#endif

    if (!filename)
        return -E_INVAL;

    if (!current_process->opened_file_table)
        return -E_INVAL;

    char kpath[PATH_MAX];
    copy_from_user(kpath, (const __user void*)filename, sizeof(kpath));

    struct inode* start = resolve_at(dfd, kpath);
    if (!start)
        return -E_INVAL;

    file* table = (file*)current_process->opened_file_table;
    int fd = -1;

    for (int i = 3; i < DEFAULT_FILE_TABLE_ENTRIES; i++) {
        if (!table[i].f_inode) { fd = i; break; }
    }
    if (fd < 0)
        return -E_INVAL;

    struct dentry* d = kpath_lookup(start, kpath);

    if (!d) {
        if (!(flags & O_CREAT))
            return -E_INVAL;

        int ret = kpath_create(start, kpath, (umode_t)mode | S_IFREG, false);
        if (ret < 0)
            return ret;

        d = kpath_lookup(start, kpath);
        if (!d)
            return -E_INVAL;
    }

    table[fd].f_inode      = d->inode;
    table[fd].f_pos        = 0;
    table[fd].f_flags      = (uint32_t)flags;
    table[fd].f_ops        = d->inode->i_fop;
    table[fd].private_data = NULL;

    atomic_fetch_add(&d->inode->i_count, 1);

    if (table[fd].f_ops && table[fd].f_ops->open) {
        int ret = table[fd].f_ops->open(d->inode, &table[fd]);
        if (ret < 0) {
            atomic_fetch_sub(&d->inode->i_count, 1);
            table[fd].f_inode = NULL;
            table[fd].f_ops   = NULL;
            return ret;
        }
    }

    return fd;
}






int sys_mkdirat(
    int dfd,
    const __user char* path,
    int mode
) {
#if (SYSCALL_DEBUG ==2)
    Sys_Debug("mkdirat called: dfd=%d, path=%p, mode=%o\n", dfd, (void*)path, (unsigned)mode);
#endif

    if (!path)
        return -E_INVAL;

    char kpath[PATH_MAX];
    copy_from_user(kpath, (const __user void*)path, sizeof(kpath));

    struct inode* start = resolve_at(dfd, kpath);
    if (!start)
        return -E_INVAL;

    return kpath_mkdir(start, kpath, (umode_t)mode);
}

int sys_unlinkat(
    int dfd,
    const __user char* pathname,
    int flag
) {
#if (SYSCALL_DEBUG ==2)
    Sys_Debug("unlinkat called: dfd=%d, pathname=%p, flag=%x\n", dfd, (void*)pathname, (unsigned)flag);
#endif

    if (!pathname)
        return -E_INVAL;

    char kpath[PATH_MAX];
    copy_from_user(kpath, (const __user void*)pathname, sizeof(kpath));

    struct inode* start = resolve_at(dfd, kpath);
    if (!start)
        return -E_INVAL;

    char* parent_path;
    char* name;
    int err = split_path(kpath, &parent_path, &name);
    if (err) return err;

    int ret;
    if (flag & AT_REMOVEDIR) ret = kpath_rmdir(start, parent_path, name);
    else ret = path_unlink(start, parent_path, name);

    kfree(parent_path);
    kfree(name);
    return ret;

}