#include "pci.h"

#include "arch/mm.h"
#include "debug/Logger.h"
#include "drivers/drivers.h"
#include "pci_config_io.h"
#include "config.h"

#include <stddef.h>
#include <stdint.h>


struct pci_device_mapping_entry {
    uint16_t vendor_id;
    uint16_t device_id;
    char     vendor_name[20];
    char     device_name[48];
};

static const struct pci_device_mapping_entry pci_device_mappings_list[] = {
    { 0x1AF4, 0x1000, "Red Hat", "VirtIO Network"              },
    { 0x1AF4, 0x1001, "Red Hat", "VirtIO Block"                },
    { 0x1AF4, 0x1002, "Red Hat", "VirtIO Balloon"              },
    { 0x1AF4, 0x1003, "Red Hat", "VirtIO Console"              },
    { 0x1AF4, 0x1004, "Red Hat", "VirtIO SCSI"                 },
    { 0x1AF4, 0x1005, "Red Hat", "VirtIO RNG"                  },
    { 0x1AF4, 0x1009, "Red Hat", "VirtIO 9P (filesystem)"      },
    { 0x1AF4, 0x1010, "Red Hat", "VirtIO GPU"                  },
    { 0x1AF4, 0x1011, "Red Hat", "VirtIO Input"                },
    { 0x1AF4, 0x1012, "Red Hat", "VirtIO Socket (vsock)"       },
    { 0x1AF4, 0x1014, "Red Hat", "VirtIO Crypto"               },
    { 0x1AF4, 0x1041, "Red Hat", "VirtIO Network (modern)"     },
    { 0x1AF4, 0x1042, "Red Hat", "VirtIO Block (modern)"       },
    { 0x1AF4, 0x1043, "Red Hat", "VirtIO Console (modern)"     },
    { 0x1AF4, 0x1044, "Red Hat", "VirtIO RNG (modern)"         },
    { 0x1AF4, 0x1045, "Red Hat", "VirtIO Balloon (modern)"     },
    { 0x1AF4, 0x1048, "Red Hat", "VirtIO SCSI (modern)"        },
    { 0x1AF4, 0x1049, "Red Hat", "VirtIO 9P (modern)"          },
    { 0x1AF4, 0x1050, "Red Hat", "VirtIO GPU (modern)"         },
    { 0x1AF4, 0x1052, "Red Hat", "VirtIO Input (modern)"       },
    { 0x1AF4, 0x1053, "Red Hat", "VirtIO Socket (modern)"      },

    
    { 0x1B36, 0x0001, "QEMU", "PCI-PCI Bridge"                 },
    { 0x1B36, 0x0002, "QEMU", "PCI Serial"                     },
    { 0x1B36, 0x0003, "QEMU", "PCI Serial (2x)"                },
    { 0x1B36, 0x0004, "QEMU", "PCI Serial (4x)"                },
    { 0x1B36, 0x0005, "QEMU", "PCI Test"                       },
    { 0x1B36, 0x0006, "QEMU", "PCI Rocker Switch"              },
    { 0x1B36, 0x0007, "QEMU", "PCI xHCI USB 3.0"               },
    { 0x1B36, 0x0008, "QEMU", "PCIe Host"                      },
    { 0x1B36, 0x0009, "QEMU", "PCIe-PCI Bridge"                },
    { 0x1B36, 0x000A, "QEMU", "PCIe Graphics"                  },
    { 0x1B36, 0x000B, "QEMU", "PCIe Root Port"                 },
    { 0x1B36, 0x000D, "QEMU", "PCI IVSHMEM"                    },
    { 0x1B36, 0x000E, "QEMU", "NVMe"                           },
    { 0x1B36, 0x000F, "QEMU", "PVPANIC"                        },
    { 0x1B36, 0x0010, "QEMU", "PCIe GPEx Root Port"            },

    
    { 0x8086, 0x1237, "Intel", "440FX PCI-Host (PIIX)"         },
    { 0x8086, 0x7000, "Intel", "PIIX3 ISA Bridge"              },
    { 0x8086, 0x7010, "Intel", "PIIX3 IDE"                     },
    { 0x8086, 0x7020, "Intel", "PIIX3 USB 1.1 (UHCI)"          },
    { 0x8086, 0x7113, "Intel", "PIIX4 ACPI / Power Mgmt"       },
    { 0x8086, 0x29C0, "Intel", "Q35 Host Bridge (MCH)"         },
    { 0x8086, 0x2918, "Intel", "ICH9 LPC Bridge"               },
    { 0x8086, 0x2922, "Intel", "ICH9 AHCI SATA"                },
    { 0x8086, 0x2930, "Intel", "ICH9 SMBus"                    },
    { 0x8086, 0x2934, "Intel", "ICH9 EHCI USB 2.0 (port 1)"   },
    { 0x8086, 0x293A, "Intel", "ICH9 EHCI USB 2.0 (port 2)"   },
    { 0x8086, 0x293E, "Intel", "ICH9 HD Audio"                 },
    { 0x8086, 0x2415, "Intel", "ICH AC97 Audio"                },
    { 0x8086, 0x100E, "Intel", "82540EM Gigabit NIC (e1000)"   },
    { 0x8086, 0x10D3, "Intel", "82574L Gigabit NIC (e1000e)"   },
    { 0x8086, 0x282A, "Intel", "SATA RST RAID Ctrl"            },
    { 0x8086, 0x8A03, "Intel", "Pwr/Thermal Ctrl"              },
    { 0x8086, 0x8A12, "Intel", "IceLake Host Bridge"           },
    { 0x8086, 0x8A13, "Intel", "Thunderbolt USB Ctrl"          },
    { 0x8086, 0x8A17, "Intel", "Thunderbolt NHI"               },
    { 0x8086, 0x8A1D, "Intel", "Thunderbolt Root Port #0"      },
    { 0x8086, 0x8A1F, "Intel", "Thunderbolt Root Port #1"      },
    { 0x8086, 0x8A52, "Intel", "Iris Plus Graphics G7"              },
    { 0x8086, 0x1916, "Intel", "Skylake-U GT2 [HD Graphics 520] "              },




    { 0x10EC, 0x525A, "Realtek", "RTS525A Card Reader"         },



    
    { 0x144D, 0xA808, "Samsung", "NVMe SM981/PM981/PM983"      },


    
    { 0x1234, 0x1111, "Technical Corp", "QEMU Standard VGA"    },

    
    
    { 0x15AD, 0x0405, "VMware", "SVGA II (Display)"            },
    { 0x15AD, 0x0740, "VMware", "VMCI"                         },
    { 0x15AD, 0x0770, "VMware", "USB 2.0 EHCI"                 },
    { 0x15AD, 0x0774, "VMware", "USB 3.0 xHCI"                 },
    { 0x15AD, 0x07A0, "VMware", "PCIe Root Port"               },
    { 0x15AD, 0x07B0, "VMware", "VMXNET3 NIC"                  },
    { 0x15AD, 0x07C0, "VMware", "PVSCSI"                       },
    { 0x15AD, 0x07E0, "VMware", "SATA AHCI"                    },
    { 0x15AD, 0x0801, "VMware", "VM Interface (backdoor)"      },
    { 0x15AD, 0x1977, "VMware", "HD Audio"                     },

    
    { 0x80EE, 0xBEEF, "VirtualBox", "VGA"                      },
    { 0x80EE, 0xCAFE, "VirtualBox", "VMMDev (Guest Service)"   },

    
    { 0x1414, 0x5353, "Microsoft", "Hyper-V VMBus"             },
    { 0x1414, 0x0001, "Microsoft", "Hyper-V Virtual IDE"       },
    { 0x1414, 0x0002, "Microsoft", "Hyper-V Synthetic SCSI"    },
    { 0x1414, 0x0003, "Microsoft", "Hyper-V Synthetic NIC"     },
    { 0x1414, 0x0004, "Microsoft", "Hyper-V Video (Basic)"     },
    { 0x1414, 0x0006, "Microsoft", "Hyper-V Keyboard"          },
    { 0x1414, 0x0009, "Microsoft", "Hyper-V NVMe"              },

    
    { 0x0000, 0x0000, "unknown", "unknown" }
};

