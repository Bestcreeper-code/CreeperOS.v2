#include "drivers.h"
#include "debug/Logger.h"


extern init_driver_t __start_core_drivers[], __stop_core_drivers[];
extern init_driver_t __start_dev_drivers[], __stop_dev_drivers[];
extern init_driver_t __start_fs_drivers[], __stop_fs_drivers[];
extern init_driver_t __start_late_drivers[], __stop_late_drivers[];


#if (LINUX_LOG_LARP)


int init_drivers(init_driver_t *start, init_driver_t *stop) {
    for (init_driver_t *drv = start; drv < stop; drv++) {
        Sys_Info("Starting %s...\n", drv->name);

        int ret = drv->init();

        if (ret == DRIVER_DONE) {
            Sys_Success("Started %s.\n", drv->name);
        } else if (ret == DRIVER_FINISHED) {
            Sys_Success("Finished %s.\n", drv->name);
        } else {
            Sys_Error("Failed to start %s (err %d).\n", drv->name, ret);
        }
    }
    return 0;
}

#else

int init_drivers(init_driver_t *start, init_driver_t *stop) {
    for (init_driver_t *drv = start; drv < stop; drv++) {
        Sys_Info("INITING %s\n", drv->name);
        drv->init();
    }
    
    return 0;
}

#endif