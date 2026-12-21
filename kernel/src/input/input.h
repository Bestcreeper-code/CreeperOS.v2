#pragma once

#include "defines/lists.h"
#include "defines/types.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct input_device;


#define INPUT_MOD_ALT     0x01
#define INPUT_MOD_ALTGR   0x02
#define INPUT_MOD_CTRL    0x04
#define INPUT_MOD_SHIFT   0x08
#define INPUT_MOD_CAPS    0x10

typedef struct input_key_event {
    uint16_t code;      // low byte = keycode, high byte = prefix
    bool pressed;
    uint8_t modifiers;
} input_key_event;

struct input_device_ops {
    int (*read)(struct input_device*, void* buf, size_t size, loff_t offset);
    int (*write)(struct input_device*, const void* buf, size_t size, loff_t offset);
    int (*ioctl)(struct input_device*, int op, ...);
};

typedef struct input_device {
    int id;
    const char* name;
    void* private_data;

    struct input_device_ops* ops;

    struct list_head list;
} input_device;


struct input_device* register_input_device(const char* name, 
        struct input_device_ops* ops, void* private_data);
int unregister_input_device(struct input_device* idev);
int get_input_device_amount();