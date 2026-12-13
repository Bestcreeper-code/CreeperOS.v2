#include "kernel_node.h"
#include "vfs/chardev/chardev.h"
#include "drivers/pit/pit.h"
#include <stdint.h>

static uint64_t rng_state = 0;

static uint64_t rng_next(void) {
    if (!rng_state)
        rng_state = rdtsc() ^ 0x9E3779B97F4A7C15ULL;

    /* fold in fresh timing jitter each call */
    rng_state ^= rdtsc();

    uint64_t x = rng_state;
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    rng_state = x;

    return x * 0x2545F4914F6CDD1DULL;
}

static ssize_t devrandom_read(struct file* file, char* buf, size_t count, loff_t* offset) {
    RET_IF(!file || !buf, -E_INVAL);

    size_t written = 0;
    while (written < count) {
        uint64_t r = rng_next();
        size_t chunk = count - written;
        if (chunk > sizeof(r))
            chunk = sizeof(r);

        memcpy(buf + written, &r, chunk);
        written += chunk;
    }

    if (offset)
        *offset += written;

    return written;
}

static ssize_t devrandom_write(struct file* file, const char* buf, size_t count, loff_t* offset) {
    RET_IF(!file || !buf, -E_INVAL);
    (void)buf;
    if (offset)
        *offset += count;
    return count;
}

static struct file_operations devrandom_fops = {
    .open = vfs_kernel_node_open,
    .read = devrandom_read,
    .write = devrandom_write,
    .release = vfs_kernel_node_release,
    .lseek = chardev_lseek,
};

VFS_KERNEL_NODE(random, "/dev/random", &devrandom_fops, 0666 | S_IFCHR)
VFS_KERNEL_NODE(urandom, "/dev/urandom", &devrandom_fops, 0666 | S_IFCHR)