const struct pci_device_mapping_entry* pci_device_lookup(uint16_t vendor_id, uint16_t device_id) {
    for (
        size_t i = 0;
        i < (sizeof(pci_device_mappings_list) / sizeof(pci_device_mappings_list[0])-1);
        i++
    ) {
        if (
            pci_device_mappings_list[i].vendor_id == vendor_id &&
            pci_device_mappings_list[i].device_id == device_id
        ) {
            return &pci_device_mappings_list[i];
        }
    }
    return &pci_device_mappings_list[sizeof(pci_device_mappings_list) / sizeof(pci_device_mappings_list[0])];
}


uint16_t get_vendor_id(uint8_t bus, uint8_t device, uint8_t function) {
    return pci_config_read16(bus, device, function, PCI_CFG_VENDOR_ID);
}

uint16_t get_device_id(uint8_t bus, uint8_t device, uint8_t function) {
    return pci_config_read16(bus, device, function, PCI_CFG_DEVICE_ID);
}

uint8_t get_header_type(uint8_t bus, uint8_t device, uint8_t function) {
    uint16_t value = pci_config_read16(bus, device, function, PCI_CFG_HEADER_TYPE);
    return (uint8_t)(value & 0x00FF);
}

void check_function(uint8_t bus, uint8_t device, uint8_t function) {
}


