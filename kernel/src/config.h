#pragma once


#define POS_DEBUG_LOGS 0
#define PCI_DEBUG 1
#define INITRD_DEBUG 1
#define SCHEDULER_PROC_LIST_DEBUG 0
#define SCHEDULER_TICK_SERIAL_DEBUG 0

#define DISABLE_LOGGER_KTHREAD 1
#define DISABLE_REAPER_KTHREAD 0
#define DISABLE_MAPPINGS_DUMP 1

#define EXECUTABLE_DEBUG 0
#define ELF_DEBUG 0
#define FORK_DEBUG 1
#define EXEC_DEBUG 1


#define LINUX_LOG_LARP 1


#define SYSCALL_DEBUG 0//1+ = raw args,2= specific syscall logs

#define PIC_DISABLE_APIC 0