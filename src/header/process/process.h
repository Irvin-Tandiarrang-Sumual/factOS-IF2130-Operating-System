#ifndef _PROCESS_H
#define _PROCESS_H

#include <stdint.h>
#include <stdbool.h>
#include "header/cpu/interrupt.h"
#include "header/memory/paging.h"
#include "header/filesystem/ext2.h"

#define PROCESS_COUNT_MAX              32
#define PROCESS_PAGE_FRAME_COUNT_MAX   8

#define KERNEL_RESERVED_PID            0

// CPU Eflags macro needed for Context
#define CPU_EFLAGS_BASE_FLAG           0x2
#define CPU_EFLAGS_FLAG_INTERRUPT_ENABLE 0x200

typedef enum PROCESS_STATE {
    PROCESS_STATE_READY,
    PROCESS_STATE_RUNNING,
    PROCESS_STATE_WAITING,
    PROCESS_STATE_TERMINATED
} PROCESS_STATE;

/**
 * Contain information needed for task to be able to get interrupted and resumed later
 *
 * @param cpu                         All CPU register state
 * @param eip                         CPU instruction counter to resume execution
 * @param eflags                      Flag register to load before resuming the execution
 * @param page_directory_virtual_addr CPU register CR3, containing pointer to active page directory
 */
struct Context {
    struct CPURegister cpu;
    uint32_t eip;
    uint32_t eflags;
    struct PageDirectory *page_directory_virtual_addr;
};

/**
 * Structure data containing information about a process
 *
 * @param metadata Process metadata, contain various information about process
 * @param context  Process context used for context saving & switching
 * @param memory   Memory used for the process
 */
struct ProcessControlBlock {
    struct {
        uint32_t pid;
        PROCESS_STATE state;
    } metadata;

    struct Context context;

    struct {
        void     *virtual_addr_used[PROCESS_PAGE_FRAME_COUNT_MAX];
        uint32_t page_frame_used_count;
    } memory;
};

extern struct ProcessControlBlock _process_list[PROCESS_COUNT_MAX];

/**
 * Create user process and load it to memory
 * 
 * @param request EXT2DriverRequest for reading executable
 * @return        Process ID of created process, -1 if failed
 */
int32_t process_create_user_process(struct EXT2DriverRequest request);

/**
 * Get internal process list
 * 
 * @return Process list
 */
struct ProcessControlBlock* process_get_list(void);

/**
 * Get process info by PID
 * 
 * @param pid Process ID
 * @return    Process Control Block, NULL if not found
 */
/**
 * Destroy process & free its resources
 * 
 * @param pid Process ID to destroy
 * @return    True if process found & destroyed
 */
bool process_destroy(int32_t pid);

#endif
