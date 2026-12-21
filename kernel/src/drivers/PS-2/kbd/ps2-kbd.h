#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "input/input.h"

/* TTY keymap layout for /dev/tty translation (1 = AZERTY, 0 = QWERTY). */
#ifndef TTY_KEYMAP_AZERTY
#define TTY_KEYMAP_AZERTY 1
#endif

int ps2_kbd_init(void);
int ps2_kbd_read_event(input_key_event *ev); /* returns 1 if read, 0 if empty */
int ps2_kbd_read(void *buf, size_t count);    /* raw event bytes, nonblocking */
