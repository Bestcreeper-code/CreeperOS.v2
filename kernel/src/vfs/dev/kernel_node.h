#pragma once

#include "vfs/vfs.h"
#include "defines/err_codes.h"
#include "memops.h"

/* Common open/release for simple kernel-backed VFS nodes (dev/sys/proc...). */
int vfs_kernel_node_open(struct inode* inode, struct file* file);
int vfs_kernel_node_release(struct inode* inode, struct file* file);
