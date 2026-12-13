#include "devfs.h"

#include "defines/err_codes.h"
#include "input/input.h"
#include "printf/printf.h"
#include "vfs/chardev/chardev.h"
#include "vfs/fs.h"
#include "vfs/vfs.h"

#include <stddef.h>
#include <stdint.h>

int k_devfs_create(const char* path, struct file_operations* fops, umode_t mode) {
    return vfs_create_kernel_node(path, fops, mode);
}

static int devfs_indev_open(struct inode* inode, struct file* file) {
    RET_IF(!inode, -E_INVAL);

    file->f_inode = inode;
    file->f_pos = 0;
    file->f_ops = inode->i_fop;
    file->private_data = inode->i_private; /* struct input_device* */

    return 0;
}

static int devfs_indev_release(struct inode* inode, struct file* file) {
    RET_IF(!file, -E_INVAL);

    file->private_data = NULL;
    file->f_ops = NULL;
    return 0;
}

static ssize_t devfs_indev_read(struct file* file, char* buf, size_t count, loff_t* offset) {
    RET_IF(!file, -E_INVAL);

    struct input_device* idev = (struct input_device*)file->private_data;
    RET_IF(!idev || !idev->ops || !idev->ops->read, -E_INVAL);

    loff_t off = offset ? *offset : 0;
    int res = idev->ops->read(idev, buf, count, off);

    if (res > 0 && offset)
        *offset += res;

    return res;
}

static ssize_t devfs_indev_write(struct file* file, const char* buf, size_t count, loff_t* offset) {
    RET_IF(!file, -E_INVAL);

    struct input_device* idev = (struct input_device*)file->private_data;
    RET_IF(!idev || !idev->ops || !idev->ops->write, -E_INVAL);

    loff_t off = offset ? *offset : 0;
    int res = idev->ops->write(idev, (void*)buf, count, off);

    if (res > 0 && offset)
        *offset += res;

    return res;
}

static struct file_operations devfs_indev_fops = {
    .open = devfs_indev_open,
    .read = devfs_indev_read,
    .write = devfs_indev_write,
    .release = devfs_indev_release,
    .lseek = chardev_lseek,
};

int devfs_register_input(struct input_device* idev) {
    RET_IF(!idev, -E_INVAL);

    char path[64];
    sprintf(path, "/dev/input/input%d", idev->id);

    int res = vfs_create_kernel_node(path, &devfs_indev_fops, 0640 | S_IFCHR);
    RET_IF(res < 0, res);

    struct dentry* dentry = kpath_lookup(root_dentry->inode, path);
    RET_IF(!dentry || !dentry->inode, -E_NOENT);

    dentry->inode->i_private = idev; /* attach runtime state after creation */
    return 0;
}