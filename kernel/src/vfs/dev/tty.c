#include "defines/tty.h"
#include "defines/ioctl.h"
#include "kernel_node.h"
#include "debug/Logger.h"
#include "printf/printf.h"
#include "vfs/chardev/chardev.h"


static ssize_t devtty_read(struct file* file, char* buf, size_t count, loff_t* offset) {
    RET_IF(!file, -E_INVAL);
    (void)buf;
    (void)count;
    (void)offset;
    return 0;
}

static ssize_t devtty_write(struct file* file, const char* buf, size_t count, loff_t* offset) {
    RET_IF(!file || !buf, -E_INVAL);
    
    ktty_write(buf, count);
    
    if (offset)
    *offset += count;

return count;
}

static int devtty_ioctl(struct file* fil, int op, unsigned long arg) {
    switch (op) {
        case IOCTL_TCGETS: {
            struct termios* pr = (struct termios*)arg;
            
        }
    }
}

static struct file_operations devtty_fops = {
    .open = vfs_kernel_node_open,
    .read = devtty_read,
    .write = devtty_write,
    .release = vfs_kernel_node_release,
    .lseek = chardev_lseek,
    // .ioctl = 
};

VFS_KERNEL_NODE(tty, "/dev/tty", &devtty_fops, 0666 | S_IFCHR)
