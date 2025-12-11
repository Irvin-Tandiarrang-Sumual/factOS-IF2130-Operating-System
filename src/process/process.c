#include "header/process/process.h"
#include "header/memory/paging.h"
#include "header/stdlib/string.h"
#include "header/cpu/gdt.h"

struct ProcessControlBlock _process_list[PROCESS_COUNT_MAX];

int32_t process_create_user_process(struct EXT2DriverRequest request) {
    int32_t ret_pid = -1;
    struct ProcessControlBlock *pcb = NULL;
    int pcb_idx = -1;

    // 1. Find slot
    for (int i = 0; i < PROCESS_COUNT_MAX; i++) {
        if (_process_list[i].metadata.pid == 0) {
            pcb_idx = i;
            pcb = &_process_list[i];
            break;
        }
    }
    if (pcb_idx == -1) return -1;

    // 2. Create Page Directory
    struct PageDirectory *pd = paging_create_new_page_directory();
    if (pd == NULL) return -1;

    // 3. Switch Page Directory (Save old one)
    struct PageDirectory *prev_pd = paging_get_current_page_directory_addr();
    paging_use_page_directory(pd);

    // 4. Allocate & Load Executable at 0x0
    // Try to allocate page(s). Assuming single 4MB page for code enough?
    // Using 0x0
    if (!paging_allocate_user_page_frame(pd, (void*)0)) {
        goto cleanup;
    }
    pcb->memory.virtual_addr_used[0] = (void*)0;
    pcb->memory.page_frame_used_count = 1;

    // Load executable
    if (read(request) != 0) {
        goto cleanup;
    }

    // 5. Allocate Stack at Top of User Space
    // 0xC0000000 is kernel start.
    // Last user page starts at 0xC0000000 - 4MB = 0xBFC00000
    void *stack_base = (void*)0xBFC00000;
    if (!paging_allocate_user_page_frame(pd, stack_base)) {
        goto cleanup;
    }
    pcb->memory.virtual_addr_used[1] = stack_base;
    pcb->memory.page_frame_used_count++;

    // 6. Init Context
    pcb->context.page_directory_virtual_addr = pd;
    
    // Segments: User Data (RPL 3)
    pcb->context.cpu.segment.ds = GDT_USER_DATA_SEGMENT_SELECTOR | 3;
    pcb->context.cpu.segment.es = GDT_USER_DATA_SEGMENT_SELECTOR | 3;
    pcb->context.cpu.segment.fs = GDT_USER_DATA_SEGMENT_SELECTOR | 3;
    pcb->context.cpu.segment.gs = GDT_USER_DATA_SEGMENT_SELECTOR | 3;

    // Stack: Point to top of allocated stack page
    // 0xBFC00000 + 4MB = 0xC0000000.
    // Safe stack top: 0xC0000000 - 4
    pcb->context.cpu.stack.esp = 0xC0000000 - 4;
    pcb->context.cpu.stack.ebp = 0xC0000000 - 4;

    // EIP / EFLAGS
    pcb->context.eip = 0; // Loaded at 0x0
    pcb->context.eflags = CPU_EFLAGS_BASE_FLAG | CPU_EFLAGS_FLAG_INTERRUPT_ENABLE;

    // 7. Metadata
    ret_pid = pcb_idx + 1;
    pcb->metadata.pid = ret_pid;
    pcb->metadata.state = PROCESS_STATE_READY;

    // Restore PD
    paging_use_page_directory(prev_pd);
    return ret_pid;

cleanup:
    paging_use_page_directory(prev_pd);
    paging_free_page_directory(pd);
    // Reset PCB memory usage tracking?
    // Since we failed, we should probably clean up used pages manually if `paging_free_page_directory` doesn't do it fully?
    // `paging_free_page_directory` iterates entries and frees user pages.
    // So it should handle allocated pages if we added them to the directory properly.
    // Just reset the PCB struct to be clean.
    memset(pcb, 0, sizeof(struct ProcessControlBlock));
    return -1;
}

struct ProcessControlBlock* process_get_list(void) {
    return _process_list;
}

struct ProcessControlBlock* process_get_process(int32_t pid) {
    if (pid <= 0) return NULL;
    for (int i=0; i<PROCESS_COUNT_MAX; i++) {
        if (_process_list[i].metadata.pid == (uint32_t)pid) return &_process_list[i];
    }
    return NULL;
}

bool process_destroy(int32_t pid) {
    if (pid <= 0) return false;
    struct ProcessControlBlock *pcb = process_get_process(pid);
    if (pcb == NULL) return false;
    
    // Check state? 
    if (pcb->metadata.state == PROCESS_STATE_TERMINATED) return false;

    // Free resources
    // Destroy page directory
    paging_free_page_directory(pcb->context.page_directory_virtual_addr);

    // Mark as terminated & unused? 
    // If I set state TERMINATED, I should also set pid=0 to reuse slot?
    // prompt says "PID 0 is reserved".
    // "Deklarasi... PCB _process_list...".
    // reuse:
    pcb->metadata.state = PROCESS_STATE_TERMINATED;
    pcb->metadata.pid = 0; // Mark free
    
    return true;
}
