

#include "memory/freelist.h"
#include "arch/locks.h"
#include "defines/container_of.h"
#include "defines/lists.h"
#include "memory/memory.h"
#include <stddef.h>
#include <stdint.h>

static struct freelist_range* get_spare_item(struct freelist_space* fl){
    if(fl->spare_nodes.next) {
        struct freelist_range* res = container_of(fl->spare_nodes.next, struct freelist_range, node);
        list_del(fl->spare_nodes.next);
        return res;
    }
    return NULL;
}
 
uintptr_t freelist_alloc(
    struct freelist_space* fl, 
    size_t size
) {
    spin_lock(&fl->lock);
    
    struct list_head* node = fl->head.next;
    
    while (node) {
        struct freelist_range* curr = container_of(node, struct freelist_range, node);
        
        if(curr->size >= size) {
            uintptr_t res = curr->base;
            curr->size -= size;
            curr->base += size;

            spin_unlock(&fl->lock);
            return res;
        }
        
        node = node->next;
    }
    return FREELIST_ALLOC_FAIL;

    spin_unlock(&fl->lock);
}

void freelist_free(
    struct freelist_space* fl, 
    uintptr_t start, 
    size_t size
) {
    spin_lock(&fl->lock);

    struct list_head* node = fl->head.next;
    
    while (node) {
        struct freelist_range* curr = container_of(node, struct freelist_range, node);
        
        if(curr->base + curr->size ) {
            uintptr_t res = curr->base;
            curr->size -= size;
            curr->base += size;
            
            spin_unlock(&fl->lock);
            return;
        }
        
        node = node->next;
    }
    
    spin_unlock(&fl->lock);
}


bool freelist_add_range(struct freelist_space* fl, uintptr_t start, size_t size) {
    spin_lock(&fl->lock);

    struct list_head* prev = &fl->head;
    struct list_head* node = fl->head.next;

    while (node) {
        struct freelist_range* curr = container_of(node, struct freelist_range, node);

        if (start + size == curr->base) {
            curr->base = start;
            curr->size += size;
            
            spin_unlock(&fl->lock);
            return true;
        } else if (start == curr->base + curr->size) {
            curr->size += size;
            
            spin_unlock(&fl->lock);
            return true;
        } else if (start < curr->base) {
            struct freelist_range* new = get_spare_item(fl);
            if (!new) { spin_unlock(&fl->lock); return false; }
            new->base = start;
            new->size = size;
            new->node.next = node;
            prev->next = &new->node;
            
            spin_unlock(&fl->lock);
            return true;
        }

        prev = node;
        node = node->next;
    }

    struct freelist_range* new = get_spare_item(fl);
    if (!new) { spin_unlock(&fl->lock); return false; }
    new->base = start;
    new->size = size;
    new->node.next = NULL;
    prev->next = &new->node;

    spin_unlock(&fl->lock);
    return true;
}


uintptr_t freelist_remove_range(
    struct freelist_space* fl, 
    uintptr_t start,
    size_t size
) {
    spin_lock(&fl->lock);

    struct list_head* prev = &fl->head;
    struct list_head* node = fl->head.next;
    uintptr_t end = start + size;

    while (node) {
        struct freelist_range* curr = container_of(node, struct freelist_range, node);
        uintptr_t curr_end = curr->base + curr->size;

        if (start >= curr->base && end <= curr_end) {
            if (start == curr->base && end == curr_end) {
                prev->next = node->next;
            } else if (start == curr->base) {
                curr->base = end;
                curr->size -= size;
            } else if (end == curr_end) {
                curr->size -= size;
            } else {
                struct freelist_range* new = get_spare_item(fl);

                new->base = end;
                new->size = curr_end - end;
                new->node.next = node->next;
                node->next = &new->node;
                curr->size = start - curr->base;
            }
            spin_unlock(&fl->lock);
            return start;
        }

        prev = node;
        node = node->next;
    }
    
    spin_unlock(&fl->lock);

    return 0;
}


void freelist_init(
    struct freelist_space* fl,
    uintptr_t pool,
    size_t pool_size
) {
    spinlock_init(&fl->lock);
    spin_lock(&fl->lock);
    struct freelist_range* pool_ptr = (struct freelist_range*)pool;

    for(size_t i = 0; i < (pool_size/sizeof(struct freelist_range))-1; i++){
        pool_ptr[i].node.next = &pool_ptr[i+1].node;
        pool_ptr[i+1].node.prev = &pool_ptr[i].node;
    }

    pool_ptr[0].node.prev = &fl->spare_nodes;
    fl->spare_nodes.next = &pool_ptr[0].node;
    spin_unlock(&fl->lock);
}