#pragma once

#include <stddef.h>
#define TERM_CHUNK 256

typedef struct {
  size_t n;
  char   buf[TERM_CHUNK];
} term_buf_t;


static void _term_flush(term_buf_t* t);
static inline void _out_term(char character, void* buffer, size_t idx, size_t maxlen);