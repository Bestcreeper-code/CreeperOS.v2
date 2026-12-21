#include "vfs.h"
#include  "arch/mm.h"
#include "debug/Logger.h"
#include "defines/container_of.h"
#include "drivers/drivers.h"
#include "fs.h"
#include "defines/lists.h"
#include "memory/pmm.h"

#include "scheduler/scheduler.h"
#include "string/string.h"
#include "memory/memory.h"
#include "memops.h"
// #include "time.h"
#include "defines/types.h"
#include "defines/err_codes.h"
#include <stddef.h>
#include "syscalls/syscall.h"
#include "drivers/drivers.h"
#include "vfs/ramfile.h"

static struct file_system_type *fs_registry = NULL;

extern struct inode tmp_root_inode;
struct dentry tmp_root_dentry = {
    .inode = &tmp_root_inode,
    .name = "",
    .parent = NULL
};

struct inode tmp_root_inode = {
    .i_op = &ram_dir_iops,
    .i_fop = &ram_file_fops,
    .i_dentry = &tmp_root_dentry,
    .i_count= 9999,
    .i_mode = S_IFDIR | 0777
    
};

struct dentry* root_dentry =  &tmp_root_dentry;

struct inode_operations def_vfs_i_ops = {
    .create = vfs_create,
    .lookup = vfs_lookup,
    .mkdir = vfs_mkdir,
};



int register_filesystem(struct file_system_type *fs) {
    fs->next = fs_registry;
    fs_registry = fs;
    return 0;
}

struct file_system_type *find_filesystem(const char *name) {
    struct file_system_type *fs = fs_registry;
    while (fs) {
        if (strcmp(fs->name, name) == 0) return fs;
        fs = fs->next;
    }
    return NULL;
}

struct dentry *vfs_lookup(struct inode* dir, struct dentry* file, unsigned int flags) {
    

    struct hlist_node *pos;
    hlist_for_each(pos, &dir->i_dentry->d_children){
        
        struct dentry* curr_sib = container_of(pos, struct dentry, d_sib);

        if (strcmp(file->name, curr_sib->name) == 0){
            return curr_sib;
        }
    }
    return NULL;
}

int vfs_create(struct inode *dir, struct dentry *dentry, umode_t mode, bool excl) {
    struct hlist_node *pos;

    
    hlist_for_each(pos, &dir->i_dentry->d_children) {
        struct dentry *child = container_of(pos, struct dentry, d_sib);

        if (strcmp(child->name, dentry->name) == 0) {
            return -E_EXIST;
        }
    }

    struct inode *new_inode = kmalloc(sizeof(struct inode));
    RET_IF(!new_inode, -E_NOMEM);

    new_inode->i_mode = mode;
    new_inode->i_op   = dir->i_op;
    new_inode->i_fop  = dir->i_fop;
    
    new_inode->i_uid  = current_process ? current_process->uid : 0;
    new_inode->i_gid  = current_process ? current_process->gid : 0;

    new_inode->i_dentry  = dentry;
    new_inode->i_count   = 0;
    new_inode->i_private = NULL;

    INIT_HLIST_HEAD(&dentry->d_children);
    INIT_HLIST_NODE(&dentry->d_sib);

    dentry->inode = new_inode;

    hlist_add_head(&dentry->d_sib, &dir->i_dentry->d_children);

    return 0;
}

int vfs_mkdir(struct inode *dir, struct dentry *dentry, umode_t mode) {

    return vfs_create(dir, dentry, S_IFDIR | (mode & ~S_IFMT), false);
}

int vfs_rmdir(struct inode* dir, struct dentry* dentry) {
    if (!dir || !dentry) return -E_INVAL;

    struct dentry* target = vfs_lookup(dir, dentry, 0);
    if (!target) return -E_NOENT;
    if (!S_ISDIR(target->inode->i_mode)) return -E_NOTDIR;

    // Refuse if directory still has children
    if (!target->d_children.first) return -E_NOTEMPTY;

    hlist_del(&target->d_sib);

    kfree(target->inode);
    kfree(target->name); 
    kfree(target);

    return 0;
}

