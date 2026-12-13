#include "kernel_node.h"
#include "vfs/chardev/chardev.h"

static ssize_t devzero_read(struct file* file, char* buf, size_t count, loff_t* offset) {
    RET_IF(!file || !buf, -E_INVAL);
    memset(buf, 0, count);
    if (offset)
        *offset += count;
    return count;
}

static ssize_t devzero_write(struct file* file, const char* buf, size_t count, loff_t* offset) {
    RET_IF(!file || !buf, -E_INVAL);
    (void)buf;
    if (offset)
        *offset += count;
    return count;
}

static struct file_operations devzero_fops = {
    .open = vfs_kernel_node_open,
    .read = devzero_read,
    .write = devzero_write,
    .release = vfs_kernel_node_release,
    .lseek = chardev_lseek,
};

VFS_KERNEL_NODE(zero, "/dev/zero", &devzero_fops, 0666 | S_IFCHR)
