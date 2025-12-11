#ifndef _PROCESS_H
#define _PROCESS_H

#include <stdint.h>
#include <stdbool.h>
#include "header/cpu/interrupt.h"
#include "header/memory/paging.h"
#include "header/filesystem/ext2.h"

#define PROCESS_COUNT_MAX 16
#define PROCESS_PAGE_FRAME_COUNT_MAX 8

// CPU EFLAGS register flags for context initialization
#define CPU_EFLAGS_BASE_FLAG 0x2
#define CPU_EFLAGS_FLAG_CARRY 0x1
#define CPU_EFLAGS_FLAG_PARITY 0x4
#define CPU_EFLAGS_FLAG_AUX_CARRY 0x10
#define CPU_EFLAGS_FLAG_ZERO 0x40
#define CPU_EFLAGS_FLAG_SIGN 0x80
#define CPU_EFLAGS_FLAG_TRAP 0x100
#define CPU_EFLAGS_FLAG_INTERRUPT_ENABLE 0x200
#define CPU_EFLAGS_FLAG_DIRECTION 0x400
#define CPU_EFLAGS_FLAG_OVERFLOW 0x800

/**
 * Process State enumeration
 */
typedef enum PROCESS_STATE {
    PROCESS_STATE_READY,
    PROCESS_STATE_RUNNING,
    PROCESS_STATE_BLOCKED,
    PROCESS_STATE_TERMINATED
} PROCESS_STATE;

/**
 * Process Context - contains all information needed for context switching
 * 
 * @param cpu                         All CPU register state
 * @param eip                         Instruction pointer to resume execution
 * @param eflags                      CPU flags register
 * @param page_directory_virtual_addr Pointer to process page directory
 */
struct Context {
    struct CPURegister cpu;
    uint32_t eip;
    uint32_t eflags;
    struct PageDirectory *page_directory_virtual_addr;
};

/**
 * Process Control Block - represents a single process
 * 
 * @param metadata Process metadata (PID, state)
 * @param context  Process context for context switching
 * @param memory   Memory allocation tracking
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

// Global process list
extern struct ProcessControlBlock _process_list[PROCESS_COUNT_MAX];

/**
 * Create a new user process from an executable file
 * 
 * @param request EXT2 driver request containing executable file info
 * @return        Process ID (PID) if successful, -1 if failed
 */
int32_t process_create_user_process(struct EXT2DriverRequest request);

/**
 * Get process list
 * 
 * @return Pointer to process list array
 */
struct ProcessControlBlock* process_get_list(void);

#endif
