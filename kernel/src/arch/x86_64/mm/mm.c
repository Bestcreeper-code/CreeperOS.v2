#include  "arch/mm.h"
#include "debug/Logger.h"
#include "debug/panic.h"
#include "asm/asm.h"
#include "defines/container_of.h"
#include "defines/err_codes.h"
#include "memory/freelist.h"
#include "memory/mm.h"
#include "memory/pmm.h"
#include "mm/mm_arch.h"
#include "printf/printf.h"
#include "requests.h"
#include "arch/locks.h"
#include "scheduler/scheduler.h"
#include "memops.h"

#include <stdint.h>
#include <stddef.h>

#include <cpuid.h>
#include <limine.h>



#define PML4_INDEX(a) (((a) >> 39) & 0x1FF)
#define PDPT_INDEX(a) (((a) >> 30) & 0x1FF)
#define PD_INDEX(a)   (((a) >> 21) & 0x1FF)
#define PT_INDEX(a)   (((a) >> 12) & 0x1FF)


extern char _kernel_start[];
extern char _kernel_end[];


volatile uintptr_t hhdm_offset = 0;
uintptr_t kernel_pagedir_phys = 0;


static lock_t vmm_lock;

static inline unsigned long vmm_lock_acquire() {
    spin_lock(&vmm_lock);
}

static inline void vmm_lock_release() {
    spin_unlock(&vmm_lock);
}




static inline uint64_t* phys_to_boot_virt(uintptr_t phys) {
    return (uint64_t* )(phys + hhdm_request.response->offset);
}

static inline int cpu_has_1gb_pages() {
    uint32_t eax, ebx, ecx, edx;
    __cpuid(0x80000001, eax, ebx, ecx, edx);
    return (edx >> 26) & 1;
}
















static uint64_t* table_get_or_create(uint64_t* table, size_t idx, uint64_t flags) {
    uint64_t perm_bits = flags & (PTE_WRITABLE | PTE_USER | PTE_LOCAL_OWNED);

    if (!(table[idx] & PTE_PRESENT)) {
        uintptr_t phys = pmm_alloc_zeroed();
        table[idx] = (phys & PTE_ADDR_MASK) | PTE_PRESENT | perm_bits;
    } else if ((table[idx] & perm_bits) != perm_bits) {
        table[idx] |= perm_bits;
    }

    uintptr_t offset = hhdm_offset ? hhdm_offset : hhdm_request.response->offset;
    return (uint64_t* )((table[idx] & PTE_ADDR_MASK) + offset);
}

static void map_4k_nolock(uint64_t* pml4, uintptr_t va, uintptr_t pa, uint64_t flags) {
    uint64_t* pdpt = table_get_or_create(pml4, PML4_INDEX(va), flags);
    uint64_t* pd   = table_get_or_create(pdpt, PDPT_INDEX(va), flags);
    uint64_t* pt   = table_get_or_create(pd,   PD_INDEX(va),   flags);
    pt[PT_INDEX(va)] = (pa & PTE_ADDR_MASK) | flags | PTE_PRESENT;
    invlpg(va);
}

void map_4k(uint64_t* pml4, uintptr_t va, uintptr_t pa, uint64_t flags) {
    unsigned long irq_flags = vmm_lock_acquire();
    map_4k_nolock(pml4, va, pa, flags);
    vmm_lock_release(irq_flags);
}

void map_4k_pages(uint64_t* pml4, uintptr_t va, uintptr_t pa,
                  size_t count, uint64_t flags) {
    unsigned long irq_flags = vmm_lock_acquire();

    for (size_t i = 0; i < count; i++)
        map_4k_nolock(pml4, va + i * PAGE_SIZE_4K,
                      pa + i * PAGE_SIZE_4K, flags);

    vmm_lock_release(irq_flags);
}




static void map_2m_nolock(uint64_t* pml4, uintptr_t va, uintptr_t pa, uint64_t flags) {
    uint64_t* pdpt = table_get_or_create(pml4, PML4_INDEX(va), flags);
    uint64_t* pd   = table_get_or_create(pdpt, PDPT_INDEX(va), flags);
    pd[PD_INDEX(va)] = (pa & PTE_ADDR_MASK) | flags | PTE_HUGE | PTE_PRESENT;
    invlpg(va);
}

