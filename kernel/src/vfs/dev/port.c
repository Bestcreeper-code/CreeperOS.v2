#include "kernel_node.h"
#include "asm/asm.h"
#include "vfs/chardev/chardev.h"

static ssize_t devport_read(struct file* file, char* buf, size_t count, loff_t* offset) {
    RET_IF(!file || !buf || !offset, -E_INVAL);

    for (size_t i = 0; i < count; i++) {
        uint16_t port = (uint16_t)(*offset + (loff_t)i);
        buf[i] = (char)inb(port);
    }
    *offset += count;

    return count;
}

static ssize_t devport_write(struct file* file, const char* buf, size_t count, loff_t* offset) {
    RET_IF(!file || !buf || !offset, -E_INVAL);

    for (size_t i = 0; i < count; i++) {
        uint16_t port = (uint16_t)(*offset + (loff_t)i);
        outb(port, (uint8_t)buf[i]);
    }
    *offset += count;

    return count;
}

static struct file_operations devport_fops = {
    .open = vfs_kernel_node_open,
    .read = devport_read,
    .write = devport_write,
    .release = vfs_kernel_node_release,
    .lseek = chardev_lseek,
};

VFS_KERNEL_NODE(port, "/dev/port", &devport_fops, 0600)
