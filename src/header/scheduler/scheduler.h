#ifndef _SCHEDULER_H
#define _SCHEDULER_H

#include "header/process/process.h"

/**
 * Initialize scheduler engine
 */
void scheduler_init(void);

/**
 * Activate timer interrupt handling
 */
void scheduler_activate_timer_interrupt(void);

void scheduler_timer_tick(void);

uint32_t scheduler_get_system_time(void);

/**
 * Save current context control block
 * 
 * @param ctx Context to be saved
 */
void scheduler_save_context_to_current_running_pcb(struct Context ctx);

/**
 * Switch to next process based on Round Robin algorithm
 */
void scheduler_switch_to_next_process(void);

/**
 * Get current running process PID
 * @return Current PID
 */
int32_t process_get_current_process_pid(void);

/* --- Context Switching --- */

/**
 * Switch context to another process
 * 
 * @param ctx Context target to switch into
 */
void __attribute__((noreturn)) process_context_switch(struct Context ctx);

#endif
