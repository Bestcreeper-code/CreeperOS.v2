#include "arch/mm.h"
#include "cpu/cpu.h"
#include "debug/Logger.h"
#include "arch/interrupts.h"
#include "arch/x86_64/cpu/idt.h"
#include "asm/asm.h"
#include "defines/compiler_defs.h"
#include "ps2-kbd.h"
#include "input/input.h"
#include "interrupts/interrupts.h"
#include "memops.h"
#include "drivers/drivers.h"
#include "memory/memory.h"
#include "memory/pmm.h"
#include "scheduler/scheduler.h"
#include "string/format.h"
#include "vfs/vfs.h"
#include "vfs/fs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static uint8_t kbd_modifiers;
static bool extended = false;

#define INPUT_EVENT_BUFFER_SIZE 256
static volatile input_key_event input_event_buffer[INPUT_EVENT_BUFFER_SIZE];
static volatile uint16_t buf_head = 0;
static volatile uint16_t buf_tail = 0;

#define HARDCODED_PS2_KBD_INTERRUPT_VECTOR_INDEX 33

static void push_event(uint16_t code, uint8_t pressed) {
    uint16_t next_tail = (buf_tail + 1) % INPUT_EVENT_BUFFER_SIZE;
    if (next_tail == buf_head)
        return;

    input_event_buffer[buf_tail].code = code;
    input_event_buffer[buf_tail].pressed = pressed;
    input_event_buffer[buf_tail].modifiers = kbd_modifiers;
    buf_tail = next_tail;
}

static void set_mod(uint8_t flag, bool on) {
    if (on) kbd_modifiers |= flag;
    else kbd_modifiers &= (uint8_t)~flag;
}

GCC_ATTR((interrupt))
void ps2_keyboard_handler(void* frame) {

    uint8_t status = inb(0x64);
    if (!(status & 0x01)) {
        _current_eoi((uint8_t)HARDCODED_PS2_KBD_INTERRUPT_VECTOR_INDEX);
        return;
    }

    uint8_t scancode = inb(0x60);

    if (scancode == 0xE0) {
        extended = true;
        _current_eoi((uint8_t)HARDCODED_PS2_KBD_INTERRUPT_VECTOR_INDEX);
        return;
    }

    bool released = (scancode & 0x80) != 0;
    uint8_t keycode = scancode & 0x7F;
    uint16_t code = (uint16_t)keycode | ((uint16_t)(extended ? 0xE0 : 0x00) << 8);

    // update modifier state
    if (extended) {
        if (keycode == 0x1D) set_mod(INPUT_MOD_CTRL, !released);
        else if (keycode == 0x38) set_mod(INPUT_MOD_ALTGR, !released);
    } else {
        switch (keycode) {
            case 0x2A:
            case 0x36: set_mod(INPUT_MOD_SHIFT, !released); break;
            case 0x1D: set_mod(INPUT_MOD_CTRL, !released); break;
            case 0x38: set_mod(INPUT_MOD_ALT, !released); break;
            case 0x3A:
                if (!released) set_mod(INPUT_MOD_CAPS, !(kbd_modifiers & INPUT_MOD_CAPS));
                break;
            default: break;
        }
    }

    push_event(code, released ? 0 : 1);
    extended = false;

    _current_eoi((uint8_t)HARDCODED_PS2_KBD_INTERRUPT_VECTOR_INDEX);
}

int ps2_kbd_read_event(input_key_event *ev) {
    if (buf_head == buf_tail)
        return 0;
    ev->code = input_event_buffer[buf_head].code;
    ev->pressed = input_event_buffer[buf_head].pressed;
    ev->modifiers = input_event_buffer[buf_head].modifiers;
    buf_head = (buf_head + 1) % INPUT_EVENT_BUFFER_SIZE;
    return 1;
}

int ps2_kbd_read(void *buf, size_t count) {
    size_t bytes_read = 0;
    unsigned char *out = (unsigned char *)buf;

    while (bytes_read + sizeof(input_key_event) <= count) {
        input_key_event ev;
        if (!ps2_kbd_read_event(&ev)) {
            if (bytes_read == 0)
                return 0;
            break;
        }
        memcpy(out + bytes_read, &ev, sizeof(ev));
        bytes_read += sizeof(ev);
    }

    return (int)bytes_read;
}

static int ps2_kbd_dev_read(struct input_device* dev, void* buf, size_t count, loff_t offset) {
    return ps2_kbd_read(buf, count);
}

static int ps2_kbd_dev_write(struct input_device* dev, const void* buf, size_t count, loff_t offset) {
    return -1;
}

struct input_device_ops ps2_kbd_ops = {
    .read  = ps2_kbd_dev_read,
    .write = ps2_kbd_dev_write,
    .ioctl = NULL
};

int ps2_kbd_init() {
    idt_set_allocated(HARDCODED_PS2_KBD_INTERRUPT_VECTOR_INDEX);
    setup_interrupt_vector(HARDCODED_PS2_KBD_INTERRUPT_VECTOR_INDEX, ps2_keyboard_handler, IRQ_FLAG_INTERRUPT);

    outb(0x64, 0xAE);
    outb(0x60, 0xF4);

    
    for (size_t i = 0; i < 100000 && !(inb(0x64) & 0x01); i++);
    uint8_t ack = inb(0x60);

    struct input_device* kbd_dev = register_input_device(
        "PS/2 Keyboard",
        &ps2_kbd_ops,
        NULL
    );

    if (kbd_dev == NULL) {
        Sys_Error("couldn't register ps2 in input registery\n");
        return -1;
    }

    return 0;
}
REGISTER_DRIVER_DEV(ps_2_kbd, ps2_kbd_init);
