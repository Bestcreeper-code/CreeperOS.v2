#include "kernel_node.h"
#include "vfs/ramfile.h"
#include "arch/mm.h"

static ssize_t devmem_read(struct file* file, char* buf, size_t count, loff_t* offset) {
    RET_IF(!file || !buf || !offset, -E_INVAL);

    physptr_t phys_addr = (physptr_t)PHYS_2_HHDM(*offset);
    memcpy(buf, (void*)(uintptr_t)phys_addr, count);
    *offset += count;

    return count;
}

static ssize_t devmem_write(struct file* file, const char* buf, size_t count, loff_t* offset) {
    RET_IF(!file || !buf || !offset, -E_INVAL);

    physptr_t phys_addr = (physptr_t)PHYS_2_HHDM(*offset);
    memcpy((void*)(uintptr_t)phys_addr, buf, count);
    *offset += count;

    return count;
}

static struct file_operations devmem_fops = {
    .open = vfs_kernel_node_open,
    .read = devmem_read,
    .write = devmem_write,
    .release = vfs_kernel_node_release,
    .lseek = ramfile_lseek,
};

VFS_KERNEL_NODE(mem, "/dev/mem", &devmem_fops, 0600)
