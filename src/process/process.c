#include "header/process/process.h"
#include "header/memory/paging.h"
#include "header/stdlib/string.h"
#include "header/cpu/gdt.h"

struct ProcessControlBlock _process_list[PROCESS_COUNT_MAX];

int32_t process_create_user_process(struct EXT2DriverRequest request) {
    int32_t ret_pid = -1;
    struct ProcessControlBlock *pcb = NULL;
    int pcb_idx = -1;

    // 1. Find free PCB slot
    for (int i = 0; i < PROCESS_COUNT_MAX; i++) {
        if (_process_list[i].metadata.pid == 0) {
            pcb_idx = i;
            pcb = &_process_list[i];
            break;
        }
    }
    if (pcb_idx == -1) return -1; // No free slot

    // 2. Create new page directory
    struct PageDirectory *pd = paging_create_new_page_directory();
    if (pd == NULL) return -1;

    // 3. Switch to new page directory (save old one)
    struct PageDirectory *prev_pd = paging_get_current_page_directory_addr();
    paging_use_page_directory(pd);

    // 4. Allocate & Load Executable at 0x0
    if (!paging_allocate_user_page_frame(pd, (void*)0)) {
        goto cleanup;
    }
    pcb->memory.virtual_addr_used[0] = (void*)0;
    pcb->memory.page_frame_used_count = 1;

    // Load executable from filesystem
    if (read(request) != 0) {
        goto cleanup;
    }

    // 5. Allocate Stack at top of user space
    // 0xC0000000 is kernel start
    // Last user page starts at 0xC0000000 - 4MB = 0xBFC00000
    void *stack_base = (void*)0xBFC00000;
    if (!paging_allocate_user_page_frame(pd, stack_base)) {
        goto cleanup;
    }
    pcb->memory.virtual_addr_used[1] = stack_base;
    pcb->memory.page_frame_used_count++;

    // 6. Initialize Context
    pcb->context.page_directory_virtual_addr = pd;
    
    // Set segment registers to user data segment with RPL 3
    pcb->context.cpu.segment.ds = GDT_USER_DATA_SEGMENT_SELECTOR | 3;
    pcb->context.cpu.segment.es = GDT_USER_DATA_SEGMENT_SELECTOR | 3;
    pcb->context.cpu.segment.fs = GDT_USER_DATA_SEGMENT_SELECTOR | 3;
    pcb->context.cpu.segment.gs = GDT_USER_DATA_SEGMENT_SELECTOR | 3;

    // Set stack pointer to top of allocated stack
    // 0xBFC00000 + 4MB = 0xC0000000
    // Safe stack top: 0xC0000000 - 4
    pcb->context.cpu.stack.esp = 0xC0000000 - 4;
    pcb->context.cpu.stack.ebp = 0xC0000000 - 4;

    // Set instruction pointer and flags
    pcb->context.eip = 0; // Program loaded at 0x0
    pcb->context.eflags = CPU_EFLAGS_BASE_FLAG | CPU_EFLAGS_FLAG_INTERRUPT_ENABLE;

    // 7. Set metadata
    ret_pid = pcb_idx + 1; // PID starts from 1
    pcb->metadata.pid = ret_pid;
    pcb->metadata.state = PROCESS_STATE_READY;

    // Restore previous page directory
    paging_use_page_directory(prev_pd);
    return ret_pid;

cleanup:
    // Cleanup on failure
    paging_use_page_directory(prev_pd);
    paging_free_page_directory(pd);
    memset(pcb, 0, sizeof(struct ProcessControlBlock));
    return -1;
}

struct ProcessControlBlock* process_get_list(void) {
    return _process_list;
}
