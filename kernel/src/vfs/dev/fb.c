#include "kernel_node.h"
#include "memory/mm.h"
#include "vfs/ramfile.h"
#include "requests.h"
#include "vfs/vfs.h"

static ssize_t devfb_read(struct file* file, char* buf, size_t count, loff_t* offset) {
    RET_IF(!file || !buf || !offset, -E_INVAL);

    struct limine_framebuffer* fb = framebuffer_request.response->framebuffers[0];
    RET_IF(!fb, -E_NODEV);

    size_t size = (size_t)fb->pitch * (size_t)fb->height;
    if ((size_t)*offset >= size)
        return 0;
    if (count > size - *offset)
        count = size - *offset;

    memcpy(buf, (uint8_t*)(fb->address) + *offset, count);
    *offset += count;
    return count;
}

static ssize_t devfb_write(struct file* file, const char* buf, size_t count, loff_t* offset) {
    RET_IF(!file || !buf || !offset, -E_INVAL);

    struct limine_framebuffer* fb = framebuffer_request.response->framebuffers[0];
    RET_IF(!fb, -E_NODEV);

    size_t size = (size_t)fb->pitch * (size_t)fb->height;
    RET_IF((size_t)*offset >= size, -E_NOSPC);
    if (count > size - *offset)
        count = size - *offset;

    memcpy((uint8_t*)(fb->address) + *offset, buf, count);
    *offset += count;
    return count;
}

static int devfb_mmap(struct file* file, struct vma* vma)
{
    RET_IF(!file || !vma, -E_INVAL);

    struct limine_framebuffer* fb = framebuffer_request.response->framebuffers[0];
    RET_IF(!fb, -E_NODEV);

    physptr_t fb_phys = mm_virt_to_phys(kernel_mm, (uintptr_t)fb->address);
    RET_IF(!fb_phys || (fb_phys & (MM_PAGE_SIZE - 1)), -E_NODEV);

    size_t size = (size_t)fb->pitch * (size_t)fb->height;
    size_t fb_pages = (size + MM_PAGE_SIZE - 1) / MM_PAGE_SIZE;

    size_t len = vma->end - vma->start;
    size_t pages = len / MM_PAGE_SIZE;
    size_t pgoff = (size_t)vma->file_page_off;

    if (pgoff >= fb_pages || pages > fb_pages - pgoff)
        return -E_INVAL;

    vma->flags &= ~(VM_OWNED | VM_ALLOC_ON_FAULT);
    vma->flags |= VM_MMIO | VM_SHARED | VM_NOCACHE;

    return vma_map_phys(vma, 0, fb_phys + pgoff * MM_PAGE_SIZE, len);
}

static struct file_operations devfb_fops = {
    .open = vfs_kernel_node_open,
    .read = devfb_read,
    .write = devfb_write,
    .release = vfs_kernel_node_release,
    .lseek = ramfile_lseek,
    
    .mmap = devfb_mmap
};

VFS_KERNEL_NODE(fb, "/dev/fb", &devfb_fops, 0600)