void map_2m(uint64_t* pml4, uintptr_t va, uintptr_t pa, uint64_t flags) {
    unsigned long irq_flags = vmm_lock_acquire();
    map_2m_nolock(pml4, va, pa, flags);
    vmm_lock_release(irq_flags);
}

void map_2m_pages(uint64_t* pml4, uintptr_t va, uintptr_t pa,
                  size_t count, uint64_t flags) {
    unsigned long irq_flags = vmm_lock_acquire();

    for (size_t i = 0; i < count; i++)
        map_2m_nolock(pml4, va + i * PAGE_SIZE_2M,
                      pa + i * PAGE_SIZE_2M, flags);

    vmm_lock_release(irq_flags);
}





static void map_1g_nolock(uint64_t* pml4, uintptr_t va, uintptr_t pa, uint64_t flags) {
    uint64_t* pdpt = table_get_or_create(pml4, PML4_INDEX(va), flags);
    pdpt[PDPT_INDEX(va)] = (pa & PTE_ADDR_MASK) | flags | PTE_HUGE | PTE_PRESENT;
    invlpg(va);
}

void map_1g(uint64_t* pml4, uintptr_t va, uintptr_t pa, uint64_t flags) {
    unsigned long irq_flags = vmm_lock_acquire();
    map_1g_nolock(pml4, va, pa, flags);
    vmm_lock_release(irq_flags);
}

void map_1g_pages(uint64_t* pml4, uintptr_t va, uintptr_t pa,
                  size_t count, uint64_t flags) {
    unsigned long irq_flags = vmm_lock_acquire();

    for (size_t i = 0; i < count; i++)
        map_1g_nolock(pml4, va + i * PAGE_SIZE_1G,
                      pa + i * PAGE_SIZE_1G, flags);

    vmm_lock_release(irq_flags);
}









static bool table_empty(uint64_t* table)
{
    for (size_t i = 0; i < 512; i++) {
        if (table[i] & PTE_PRESENT)
            return false;
    }

    return true;
}


static void unmap_4k_nolock(uint64_t* pml4, uintptr_t va, bool free_phys)
{
    uint64_t* pml4e = &pml4[PML4_INDEX(va)];

    if (!(*pml4e & PTE_PRESENT))
        return;

    uint64_t* pdpt = PHYS_2_HHDM(*pml4e & PTE_ADDR_MASK);
    uint64_t* pdpte = &pdpt[PDPT_INDEX(va)];

    if (!(*pdpte & PTE_PRESENT))
        return;

    uint64_t* pd = PHYS_2_HHDM(*pdpte & PTE_ADDR_MASK);
    uint64_t* pde = &pd[PD_INDEX(va)];

    if (!(*pde & PTE_PRESENT))
        return;

    
    if (*pde & PTE_HUGE)
        return;

    uint64_t* pt = PHYS_2_HHDM(*pde & PTE_ADDR_MASK);
    uint64_t* pte = &pt[PT_INDEX(va)];

    if (!(*pte & PTE_PRESENT))
        return;


    uintptr_t pa = *pte & PTE_ADDR_MASK;
    bool owned = *pte & PTE_LOCAL_OWNED;


    
    *pte = 0;

    asm volatile("invlpg (%0)" :: "r"(va) : "memory");


    if (free_phys && owned)
        pmm_free((physptr_t)pa);
}

void unmap_4k(uint64_t* pml4, uintptr_t va)
{
    unsigned long irq_flags = vmm_lock_acquire();
    unmap_4k_nolock(pml4, va, true);
    vmm_lock_release(irq_flags);
}

void unmap_4k_pages(uint64_t* pml4, uintptr_t va, size_t count)
{
    unsigned long irq_flags = vmm_lock_acquire();

    for (size_t i = 0; i < count; i++)
        unmap_4k_nolock(pml4, va + i * PAGE_SIZE_4K, true);

    vmm_lock_release(irq_flags);
}









