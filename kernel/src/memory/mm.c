#include "memory/mm.h"

#include "arch/arch_mm.h"
#include "debug/Logger.h"
#include "defines/container_of.h"
#include "defines/err_codes.h"
#include "memory/memory.h"
#include "memory/pmm.h"
#include "memops.h"
#include "vfs/vfs.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static struct mm kernel_mm_storage;
struct mm* kernel_mm;

void mm_init()
{
    memset(&kernel_mm_storage, 0, sizeof(kernel_mm_storage));
    INIT_LIST_HEAD(&kernel_mm_storage.vma_list);
    spinlock_init(&kernel_mm_storage.lock);
    kernel_mm_storage.page_dir = arch_pml4_kernel();
    kernel_mm_storage.mmap_base = MM_MMAP_BASE;
    kernel_mm_storage.users = 0xFFFFFFFF;
    kernel_mm = &kernel_mm_storage;
}

struct mm* mm_create()
{
    struct mm* mm = (struct mm*)kmalloc(sizeof(*mm));
    if (!mm)
        return NULL;

    memset(mm, 0, sizeof(*mm));
    INIT_LIST_HEAD(&mm->vma_list);
    spinlock_init(&mm->lock);
    mm->users = 1;
    mm->mmap_base = MM_MMAP_BASE;

    mm->page_dir = arch_pml4_create();
    if (!mm->page_dir) {
        kfree(mm);
        return NULL;
    }

    return mm;
}

void mm_get(struct mm* mm)
{
    if (!mm || mm == kernel_mm)
        return;

    __atomic_add_fetch(&mm->users, 1, __ATOMIC_RELAXED);
}

void mm_put(struct mm* mm)
{
    if (!mm || mm == kernel_mm)
        return;

    if (__atomic_sub_fetch(&mm->users, 1, __ATOMIC_ACQ_REL) != 0)
        return;

    if (arch_pml4_is_current(mm->page_dir)) {
        Sys_Error("mm_put: refusing to free current address space\n");
        return;
    }

    while (mm->vma_list.next != &mm->vma_list) {
        struct vma* vma = container_of(mm->vma_list.next, struct vma, node);
        list_del(&vma->node);
        kfree(vma);
    }

    
    arch_pml4_free(mm->page_dir);
    kfree(mm);
}

struct mm* mm_dup(struct mm* src)
{
    if (!src)
        return NULL;

    struct mm* dst = mm_create();
    if (!dst)
        return NULL;

    dst->brk_start = src->brk_start;
    dst->brk = src->brk;
    dst->mmap_base = src->mmap_base;

    struct list_head* node;
    list_for_each(node, &src->vma_list) {
        struct vma* src_vma = container_of(node, struct vma, node);
        size_t pages = (src_vma->end - src_vma->start) / MM_PAGE_SIZE;

        if (!pages || (src_vma->flags & VM_DONTFORK))
            continue;

        if (src_vma->flags & VM_OWNED) {
            physptr_t dst_phys = pmm_alloc_pages_zeroed(pages);
            if (!dst_phys)
                goto fail;

            for (size_t page = 0; page < pages; page++) {
                physptr_t src_phys = arch_virt_to_phys(src->page_dir,
                    src_vma->start + page * MM_PAGE_SIZE);
                if (!src_phys)
                    continue;

                arch_copy_pages(dst_phys + page * MM_PAGE_SIZE,
                                src_phys, 1);
            }

            if (mm_map_phys(dst, src_vma->start, dst_phys, pages,
                            src_vma->prot, src_vma->flags) < 0) {
                pmm_free_pages(dst_phys, pages);
                goto fail;
            }

            struct vma* dst_vma = mm_vma_add(dst, src_vma->start,
                src_vma->end, src_vma->prot, src_vma->flags);
            if (!dst_vma)
                goto fail;
        } else {
            for (size_t page = 0; page < pages; page++) {
                physptr_t src_phys = arch_virt_to_phys(src->page_dir,
                    src_vma->start + page * MM_PAGE_SIZE);
                if (!src_phys)
                    continue;

                if (arch_map_pages(dst->page_dir,
                                   src_vma->start + page * MM_PAGE_SIZE,
                                   src_phys, 1, src_vma->prot,
                                   src_vma->flags & ~VM_OWNED) < 0)
                    goto fail;
            }

            struct vma* dst_vma = mm_vma_add(dst, src_vma->start,
                src_vma->end, src_vma->prot, src_vma->flags & ~VM_OWNED);
            if (!dst_vma)
                goto fail;
        }
    }

