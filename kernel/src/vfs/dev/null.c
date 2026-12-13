#include "kernel_node.h"
#include "vfs/chardev/chardev.h"

static ssize_t devnull_read(struct file* file, char* buf, size_t count, loff_t* offset) {
    RET_IF(!file, -E_INVAL);
    (void)buf;
    (void)count;
    (void)offset;
    return 0;
}

static ssize_t devnull_write(struct file* file, const char* buf, size_t count, loff_t* offset) {
    RET_IF(!file || !buf, -E_INVAL);
    (void)buf;
    if (offset)
        *offset += count;
    return count;
}

static struct file_operations devnull_fops = {
    .open = vfs_kernel_node_open,
    .read = devnull_read,
    .write = devnull_write,
    .release = vfs_kernel_node_release,
    .lseek = chardev_lseek,
};

VFS_KERNEL_NODE(null, "/dev/null", &devnull_fops, 0666 | S_IFCHR)