static void hhdm_check_coverage() {
    struct limine_memmap_response* mm = memmap_request.response;
    uintptr_t top = 0;

    for (uint64_t i = 0; i < mm->entry_count; i++) {
        struct limine_memmap_entry* e = mm->entries[i];
        uintptr_t end = (uintptr_t)(e->base + e->length);
        Sys_Debug("limine_memmap_entries[%d]" "\t" "base:%lx" "\t" "length:%lx" "\t" "type:%ld\n",i,e->base,e->length,e->type);
        if (end > top) top = end;
    }

    if (top > (uintptr_t)HHDM_SIZE_GB * PAGE_SIZE_1G) {
        char buffer[128];
        sprintf(buffer,"HHDM_SIZE_GB(%lx) too small for installed RAM(%lx)\n",HHDM_SIZE_GB*PAGE_SIZE_1G, top);
        panic(buffer);
    }
}

static void hhdm_map_physical_memory(uint64_t* pml4) {
    uint64_t flags = PTE_PRESENT | PTE_WRITABLE | PTE_NX;
    int huge1g = cpu_has_1gb_pages();

    for (size_t gb = 0; gb < HHDM_SIZE_GB; gb++) {
        uintptr_t pa = (uintptr_t)gb * PAGE_SIZE_1G;
        uintptr_t va = HHDM_VBASE + pa;

        if (huge1g) {
            map_1g(pml4, va, pa, flags);
            continue;
        }

        for (uintptr_t off = 0; off < PAGE_SIZE_1G; off += PAGE_SIZE_2M)
            map_2m(pml4, va + off, pa + off, flags);
    }
}

static void hhdm_map_kernel(uint64_t* pml4) {
    uintptr_t kphys = (uintptr_t)kaddr_request.response->physical_base;
    uintptr_t kvirt = (uintptr_t)kaddr_request.response->virtual_base;
    uintptr_t ksize = (uintptr_t)_kernel_end - (uintptr_t)_kernel_start;
    ksize = (ksize + PAGE_SIZE_4K - 1) & ~(PAGE_SIZE_4K - 1);

    for (uintptr_t off = 0; off < ksize; off += PAGE_SIZE_4K)
        map_4k(pml4, kvirt + off, kphys + off, PTE_PRESENT | PTE_WRITABLE);
}

void hhdm_init() {
    hhdm_check_coverage();

    uintptr_t pml4_phys = pmm_alloc_zeroed();
    uint64_t* pml4 = phys_to_boot_virt(pml4_phys);

    hhdm_map_physical_memory(pml4);
    hhdm_map_kernel(pml4);

    hhdm_offset = HHDM_VBASE;
    kernel_pagedir_phys = pml4_phys;
    cr3_set(pml4_phys);
}

uintptr_t vmm_virt_to_phys(uintptr_t vaddr)
{
    unsigned long irq_flags = vmm_lock_acquire();

    uintptr_t cr3 = pagedir_ptr_get();
    uint64_t* pml4 = (uint64_t*)(cr3 + hhdm_offset);

    uint64_t pml4_e = pml4[PML4_INDEX(vaddr)];
    if (!(pml4_e & PTE_PRESENT))
        goto not_present;

    uint64_t* pdpt =
        (uint64_t*)((pml4_e & PTE_ADDR_MASK) + hhdm_offset);

    uint64_t pdpt_e = pdpt[PDPT_INDEX(vaddr)];
    if (!(pdpt_e & PTE_PRESENT))
        goto not_present;

    if (pdpt_e & PTE_HUGE) {
        uintptr_t result =
            (pdpt_e & PTE_ADDR_MASK) |
            (vaddr & (PAGE_SIZE_1G - 1));

        vmm_lock_release(irq_flags);
        return result;
    }

    uint64_t* pd =
        (uint64_t*)((pdpt_e & PTE_ADDR_MASK) + hhdm_offset);

    uint64_t pd_e = pd[PD_INDEX(vaddr)];
    if (!(pd_e & PTE_PRESENT))
        goto not_present;

    if (pd_e & PTE_HUGE) {
        uintptr_t result =
            (pd_e & PTE_ADDR_MASK) |
            (vaddr & (PAGE_SIZE_2M - 1));

        vmm_lock_release(irq_flags);
        return result;
    }

    uint64_t* pt =
        (uint64_t*)((pd_e & PTE_ADDR_MASK) + hhdm_offset);

    uint64_t pte = pt[PT_INDEX(vaddr)];
    if (!(pte & PTE_PRESENT))
        goto not_present;

    uintptr_t result =
        (pte & PTE_ADDR_MASK) |
        (vaddr & (PAGE_SIZE_4K - 1));

    vmm_lock_release(irq_flags);
    return result;

not_present:
    vmm_lock_release(irq_flags);
    return UINTPTR_MAX;
}

