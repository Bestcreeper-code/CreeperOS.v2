#pragma once
#include "debug/Logger.h"
#include "defines/compiler_defs.h"

typedef struct {
    const char *name;
    int (*init)(void);
} init_driver_t;

typedef enum {
    DRIVER_DONE = 0,
    DRIVER_FINISHED = 1,
    DRIVER_ERR = -1
} driver_status_t;



#define REGISTER_DRIVER_PHASE(d_name, init_f, phase) \
    GCC_ATTR((section(#phase "_drivers"), used)) \
    static init_driver_t __##d_name##_driver_struct = {.name=#d_name, .init=init_f}


#define REGISTER_DRIVER_CORE(d_name, init_f) REGISTER_DRIVER_PHASE(d_name, init_f, core)
#define REGISTER_DRIVER_DEV(d_name, init_f) REGISTER_DRIVER_PHASE(d_name, init_f, dev)
#define REGISTER_DRIVER_PRE_FS(d_name, init_f) REGISTER_DRIVER_PHASE(d_name, init_f, pre_fs)
#define REGISTER_DRIVER_FS(d_name, init_f) REGISTER_DRIVER_PHASE(d_name, init_f, fs)
#define REGISTER_DRIVER_LATE(d_name, init_f) REGISTER_DRIVER_PHASE(d_name, init_f, late)


extern init_driver_t __start_core_drivers[], __stop_core_drivers[];
extern init_driver_t __start_dev_drivers[], __stop_dev_drivers[];
extern init_driver_t __start_pre_fs_drivers[], __stop_pre_fs_drivers[];
extern init_driver_t __start_fs_drivers[], __stop_fs_drivers[];
extern init_driver_t __start_late_drivers[], __stop_late_drivers[];


int init_drivers(init_driver_t *start, init_driver_t *stop);

static inline void run_init_stage(
    const char* nonlinux_name, const char* linux_name,
    const char* linux_target, init_driver_t* start,
    init_driver_t* stop) {
#if (LINUX_LOG_LARP)
    Sys_Info("Starting %s...\n", linux_name);
    init_drivers(start, stop);
    Sys_Success("Reached target %s.\n", linux_target);
#else
    Sys_Info("initing %s\n", nonlinux_name);
    init_drivers(start, stop);
    Sys_Success("inited %s\n", nonlinux_name);
#endif
}

static inline void core_init() {
    run_init_stage("core drivers", "Core Drivers", "Basic System",
                   __start_core_drivers, __stop_core_drivers);
}

static inline void dev_init() {
    run_init_stage("dev drivers", "Device Drivers", "Local Devices",
                   __start_dev_drivers, __stop_dev_drivers);
}

static inline void rootfs_init() {
    run_init_stage("root fs drivers", "Virtual File Systems", "Root File System",
                   __start_pre_fs_drivers, __stop_pre_fs_drivers);
}



static inline void fs_init() {
    run_init_stage("fs drivers", "File Systems", "Local File Systems",
                   __start_fs_drivers, __stop_fs_drivers);
}

static inline void late_init() {
    run_init_stage("late drivers", "Late Services", "Multi-User System",
                   __start_late_drivers, __stop_late_drivers);
}