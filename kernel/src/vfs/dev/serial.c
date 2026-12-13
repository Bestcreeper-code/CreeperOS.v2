#include "kernel_node.h"
#include "asm/asm.h"
#include "debug/Logger.h"
#include "vfs/chardev/chardev.h"
#include "scheduler/scheduler.h"

static ssize_t devserial_read(struct file* file, char* buf, size_t count, loff_t* offset) {
    RET_IF(!file || !buf, -E_INVAL);
    (void)offset;
    if (!count)
        return 0;

    while (!(inb(COM1_PORT + 5) & 1))
        _yield();

    size_t n = 0;
    while (n < count && (inb(COM1_PORT + 5) & 1))
        buf[n++] = (char)inb(COM1_PORT);

    return n;
}

static ssize_t devserial_write(struct file* file, const char* buf, size_t count, loff_t* offset) {
    RET_IF(!file || !buf, -E_INVAL);

    for (size_t i = 0; i < count; i++)
        serial_write_char(buf[i]);

    if (offset)
        *offset += count;

    return count;
}

static struct file_operations devserial_fops = {
    .open = vfs_kernel_node_open,
    .read = devserial_read,
    .write = devserial_write,
    .release = vfs_kernel_node_release,
    .lseek = chardev_lseek,
};

VFS_KERNEL_NODE(serial, "/dev/serial", &devserial_fops, 0666 | S_IFCHR)