uintptr_t page_dir_virt_to_phys(uint64_t* pml4, uintptr_t vaddr)
{
    Sys_log("walk vaddr=%lx pml4=%lx\n", vaddr, (uint64_t)pml4);

    uint64_t pml4_e = pml4[PML4_INDEX(vaddr)];
    Sys_log("pml4[%lx]=%lx\n", PML4_INDEX(vaddr), pml4_e);

    if (!(pml4_e & PTE_PRESENT))
        return UINTPTR_MAX;

    uint64_t* pdpt = (uint64_t*)PHYS_2_HHDM(pml4_e & PTE_ADDR_MASK);

    uint64_t pdpt_e = pdpt[PDPT_INDEX(vaddr)];
    Sys_log("pdpt[%lx]=%lx\n", PDPT_INDEX(vaddr), pdpt_e);

    if (!(pdpt_e & PTE_PRESENT))
        return UINTPTR_MAX;

    if (pdpt_e & PTE_HUGE)
        return (pdpt_e & PTE_ADDR_MASK) |
               (vaddr & (PAGE_SIZE_1G - 1));

    uint64_t* pd = (uint64_t*)PHYS_2_HHDM(pdpt_e & PTE_ADDR_MASK);

    uint64_t pd_e = pd[PD_INDEX(vaddr)];
    Sys_log("pd[%lx]=%lx\n", PD_INDEX(vaddr), pd_e);

    if (!(pd_e & PTE_PRESENT))
        return UINTPTR_MAX;

    if (pd_e & PTE_HUGE)
        return (pd_e & PTE_ADDR_MASK) |
               (vaddr & (PAGE_SIZE_2M - 1));

    uint64_t* pt = (uint64_t*)PHYS_2_HHDM(pd_e & PTE_ADDR_MASK);

    uint64_t pt_e = pt[PT_INDEX(vaddr)];
    Sys_log("pt[%lx]=%lx\n", PT_INDEX(vaddr), pt_e);

    if (!(pt_e & PTE_PRESENT))
        return UINTPTR_MAX;

    return (pt_e & PTE_ADDR_MASK) |
           (vaddr & (PAGE_SIZE_4K - 1));
}

static uint64_t* get_current_pml4() {
    uintptr_t cr3 = pagedir_ptr_get();
    return (uint64_t* )(cr3 + hhdm_offset);
}

void vmm_map_page(uintptr_t va, uintptr_t pa, uint64_t flags) {
    map_4k(get_current_pml4(), va, pa, flags);
    invlpg(va);
}

static int table_is_empty(uint64_t* table) {
    for (int i = 0; i < 512; i++)
        if (table[i]) return 0;
    return 1;
}