int vfs_unlink(struct inode* dir, struct dentry* dentry) {
    if (!dir || !dentry) return -E_INVAL;

    struct dentry* target = vfs_lookup(dir, dentry, 0);
    if (!target) return -E_NOENT;
    if (S_ISDIR(target->inode->i_mode)) return -E_ISDIR;

    hlist_del(&target->d_sib);

    if (--target->inode->i_count <= 0)
        kfree(target->inode);

    kfree(target->name);
    kfree(target);

    return 0;
}


int vfs_inv_func(){
    RET_ERR(E_INVAL);
}


#define DIRENT64_ALIGN(x) (((x) + 7) & ~(size_t)7)

ssize_t vfs_getdents64(struct file* file, char* buf, size_t count)
{
    if (!file || !file->f_inode || !buf)
        return -E_INVAL;

    if (!S_ISDIR(file->f_inode->i_mode))
        return -E_NOTDIR;

    struct dentry* dir = file->f_inode->i_dentry;
    if (!dir)
        return -E_INVAL;

    loff_t target = file->f_pos;
    loff_t idx = 0;
    size_t bpos = 0;

    // fake . and ..
    struct dentry* virt[2] = { dir, dir->parent ? dir->parent : dir };

    for (int i = 0; i < 2; i++, idx++) {
        if (idx < target)
            continue;

        const char* name    = (i == 0) ? "." : "..";
        size_t namelen      = (i == 0) ? 1 : 2;
        size_t reclen       = DIRENT64_ALIGN(offsetof(struct linux_dirent64, d_name) + namelen + 1);

        if (bpos + reclen > count) {
            if (bpos == 0)
                return -E_INVAL; // buffer too small 
            file->f_pos = idx;
            return (ssize_t)bpos;
        }

        struct linux_dirent64* d = (struct linux_dirent64*)(buf + bpos);
        d->d_ino    = (uint64_t)(uintptr_t)virt[i]->inode;
        d->d_off    = idx + 1;
        d->d_reclen = (uint16_t)reclen;
        d->d_type   = DT_DIR;
        memcpy(d->d_name, name, namelen + 1);

        bpos += reclen;
    }

    
    struct hlist_node* pos;
    hlist_for_each(pos, &dir->d_children) {
        if (idx < target) {
            idx++;
            continue;
        }

        struct dentry* child = container_of(pos, struct dentry, d_sib);
        size_t namelen = strlen(child->name);
        size_t reclen  = DIRENT64_ALIGN(offsetof(struct linux_dirent64, d_name) + namelen + 1);

        if (bpos + reclen > count) {
            if (bpos == 0)
                return -E_INVAL;
            break;
        }

        struct linux_dirent64* d = (struct linux_dirent64*)(buf + bpos);
        d->d_ino    = (uint64_t)(uintptr_t)child->inode;
        d->d_off    = idx + 1;
        d->d_reclen = (uint16_t)reclen;
        d->d_type   = (child->inode && S_ISDIR(child->inode->i_mode)) ? DT_DIR : DT_REG;
        memcpy(d->d_name, child->name, namelen + 1);

        bpos += reclen;
        idx++;
    }

    file->f_pos = idx;
    return (ssize_t)bpos;
}

loff_t vfs_seek(file* fil, loff_t offset, int origin) {
    switch (origin) {
        case SEEK_SET:
            fil->f_pos = offset;
            return offset;
            
        case SEEK_CUR:
            fil->f_pos += offset;
            return fil->f_pos;
            
        case SEEK_END:
            fil->f_pos = fil->f_inode->i_size + offset;
            return fil->f_pos;
        default:
            return -E_INVAL;
    }
}

extern const struct vfs_kernel_node VFS_KERNEL_NODE_SECTION_START[];
extern const struct vfs_kernel_node VFS_KERNEL_NODE_SECTION_END[];


