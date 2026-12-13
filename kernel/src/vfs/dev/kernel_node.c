#include "kernel_node.h"

int vfs_kernel_node_open(struct inode* inode, struct file* file) {
    RET_IF(!inode, -E_INVAL);

    file->f_inode = inode;
    file->f_pos = 0;
    file->f_ops = inode->i_fop;
    file->private_data = inode->i_private;

    return 0;
}

int vfs_kernel_node_release(struct inode* inode, struct file* file) {
    (void)inode;
    RET_IF(!file, -E_INVAL);

    file->private_data = NULL;
    file->f_ops = NULL;

    return 0;
}