uint32_t pci_config_read_bar32(uint8_t bus, uint8_t slot, uint8_t func, uint8_t index) {
    pci_config_read32(bus, slot, func, PCI_CFG_BAR0 + index * PCI_CFG_BAR_SIZE);
}

uint64_t pci_config_read_bar64(uint8_t bus, uint8_t slot, uint8_t func, uint8_t index)
{
    uint16_t offset = PCI_CFG_BAR0 + index * PCI_CFG_BAR_SIZE;

    uint32_t lower = pci_config_read32(bus, slot, func, offset);
    uint32_t upper = pci_config_read32(bus, slot, func, offset + 4);

    return ((uint64_t)upper << 32) | lower;
}

bool pci_config_is_bar_mmio(uint8_t bus, uint8_t slot, uint8_t func, uint8_t index) {
    return PCI_CFG_BAR_IS_MMIO(pci_config_read32(bus, slot, func, PCI_CFG_BAR0 + index * PCI_CFG_BAR_SIZE));
}

bool pci_config_is_bar_64(uint8_t bus, uint8_t slot, uint8_t func, uint8_t index) {
    return PCI_CFG_BAR_IS_64(pci_config_read32(bus, slot, func, PCI_CFG_BAR0 + index * PCI_CFG_BAR_SIZE));
}