struct dentry* vfs_walk(struct inode* start, const char* path,
                        bool create_final, umode_t final_mode, bool excl,
                        int* out_err)
{
    if (out_err) *out_err = 0;
    if (!start || !path) { if (out_err) *out_err = -E_INVAL; return NULL; }

    struct dentry* curr = (path[0] == '/') ? root_dentry : start->i_dentry;

    char* copy = strdup(path);
    if (!copy) { if (out_err) *out_err = -E_NOMEM; return NULL; }

    char* save = NULL;
    char* token = strtok_r(copy, "/", &save);
    if (!token) { kfree(copy); return curr; }

    while (token) {
        if (strcmp(token, ".") == 0) {
            token = strtok_r(NULL, "/", &save);
            continue;
        }
        if (strcmp(token, "..") == 0) {
            curr = curr->parent ? curr->parent : curr;
            token = strtok_r(NULL, "/", &save);
            continue;
        }

        char* next_token = strtok_r(NULL, "/", &save);
        bool is_last = (next_token == NULL);

        struct dentry tmp = { .name = token, .inode = NULL, .parent = curr };
        struct dentry* next = curr->inode->i_op->lookup(curr->inode, &tmp, 0);

        if (!next) {
            if (is_last && !create_final) {
                kfree(copy);
                if (out_err) *out_err = -E_NOENT;
                return NULL;
            }

            struct dentry* newnode = kmalloc(sizeof(struct dentry));
            if (!newnode) { kfree(copy); if (out_err) *out_err = -E_NOMEM; return NULL; }
            memset(newnode, 0, sizeof(struct dentry));
            newnode->name = strdup(token);
            newnode->parent = curr;
            if (!newnode->name) {
                kfree(newnode); kfree(copy); if (out_err) *out_err = -E_NOMEM; return NULL;
            }

            int ret;
            if (is_last)
                ret = curr->inode->i_op->create(curr->inode, newnode, final_mode, excl);
            else
                ret = curr->inode->i_op->mkdir(curr->inode, newnode, S_IFDIR | 0755);

            if (ret < 0) {
                if (!is_last && ret == -E_EXIST) {
                    kfree(newnode->name);
                    kfree(newnode);
                    next = curr->inode->i_op->lookup(curr->inode, &tmp, 0);
                    if (!next) { kfree(copy); if (out_err) *out_err = ret; return NULL; }
                } else if (is_last && ret == -E_EXIST) {
                    kfree(newnode->name);
                    kfree(newnode);
                    next = curr->inode->i_op->lookup(curr->inode, &tmp, 0);
                    if (!next) { kfree(copy); if (out_err) *out_err = ret; return NULL; }
                } else {
                    kfree(newnode->name);
                    kfree(newnode);
                    kfree(copy);
                    if (out_err) *out_err = ret;
                    return NULL;
                }
            } else {
                next = newnode;
            }
        }

        if (is_last) {
            if (create_final && excl) {
                kfree(copy);
                if (out_err) *out_err = -E_EXIST;
                return NULL;
            }
            kfree(copy);
            return next;
        }

        if (!next->inode || !S_ISDIR(next->inode->i_mode)) {
            kfree(copy);
            if (out_err) *out_err = -E_NOTDIR;
            return NULL;
        }

        curr = next;
        token = next_token;
    }

    kfree(copy);
    return curr;
}


int vfs_create_kernel_node(const char* path, struct file_operations* fops, umode_t mode)
{
    RET_IF(!path || !fops, -E_INVAL);
    RET_IF(path[0] != '/', -E_INVAL);

    int err = 0;
    struct dentry* d = vfs_walk(root_dentry->inode, path, true, mode, false, &err);
    if (!d)
        return err ? err : -E_NOENT;
    RET_IF(!d->inode, -E_NOENT);

    d->inode->i_fop = fops;
    d->inode->i_private = NULL;
    d->inode->i_size = 0;
    d->inode->i_mode = mode;
    if (!S_ISDIR(mode))
        d->inode->i_op = NULL;

    return 0;
}

int vfs_register_kernel_nodes(void)
{
    for (const struct vfs_kernel_node* it = VFS_KERNEL_NODE_SECTION_START;
         it < VFS_KERNEL_NODE_SECTION_END;
         ++it) {
        if (!it->path || !it->fops)
            continue;
        int res = vfs_create_kernel_node(it->path, it->fops, it->mode);
        RET_IF(res < 0, res);
    }
    return 0;
}

REGISTER_DRIVER_PRE_FS(vfs_kernel_nodes, vfs_register_kernel_nodes);