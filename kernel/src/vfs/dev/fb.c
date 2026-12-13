#include "kernel_node.h"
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

static struct file_operations devfb_fops = {
    .open = vfs_kernel_node_open,
    .read = devfb_read,
    .write = devfb_write,
    .release = vfs_kernel_node_release,
    .lseek = ramfile_lseek,
};

VFS_KERNEL_NODE(fb, "/dev/fb", &devfb_fops, 0600)