void vmm_unmap_page(uintptr_t va)
{
    unsigned long irq_flags = vmm_lock_acquire();

    uint64_t* pml4 = get_current_pml4();

    uint64_t pml4_e = pml4[PML4_INDEX(va)];
    if (!(pml4_e & PTE_PRESENT))
        goto out;

    uint64_t* pdpt =
        (uint64_t*)((pml4_e & PTE_ADDR_MASK) + hhdm_offset);

    uint64_t pdpt_e = pdpt[PDPT_INDEX(va)];
    if (!(pdpt_e & PTE_PRESENT) || (pdpt_e & PTE_HUGE))
        goto out;

    uint64_t* pd =
        (uint64_t*)((pdpt_e & PTE_ADDR_MASK) + hhdm_offset);

    uint64_t pd_e = pd[PD_INDEX(va)];
    if (!(pd_e & PTE_PRESENT) || (pd_e & PTE_HUGE))
        goto out;

    uint64_t* pt =
        (uint64_t*)((pd_e & PTE_ADDR_MASK) + hhdm_offset);

    pt[PT_INDEX(va)] = 0;
    invlpg(va);

    if (table_is_empty(pt)) {
        uintptr_t pt_phys = pd_e & PTE_ADDR_MASK;
        pd[PD_INDEX(va)] = 0;
        pmm_free(pt_phys);

        if (table_is_empty(pd)) {
            uintptr_t pd_phys = pdpt_e & PTE_ADDR_MASK;
            pdpt[PDPT_INDEX(va)] = 0;
            pmm_free(pd_phys);

            if (table_is_empty(pdpt)) {
                uintptr_t pdpt_phys = pml4_e & PTE_ADDR_MASK;
                pml4[PML4_INDEX(va)] = 0;
                pmm_free(pdpt_phys);
            }
        }
    }

out:
    vmm_lock_release(irq_flags);
}














































// KVMA




static struct freelist_range kvma_pool[512];
static struct freelist_space kvma_space;




void vmm_kvma_init() {
    Sys_Debug("Initializing kernel vmm\n");
    freelist_init(&kvma_space, (uintptr_t)kvma_pool, sizeof(kvma_pool));
    freelist_add_range(&kvma_space, KERNEL_VMA_BASE, KERNEL_VMA_SIZE);
}




uintptr_t kvma_alloc(size_t count) {
    uintptr_t va = freelist_alloc(&kvma_space, count * PMM_PAGE_SIZE);
    if (va == FREELIST_ALLOC_FAIL)
        panic("vmm: kernel VA space exhausted");
    return va;
}

void kvma_free(uintptr_t base, size_t count) {
    freelist_add_range(&kvma_space, base, count * PMM_PAGE_SIZE);
}









static bool uvma_is_range_free(
    uint64_t* pml4,
    uintptr_t va,
    size_t count
) {
    for (size_t i = 0; i < count; i++) {
        uintptr_t cur = va + i * PAGE_SIZE_4K;

        uint64_t pml4e = pml4[PML4_INDEX(cur)];
        if (!(pml4e & PTE_PRESENT))
            continue;

        uint64_t* pdpt = PHYS_2_HHDM(pml4e & PTE_ADDR_MASK);

        uint64_t pdpte = pdpt[PDPT_INDEX(cur)];
        if (!(pdpte & PTE_PRESENT))
            continue;

        //1G present mapping here
        if (pdpte & PTE_HUGE)
            return false;

        uint64_t* pd = PHYS_2_HHDM(pdpte & PTE_ADDR_MASK);

        uint64_t pde = pd[PD_INDEX(cur)];
        if (!(pde & PTE_PRESENT))
            continue;
        
        //2M present mapping here
        if (pde & PTE_HUGE)
            return false;

        uint64_t* pt = PHYS_2_HHDM(pde & PTE_ADDR_MASK);
        //4K present mapping here
        if (pt[PT_INDEX(cur)] & PTE_PRESENT)
            return false;
    }

    return true;
}


uintptr_t uvma_map_pages(
    uint64_t* pml4,
    physptr_t pa,
    size_t count,
    uint64_t flags,
    uintptr_t search_start_vaddr
) {
    if (!pml4 || !count)
        return 0;

    if ((pa & (PAGE_SIZE_4K - 1)) ||
        (search_start_vaddr & (PAGE_SIZE_4K - 1)))
        return 0;

    
    flags |= PTE_PRESENT;

    unsigned long irq_flags = vmm_lock_acquire();

    uintptr_t va = search_start_vaddr;

    for (;;) {
        if (uvma_is_range_free(pml4, va, count))
            break;

        va += PAGE_SIZE_4K;


        if (va < search_start_vaddr) {
            vmm_lock_release(irq_flags);
            return 0;
        }
    }

    
    for (size_t i = 0; i < count; i++) {
        map_4k_nolock(
            pml4,
            va + i * PAGE_SIZE_4K,
            pa + i * PAGE_SIZE_4K,
            flags
        );
    }

    vmm_lock_release(irq_flags);

    return va;
}
















