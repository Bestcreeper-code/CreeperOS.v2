#include "elf.h"
#include "asm/asm.h"
#include "config.h"
#include "debug/Logger.h"
#include "defines/container_of.h"
#include "defines/err_codes.h"
#include "memory/mm.h"
#include "scheduler/scheduler.h"
#include "vfs/vfs.h"
#include "vfs/fs.h"
#include "memory/pmm.h"
#include "memops.h"

#include <stddef.h>
#include <stdint.h>


int elf64_validate(elf64_ehdr* eh)
{
    if (eh->e_ident[EI_MAG0] != ELFMAG0 ||
        eh->e_ident[EI_MAG1] != ELFMAG1 ||
        eh->e_ident[EI_MAG2] != ELFMAG2 ||
        eh->e_ident[EI_MAG3] != ELFMAG3)
        return -E_NOEXEC;

    if (eh->e_ident[EI_CLASS] != ELFCLASS64)
        return -E_NOEXEC;

    if (eh->e_ident[EI_DATA] != ELFDATA2LSB)
        return -E_NOEXEC;

    if (eh->e_machine != EM_X86_64)
        return -E_NOEXEC;

    if (eh->e_type != ET_EXEC)
        return -E_NOEXEC;

    if (eh->e_phnum == 0 || eh->e_phoff == 0)
        return -E_NOEXEC;

    return 0;
}




pid_t load_elf_from_vfs(const char* vfs_path, char** argv, char** envp)
{
    struct mm* mm = mm_create();
    if (!mm)
        return -E_NOMEM;

    uint64_t entry;
    int ret = elf_load_into_mm(mm, vfs_path, &entry);
    if (ret < 0) {
        mm_put(mm);
        return ret;
    }

    pcb_t* proc = new_usproc(current_process, (void*)entry,
                             (char*)vfs_path, mm, argv, envp);
    if (!proc)
        return -E_NOMEM;  // new_usproc() already released mm

    dentry* dent = kpath_lookup(root_dentry->inode, vfs_path);
    if (!dent)
        return -E_NOENT;
    proc->cwd_i = dent->parent->inode;

    dentry* tty_dentry = kpath_lookup(root_dentry->inode, "/dev/tty");
    if (!tty_dentry || !tty_dentry->inode)
        return -E_NOENT;
    if (!tty_dentry->inode->i_fop || !tty_dentry->inode->i_fop->open)
        return -E_NOSYS;
    if (!proc->opened_file_table)
        return -E_INVAL;

    file* fds = (file*)PHYS_2_HHDM(proc->opened_file_table_phys);
    for (int fd = 0; fd < 3; fd++) {
        ret = tty_dentry->inode->i_fop->open(tty_dentry->inode, &fds[fd]);
        if (ret < 0)
            return ret;
        fds[fd].f_flags = O_RDWR;
    }

    tcb_t* main_thread =
        container_of(proc->threads.first, tcb_t, proc_list_node);
    main_thread->state = TCB_STATE_RUNNABLE;
    return proc->pid;
}



int elf_load_into_mm(struct mm* mm, const char* vfs_path, uint64_t* entry_out)
{
    if (!mm || !vfs_path || !entry_out)
        return -E_INVAL;

    dentry* dent = kpath_lookup(root_dentry->inode, vfs_path);
    RET_IF(!dent, -E_NOENT);

    size_t image_size = dent->inode->i_size;
    size_t image_pages = (image_size + PAGE_SIZE_4K - 1) / PAGE_SIZE_4K;
    if (image_pages == 0)
        image_pages = 1;

    physptr_t image_phys = pmm_alloc_pages_zeroed(image_pages);
    RET_IF(!image_phys, -E_NOMEM);

    file file = {0};
    int ret = dent->inode->i_fop->open(dent->inode, &file);
    if (ret < 0) {
        pmm_free_pages(image_phys, image_pages);
        return ret;
    }

    loff_t file_off = 0;
    ssize_t read_bytes =
        file.f_ops->read(&file, PHYS_2_HHDM(image_phys), image_size,
                         &file_off);
    if (read_bytes != (ssize_t)image_size) {
        pmm_free_pages(image_phys, image_pages);
        return -E_IO;
    }

    uint8_t* image = (uint8_t*)PHYS_2_HHDM(image_phys);
    elf64_ehdr* ehdr = (elf64_ehdr*)image;

    ret = elf64_validate(ehdr);
    if (ret < 0) {
        pmm_free_pages(image_phys, image_pages);
        return ret;
    }

    elf64_phdr* phdrs = (elf64_phdr*)(image + ehdr->e_phoff);

    for (uint16_t i = 0; i < ehdr->e_phnum; i++) {
        elf64_phdr* phdr = &phdrs[i];

        if (phdr->p_type != PT_LOAD)
            continue;

        uintptr_t page_vaddr = phdr->p_vaddr & ~(PAGE_SIZE_4K - 1);
        uintptr_t page_off = phdr->p_vaddr & (PAGE_SIZE_4K - 1);
        size_t segment_span = page_off + phdr->p_memsz;
        size_t segment_pages =
            (segment_span + PAGE_SIZE_4K - 1) / PAGE_SIZE_4K;
        if (segment_pages == 0)
            segment_pages = 1;

        physptr_t segment_phys = pmm_alloc_pages_zeroed(segment_pages);
        if (!segment_phys) {
            pmm_free_pages(image_phys, image_pages);
            return -E_NOMEM;
        }

        if (phdr->p_filesz > 0) {
            memcpy((uint8_t*)PHYS_2_HHDM(segment_phys) + page_off,
                   image + phdr->p_offset, phdr->p_filesz);
        }

        uint32_t prot = 0;
        if (phdr->p_flags & PF_R)
            prot |= MM_PROT_READ;
        if (phdr->p_flags & PF_W)
            prot |= MM_PROT_WRITE;
        if (phdr->p_flags & PF_X)
            prot |= MM_PROT_EXEC;

        if (mm_map_phys(mm, page_vaddr, segment_phys, segment_pages,
                        prot, VM_OWNED | VM_USER) < 0) {
            pmm_free_pages(segment_phys, segment_pages);
            pmm_free_pages(image_phys, image_pages);
            return -E_INVAL;
        }

        struct vma* vma = mm_vma_add(mm, page_vaddr,
            page_vaddr + segment_pages * PAGE_SIZE_4K,
            prot, VM_OWNED | VM_USER);
        if (!vma) {
            mm_unmap(mm, page_vaddr, segment_pages);
            pmm_free_pages(image_phys, image_pages);
            return -E_NOMEM;
        }
    }

    uint64_t entry = ehdr->e_entry;

    pmm_free_pages(image_phys, image_pages);
    *entry_out = entry;
    return 0;
}