    return dst;

fail:
    mm_put(dst);
    return NULL;
}

struct vma* mm_find_vma(struct mm* mm, uintptr_t va)
{
    if (!mm)
        return NULL;

    struct list_head* node;
    list_for_each(node, &mm->vma_list) {
        struct vma* vma = container_of(node, struct vma, node);
        if (va >= vma->start && va < vma->end)
            return vma;
    }
    return NULL;
}

struct vma* mm_vma_add(struct mm* mm, uintptr_t start, uintptr_t end,
                       uint32_t prot, uint32_t flags)
{
    if (!mm || start >= end)
        return NULL;

    start &= ~(MM_PAGE_SIZE - 1);
    end = (end + MM_PAGE_SIZE - 1) & ~(MM_PAGE_SIZE - 1);
    if (start >= end)
        return NULL;

    struct vma* new_vma = (struct vma*)kmalloc(sizeof(*new_vma));
    if (!new_vma)
        return NULL;
    memset(new_vma, 0, sizeof(*new_vma));
    new_vma->start = start;
    new_vma->end = end;
    new_vma->prot = prot;
    new_vma->flags = flags;

    spin_lock(&mm->lock);

    struct list_head* node;
    list_for_each(node, &mm->vma_list) {
        struct vma* vma = container_of(node, struct vma, node);

        if (start < vma->end && end > vma->start) {
            if (vma->prot == prot && vma->flags == flags) {
                
                if (start < vma->start)
                    vma->start = start;
                if (end > vma->end)
                    vma->end = end;

                spin_unlock(&mm->lock);
                kfree(new_vma);
                return vma;
            }

            
            spin_unlock(&mm->lock);
            kfree(new_vma);
            return NULL;
        }
    }

    list_add(&new_vma->node, &mm->vma_list);
    spin_unlock(&mm->lock);

    new_vma->mm = mm;

    return new_vma;
}

void mm_vma_remove(struct mm* mm, struct vma* vma)
{
    if (!mm || !vma)
        return;

    spin_lock(&mm->lock);
    list_del(&vma->node);
    spin_unlock(&mm->lock);

    kfree(vma);
}


static int mm_vma_carve_locked(struct mm* mm, uintptr_t start, uintptr_t end)
{
    struct list_head* node = mm->vma_list.next;

    while (node != &mm->vma_list) {
        struct vma* vma = container_of(node, struct vma, node);
        struct list_head* next = node->next;

        if (end <= vma->start || start >= vma->end) {
            node = next;
            continue;
        }

        if (start <= vma->start && end >= vma->end) {
            list_del(&vma->node);
            kfree(vma);
        } else if (start > vma->start && end < vma->end) {
            struct vma* right_vma = (struct vma*)kmalloc(sizeof(*right_vma));
            if (!right_vma)
                return -E_NOMEM;

            *right_vma = *vma;
            INIT_LIST_HEAD(&right_vma->node);
            right_vma->start = end;
            vma->end = start;
            list_add(&right_vma->node, &vma->node);
        } else if (start <= vma->start) {
            vma->start = end;
        } else {
            vma->end = start;
        }

        node = next;
    }

    return 0;
}

physptr_t mm_virt_to_phys(struct mm* mm, uintptr_t va)
{
    if (!mm || !mm->page_dir)
        return 0;

    return arch_virt_to_phys(mm->page_dir, va);
}

int mm_map_phys(struct mm* mm, uintptr_t va, physptr_t pa,
                size_t pages, uint32_t prot, uint32_t flags)
{
    if (!mm || !mm->page_dir || !pages)
        return -E_INVAL;
    if ((va & (MM_PAGE_SIZE - 1)) || (pa & (MM_PAGE_SIZE - 1)))
        return -E_INVAL;

    return arch_map_pages(mm->page_dir, va, pa, pages, prot, flags);
}