void check_device(uint8_t bus, uint8_t device) {
    uint8_t function = 0;

    uint16_t vendor_id = get_vendor_id(bus, device, function);
    if (vendor_id == 0xFFFF) return;

    uint16_t device_id = get_device_id(bus, device, function);

#if PCI_DEBUG
    const struct pci_device_mapping_entry* devinfo =
        pci_device_lookup(vendor_id, device_id);

    Sys_Debug("(%u:%u.%u) vendor_id=%04x (%s) dev_id=%04x (%s)\n",
        (uint32_t)bus, (uint32_t)device, (uint32_t)function,
        (uint32_t)vendor_id,
        devinfo ? devinfo->vendor_name : "unknown",
        (uint32_t)device_id,
        devinfo ? devinfo->device_name : "unknown");
#endif

    pci_driver* driver = get_pci_driver(vendor_id, device_id);
    if (driver) {
#if (LINUX_LOG_LARP)
        int ret = driver->init(bus, device, function);

        if (ret == DRIVER_DONE) {
            Sys_Success("Started %s (%02x:%02x.%u).\n",
                        driver->name, bus, device, function);
        } else if (ret == DRIVER_FINISHED) {
            Sys_Success("Finished %s (%02x:%02x.%u).\n",
                        driver->name, bus, device, function);
        } else {
            Sys_Error("Failed to start %s (%02x:%02x.%u) (err %d).\n",
                      driver->name, bus, device, function, ret);
        }
#else
        Sys_Info("calling driver %s for (%02x:%02x.%u)\n",
                 driver->name, bus, device, function);
        driver->init(bus, device, function);
#endif
    }


    
    uint8_t header_type = get_header_type(bus, device, function);
    if ((header_type & 0x80) == 0)
        return;

    
    for (function = 1; function < 8; function++) {
        uint16_t v_id = get_vendor_id(bus, device, function);
        if (v_id == 0xFFFF)
            continue;

        uint16_t d_id = get_device_id(bus, device, function);

#if PCI_DEBUG
        const struct pci_device_mapping_entry* devinfo =
            pci_device_lookup(v_id, d_id);

        Sys_Debug("(%u:%u.%u) vendor_id=%04x (%s) dev_id=%04x (%s)\n",
            (uint32_t)bus, (uint32_t)device, (uint32_t)function,
            (uint32_t)v_id,
            devinfo ? devinfo->vendor_name : "unknown",
            (uint32_t)d_id,
            devinfo ? devinfo->device_name : "unknown"
        );
#endif

        pci_driver* driver = get_pci_driver(v_id, d_id);
        if (driver) {
#if (LINUX_LOG_LARP)
                int ret = driver->init(bus, device, function);
        
                if (ret == DRIVER_DONE) {
                    Sys_Success("Started %s (%02x:%02x.%u).\n",
                                driver->name, bus, device, function);
                } else if (ret == DRIVER_FINISHED) {
                    Sys_Success("Finished %s (%02x:%02x.%u).\n",
                                driver->name, bus, device, function);
                } else {
                    Sys_Error("Failed to start %s (%02x:%02x.%u) (err %d).\n",
                                driver->name, bus, device, function, ret);
                }
#else
                Sys_Info("calling driver %s for (%02x:%02x.%u)\n",
                            driver->name, bus, device, function);
                driver->init(bus, device, function);
#endif
            }
    }
}


int check_all_buses() {
    uint16_t bus;
    uint8_t device;
    
    for (bus = 0; bus < 256; bus++) {
        for (device = 0; device < 32; device++) {
            check_device(bus, device);
        }
    }
    return DRIVER_FINISHED;
}
REGISTER_DRIVER_DEV(pci_enum, check_all_buses);

pci_driver* get_pci_driver(uint16_t vendor_id, uint16_t device_id){
    for(pci_driver* driver = __start_pci_drivers; 
        driver < __stop_pci_drivers; driver++) {

        if(driver->vendor_id == vendor_id  
            && driver->device_id == device_id ) {

            return driver;
        }
    }
    return NULL;
}

uintptr_t pci_map_bar(
    uint8_t bus, uint8_t device, uint8_t function,
    uint8_t index, size_t pages, uint64_t pte_flags,
    uint64_t* raw_bar_out
) {
    if (!pci_config_is_bar_mmio(bus, device, function, index)) return 0;

    uint64_t phys = pci_config_is_bar_64(bus, device, function, index)
        ? pci_config_read_bar64(bus, device, function, index)
        : pci_config_read_bar32(bus, device, function, index);
    phys = phys & PCI_CFG_BAR_MMIO_ADDRMASK;

    if (!phys) return 0;

    uintptr_t va = kvma_alloc(pages);
    map_4k_pages(PHYS_2_HHDM(kernel_pagedir_phys), va, phys, pages, pte_flags);

    if (raw_bar_out)
        *raw_bar_out = phys;
    return va;
}