#include "header/scheduler/scheduler.h"
#include "header/cpu/portio.h"
#include "header/driver/keyboard.h"
#include "header/memory/paging.h"

// Defined in interrupt.c
void activate_timer_interrupt(void); 

static struct ProcessControlBlock *process_current_running_pcb;
static uint32_t cpu_timestamp = 0;

void scheduler_init(void) {
    activate_timer_interrupt();
    process_current_running_pcb = &_process_list[0];
    cpu_timestamp = 0;
}

void scheduler_activate_timer_interrupt(void) {
    // Forward to interrupt.c implementation
    activate_timer_interrupt();
}

/**
 * Update system timer (called by ISR)
 */
void scheduler_timer_tick(void) {
    cpu_timestamp++;
}

uint32_t scheduler_get_system_time(void) {
    return cpu_timestamp;
}

void scheduler_save_context_to_current_running_pcb(struct Context ctx) {
    if (process_current_running_pcb == NULL) return;
    
    // Copy context
    // memcpy(&process_current_running_pcb->context, &ctx, sizeof(struct Context));
    // Since we don't include string.h here (or need to), manual copy or use struct assignment
    process_current_running_pcb->context = ctx;
}

void scheduler_switch_to_next_process(void) {
    struct ProcessControlBlock *next_pcb = NULL;
    int current_idx = -1;

    // Find current index
    for (int i = 0; i < PROCESS_COUNT_MAX; i++) {
        if (&_process_list[i] == process_current_running_pcb) {
            current_idx = i;
            break;
        }
    }

    if (current_idx == -1) current_idx = 0;

    // Round Robin
    for (int i = 1; i <= PROCESS_COUNT_MAX; i++) {
        int idx = (current_idx + i) % PROCESS_COUNT_MAX;
        if (_process_list[idx].metadata.state != PROCESS_STATE_TERMINATED && _process_list[idx].metadata.pid != 0) {
            next_pcb = &_process_list[idx];
            break;
        }
    }

    if (next_pcb == NULL) return; // Should not happen if at least one process exists

    process_current_running_pcb = next_pcb;
    process_context_switch(next_pcb->context);
}

int32_t process_get_current_process_pid(void) {
    return process_current_running_pcb->metadata.pid;
}
