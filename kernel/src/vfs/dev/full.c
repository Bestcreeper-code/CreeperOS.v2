#include "kernel_node.h"
#include "vfs/chardev/chardev.h"

static ssize_t devfull_read(struct file* file, char* buf, size_t count, loff_t* offset) {
    RET_IF(!file || !buf, -E_INVAL);
    memset(buf, 0, count);
    if (offset)
        *offset += count;
    return count;
}

static ssize_t devfull_write(struct file* file, const char* buf, size_t count, loff_t* offset) {
    RET_IF(!file || !buf, -E_INVAL);
    (void)buf;
    (void)count;
    (void)offset;
    return -E_NOSPC;
}

static struct file_operations devfull_fops = {
    .open = vfs_kernel_node_open,
    .read = devfull_read,
    .write = devfull_write,
    .release = vfs_kernel_node_release,
    .lseek = chardev_lseek,
};

VFS_KERNEL_NODE(full, "/dev/full", &devfull_fops, 0666 | S_IFCHR)