static void vmm_free_user_tables(uint64_t* table, int level) {
    size_t n = (level == 4) ? 256 : 512;
    
    for (size_t i = 0; i < n; i++) {
        uint64_t e = table[i];
        if (!(e & PTE_PRESENT)) continue;
        uintptr_t phys = e & PTE_ADDR_MASK;

        bool leaf = (level == 1) || (level < 4 && (e & PTE_HUGE));
        if (leaf) {
            if (e & PTE_LOCAL_OWNED) pmm_free(phys);
        } else {
            vmm_free_user_tables((uint64_t*)PHYS_2_HHDM(phys), level - 1);
            pmm_free(phys);
        }
        table[i] = 0;
    }
}


void vmm_pagetable_free_owned(physptr_t pml4_phys) {
    if (!pml4_phys || pml4_phys == kernel_pagedir_phys) return;
    if (pagedir_ptr_get() == pml4_phys) {
        Sys_Error("free_owned: pml4 %p is current cr3\n", (void*)pml4_phys);
        return;
    }

    unsigned long irq_flags = vmm_lock_acquire();
    vmm_free_user_tables((uint64_t*)PHYS_2_HHDM(pml4_phys), 4);
    vmm_lock_release(irq_flags);

    pmm_free(pml4_phys);
}

static inline uint64_t* arch_pml4_virt(physptr_t pml4_phys)
{
    return (uint64_t*)PHYS_2_HHDM(pml4_phys);
}

static uint64_t arch_prot_to_pte(uint32_t prot, uint32_t vm_flags)
{
    uint64_t pte_flags = PTE_PRESENT;

    if ((vm_flags & VM_USER) && prot != MM_PROT_NONE)
        pte_flags |= PTE_USER;
    if (prot & MM_PROT_WRITE)
        pte_flags |= PTE_WRITABLE;
    if (!(prot & MM_PROT_EXEC))
        pte_flags |= PTE_NX;
    if (vm_flags & VM_OWNED)
        pte_flags |= PTE_LOCAL_OWNED;

    return pte_flags;
}

static uint64_t* arch_pte_get(physptr_t pml4_phys, uintptr_t va)
{
    if (!pml4_phys)
        return NULL;

    uint64_t* pml4 = arch_pml4_virt(pml4_phys);
    uint64_t entry = pml4[PML4_INDEX(va)];
    if (!(entry & PTE_PRESENT))
        return NULL;

    uint64_t* pdpt = arch_pml4_virt(entry & PTE_ADDR_MASK);
    entry = pdpt[PDPT_INDEX(va)];
    if (!(entry & PTE_PRESENT) || (entry & PTE_HUGE))
        return NULL;

    uint64_t* pd = arch_pml4_virt(entry & PTE_ADDR_MASK);
    entry = pd[PD_INDEX(va)];
    if (!(entry & PTE_PRESENT) || (entry & PTE_HUGE))
        return NULL;

    uint64_t* pt = arch_pml4_virt(entry & PTE_ADDR_MASK);
    return &pt[PT_INDEX(va)];
}

physptr_t arch_pml4_create()
{
    physptr_t pml4_phys = pmm_alloc_pages_zeroed(1);
    if (!pml4_phys)
        return 0;

    uint64_t* pml4 = arch_pml4_virt(pml4_phys);
    uint64_t* kernel_pml4 = arch_pml4_virt(kernel_pagedir_phys);

    // kernel half is shared, not copied
    for (size_t i = 256; i < PT_ENTRIES; i++)
        pml4[i] = kernel_pml4[i];

    return pml4_phys;
}

physptr_t arch_pml4_kernel()
{
    return kernel_pagedir_phys;
}

void arch_pml4_free(physptr_t pml4_phys)
{
    if (!pml4_phys)
        return;

    vmm_pagetable_free_owned(pml4_phys);
}

bool arch_pml4_is_current(physptr_t pml4_phys)
{
    return pagedir_ptr_get() == pml4_phys;
}

