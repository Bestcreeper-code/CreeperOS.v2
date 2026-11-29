#pragma once

#include "defines/compiler_defs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>




#define PCI_CFG_SIZE 256
#define PCI_CFG_BAR_SIZE 0x04

#define PCI_CFG_BAR_IS_MMIO(bar) (!(bar & 0x1))
#define PCI_CFG_BAR_MMIO_ADDRMASK (~(uint64_t)0xF)

#define PCI_CFG_BAR_TYPE_MASK 0x6u
#define PCI_CFG_BAR_TYPE_64 0x4u
#define PCI_CFG_BAR_IS_64(bar) (!((bar) & 0x1) && (((bar) & PCI_CFG_BAR_TYPE_MASK) == PCI_CFG_BAR_TYPE_64))



enum pci_cfg {
    PCI_CFG_VENDOR_ID   = 0x00,
    PCI_CFG_DEVICE_ID   = 0x02,
    PCI_CFG_COMMAND = 0x04,
    PCI_CFG_STATUS  = 0x06,
    PCI_CFG_REVISION_ID = 0x08,
    PCI_CFG_CLASS_PROG  = 0x09,
    PCI_CFG_CLASS_DEVICE    = 0x0A,
    PCI_CFG_CACHE_LINE_SIZE = 0x0C,
    PCI_CFG_LATENCY_TIMER   = 0x0D,
    PCI_CFG_HEADER_TYPE = 0x0E,
    PCI_CFG_BIST    = 0x0F,
    PCI_CFG_BAR0    = 0x10,
    PCI_CFG_BAR1    = 0x14,
    PCI_CFG_BAR2    = 0x18,
    PCI_CFG_BAR3    = 0x1C,
    PCI_CFG_BAR4    = 0x20,
    PCI_CFG_BAR5    = 0x24,
    PCI_CFG_CARDBUS_CIS = 0x28,
    PCI_CFG_SUBSYS_VENDOR   = 0x2C,
    PCI_CFG_SUBSYS_ID   = 0x2E,
    PCI_CFG_ROM_ADDRESS = 0x30,
    PCI_CFG_CAP_PTR = 0x34,
    PCI_CFG_INTERRUPT_LINE  = 0x3C,
    PCI_CFG_INTERRUPT_PIN   = 0x3D,
    PCI_CFG_MIN_GNT = 0x3E,
    PCI_CFG_MAX_LAT = 0x3F,
};






typedef struct {
    const char *name;
    uint16_t vendor_id;
    uint16_t device_id;
    int (*init)(uint8_t bus, uint8_t device, uint8_t function);
} pci_driver;

extern pci_driver __start_pci_drivers[], __stop_pci_drivers[];

#define REGISTER_PCI_DRIVER(d_name, init_f, vend_id, dev_id ) \
    GCC_ATTR((section("pci_drivers"), used, aligned(8))) \
    static pci_driver __##d_name##_driver_struct = {.name=#d_name, \
        .init=init_f, .vendor_id=vend_id, .device_id = dev_id}


uint16_t get_vendor_id(uint8_t bus, uint8_t device, uint8_t function);

int check_all_buses();


pci_driver* get_pci_driver(uint16_t vendor_id,uint16_t  device_id);

uint32_t pci_config_read_bar32(uint8_t bus, uint8_t device, uint8_t function, uint8_t index);
uint64_t pci_config_read_bar64(uint8_t bus, uint8_t device, uint8_t function, uint8_t index);

bool pci_config_is_bar_mmio(uint8_t bus, uint8_t device, uint8_t function, uint8_t index);
bool pci_config_is_bar_64(uint8_t bus, uint8_t slot, uint8_t func, uint8_t index);



uintptr_t pci_map_bar(
    uint8_t bus, uint8_t device, uint8_t function,
    uint8_t index, size_t pages, uint64_t pte_flags,
    uint64_t* raw_bar_out
);
