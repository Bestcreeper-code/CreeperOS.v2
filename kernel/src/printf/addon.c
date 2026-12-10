#include "printf/addon.h"
#include "Flanterm/src/flanterm.h"
#include "printf/printf.h"

extern struct flanterm_context* ft_ctx;   // your kernel's terminal

static void _term_flush(term_buf_t* t)
{
  if (t->n && ft_ctx) {
    flanterm_write(ft_ctx, t->buf, t->n);
  }
  t->n = 0;
}

static inline void _out_term(char character, void* buffer, size_t idx, size_t maxlen)
{
  (void)idx; (void)maxlen;
  if (!character) return;                 // skip the terminating \0, like _out_char does
  term_buf_t* t = (term_buf_t*)buffer;
  if (t->n == TERM_CHUNK) _term_flush(t);
  t->buf[t->n++] = character;
}