int arch_map_pages(physptr_t pml4_phys, uintptr_t va, physptr_t pa,
                   size_t pages, uint32_t prot, uint32_t vm_flags)
{
    if (!pml4_phys || !pages)
        return -E_INVAL;
    if ((va & (PAGE_SIZE_4K - 1)) || (pa & (PAGE_SIZE_4K - 1)))
        return -E_INVAL;

    map_4k_pages(arch_pml4_virt(pml4_phys), va, pa, pages,
                 arch_prot_to_pte(prot, vm_flags));
    return 0;
}

void arch_unmap_pages(physptr_t pml4_phys, uintptr_t va, size_t pages)
{
    if (!pml4_phys || !pages)
        return;
    if (va & (PAGE_SIZE_4K - 1))
        return;

    unmap_4k_pages(arch_pml4_virt(pml4_phys), va, pages);
}

void arch_protect_pages(physptr_t pml4_phys, uintptr_t va, size_t pages,
                        uint32_t prot, uint32_t vm_flags)
{
    uint64_t new_flags = arch_prot_to_pte(prot, vm_flags);
    uint64_t mask = PTE_USER | PTE_WRITABLE | PTE_NX;

    for (size_t page = 0; page < pages; page++) {
        uintptr_t page_va = va + page * PAGE_SIZE_4K;
        uint64_t* pte = arch_pte_get(pml4_phys, page_va);
        if (!pte || !(*pte & PTE_PRESENT))
            continue;

        *pte = (*pte & ~mask) | (new_flags & mask);
        invlpg(page_va);
    }
}


physptr_t arch_virt_to_phys(physptr_t pml4_phys, uintptr_t va)
{
    if (!pml4_phys)
        return 0;

    uint64_t* pml4 = arch_pml4_virt(pml4_phys);

    uint64_t e = pml4[PML4_INDEX(va)];
    if (!(e & PTE_PRESENT))
        return 0;

    uint64_t* pdpt = arch_pml4_virt(e & PTE_ADDR_MASK);
    e = pdpt[PDPT_INDEX(va)];

    if (!(e & PTE_PRESENT))
        return 0;

    if (e & PTE_HUGE)
        return (e & PTE_ADDR_MASK) |
               (va & (PAGE_SIZE_1G - 1));

    uint64_t* pd = arch_pml4_virt(e & PTE_ADDR_MASK);
    e = pd[PD_INDEX(va)];

    if (!(e & PTE_PRESENT))
        return 0;

    if (e & PTE_HUGE)
        return (e & PTE_ADDR_MASK) |
               (va & (PAGE_SIZE_2M - 1));

    uint64_t* pt = arch_pml4_virt(e & PTE_ADDR_MASK);
    e = pt[PT_INDEX(va)];

    if (!(e & PTE_PRESENT))
        return 0;

    return (e & PTE_ADDR_MASK) |
           (va & (PAGE_SIZE_4K - 1));
}


void arch_copy_pages(physptr_t dst, physptr_t src, size_t pages)
{
    memcpy(PHYS_2_HHDM(dst), PHYS_2_HHDM(src), pages * PAGE_SIZE_4K);
}

void arch_kmap_pages(uintptr_t va, physptr_t pa, size_t pages)
{
    if (!pages || (va & (PAGE_SIZE_4K - 1)) || (pa & (PAGE_SIZE_4K - 1)))
        return;

    map_4k_pages(arch_pml4_virt(arch_pml4_kernel()), va, pa, pages,
                 PTE_PRESENT | PTE_WRITABLE | PTE_NX);
}

void arch_kunmap_pages(uintptr_t va, size_t pages)
{
    if (!pages || (va & (PAGE_SIZE_4K - 1)))
        return;

    unmap_4k_pages(arch_pml4_virt(arch_pml4_kernel()), va, pages);
}

void arch_map_mmio_pages(uintptr_t va, physptr_t pa, size_t pages)
{
    if (!pages || (va & (PAGE_SIZE_4K - 1)) || (pa & (PAGE_SIZE_4K - 1)))
        return;

    map_4k_pages(arch_pml4_virt(arch_pml4_kernel()), va, pa, pages,
                 MMIO_FLAGS);
}