int mm_alloc_anon(
    struct mm* mm, uintptr_t va, size_t pages,
    uint32_t prot, uint32_t flags
) {
    if (!mm || !pages)
        return -E_INVAL;

    physptr_t phys = pmm_alloc_pages_zeroed(pages);
    if (!phys)
        return -E_NOMEM;

    if (mm_map_phys(mm, va, phys, pages, prot, flags) < 0) {
        pmm_free_pages(phys, pages);
        return -E_INVAL;
    }

    struct vma* vma = mm_vma_add(mm, va, va + pages * MM_PAGE_SIZE,
                                 prot, flags);
    if (!vma) {
        mm_unmap(mm, va, pages);
        return -E_NOMEM;
    }

    return 0;
}

int mm_unmap(struct mm* mm, uintptr_t va, size_t pages)
{
    if (!mm || !pages) return -E_INVAL;
    if (va & (MM_PAGE_SIZE - 1)) return -E_INVAL;

    uintptr_t start = va;
    uintptr_t end = va + pages * MM_PAGE_SIZE;

    struct list_head* pos;

    spin_lock(&mm->lock);

    list_for_each(pos, &mm->vma_list) {
        struct vma* vma = container_of(pos, struct vma, node);
        if (vma->end <= start) continue;
        if (vma->start >= end) break;

        if (vma->file && !(vma->flags & VM_ANON) &&
            vma->file->f_ops && vma->file->f_ops->munmap) {
            vma->file->f_ops->munmap(vma->file, vma);
        }
    }

    int ret = mm_vma_carve_locked(mm, start, end);
    spin_unlock(&mm->lock);

    if (ret < 0) return ret;

    arch_unmap_pages(mm->page_dir, start, pages);
    return 0;
}

int mm_protect(struct mm* mm, uintptr_t start, size_t len, uint32_t prot)
{
    if (!mm || !mm->page_dir)
        return -E_INVAL;
    if (len == 0)
        return 0;

    uintptr_t start_page = start & ~(MM_PAGE_SIZE - 1);
    uintptr_t end_page =
        (start + len + MM_PAGE_SIZE - 1) & ~(MM_PAGE_SIZE - 1);
    if (end_page <= start_page)
        return 0;

    uint32_t vm_flags = 0;
    bool found = false;

    spin_lock(&mm->lock);
    struct list_head* node;
    list_for_each(node, &mm->vma_list) {
        struct vma* vma = container_of(node, struct vma, node);
        if (end_page <= vma->start || start_page >= vma->end)
            continue;

        found = true;
        vm_flags |= vma->flags & VM_USER;
        if (start_page <= vma->start && end_page >= vma->end)
            vma->prot = prot;
    }
    spin_unlock(&mm->lock);

    if (!found)
        return -E_INVAL;

    arch_protect_pages(mm->page_dir, start_page,
                       (end_page - start_page) / MM_PAGE_SIZE,
                       prot, vm_flags);
    return 0;
}

uintptr_t mm_find_gap(struct mm* mm, uintptr_t start, uintptr_t limit,
                      size_t pages)
{
    if (!mm || !pages)
        return 0;

    uintptr_t size = pages * MM_PAGE_SIZE;
    start = (start + MM_PAGE_SIZE - 1) & ~(MM_PAGE_SIZE - 1);

    while (start + size <= limit && start + size >= start) {
        bool is_free = true;

        struct list_head* node;
        list_for_each(node, &mm->vma_list) {
            struct vma* vma = container_of(node, struct vma, node);

            if (start < vma->end && start + size > vma->start) {
                is_free = false;
                start = (vma->end + MM_PAGE_SIZE - 1) & ~(MM_PAGE_SIZE - 1);
                break;
            }
        }

        if (is_free)
            return start;
    }

    return 0;
}

int vma_map_phys(struct vma* vma, size_t off, physptr_t pa, size_t len)
{
    if (!vma || !vma->mm || !len)
        return -E_INVAL;
    if ((off | pa) & (MM_PAGE_SIZE - 1))
        return -E_INVAL;

    size_t size = vma->end - vma->start;
    if (off >= size || len > size - off)
        return -E_INVAL;

    size_t pages = (len + MM_PAGE_SIZE - 1) / MM_PAGE_SIZE;
    
    return mm_map_phys(
        vma->mm, vma->start + off, pa, pages,
        vma->prot, vma->flags
    );
}