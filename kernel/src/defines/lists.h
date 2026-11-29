#pragma once

// #include "io.h"


#include <stddef.h>
struct list_head {
	struct list_head *next, *prev;
};



#define list_for_each(pos, head) \
	for (pos = (head)->next; pos != head; pos = pos->next)

	
static inline void list_del(struct list_head *entry) {
	if (entry->prev) entry->prev->next = entry->next;
	if (entry->next) entry->next->prev = entry->prev;
	entry->next = NULL;
	entry->prev = NULL;
}

static inline void list_add(struct list_head *entry, struct list_head *head)
{
	head->next->prev = entry;
	entry->next = head->next;
	entry->prev = head;
	head->next = entry;
}




struct hlist_head {
	struct hlist_node *first;
};

struct hlist_node {
	struct hlist_node *next, **pprev;
};

#define hlist_for_each(pos, head) \
	for (pos = (head)->first; pos ; pos = pos->next)
	
#define HLIST_HEAD_INIT { .first = NULL }
#define HLIST_HEAD(name) struct hlist_head name = {  .first = NULL }
#define INIT_HLIST_HEAD(ptr) ((ptr)->first = NULL)
static inline void INIT_HLIST_NODE(struct hlist_node *h){
	h->next = NULL;
	h->pprev = NULL;
}



static inline void hlist_add_head(struct hlist_node *node, struct hlist_head *head)
{
	struct hlist_node *first = head->first;
	node->next = first;
	if (first)
		first->pprev = &node->next;
	head->first = node;
	node->pprev = &head->first;
    
}

static inline void hlist_del(struct hlist_node *n)
{
	struct hlist_node* next = n->next;
	struct hlist_node** pprev = n->pprev;

	*pprev = next;
	if (next) next->pprev = pprev;
	n->next = NULL;
	n->pprev = NULL;
}