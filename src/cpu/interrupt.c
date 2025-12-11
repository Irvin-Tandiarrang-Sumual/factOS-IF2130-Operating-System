#include "header/cpu/interrupt.h"
#include "header/text/framebuffer.h"
#include "header/cpu/portio.h"
#include "header/driver/keyboard.h"
#include <stdint.h>
#include "header/cpu/gdt.h"
#include "header/filesystem/ext2.h"
#include "header/scheduler/scheduler.h"
#include "header/memory/paging.h"

struct TSSEntry _interrupt_tss_entry = {
    .ss0  = GDT_KERNEL_DATA_SEGMENT_SELECTOR,
};

void io_wait(void) {
    out(0x80, 0);
}

void pic_ack(uint8_t irq) {
    if (irq >= 8) out(PIC2_COMMAND, PIC_ACK);
    out(PIC1_COMMAND, PIC_ACK);
}

void pic_remap(void) {
    // Starts the initialization sequence in cascade mode
    out(PIC1_COMMAND, ICW1_INIT | ICW1_ICW4); 
    io_wait();
    out(PIC2_COMMAND, ICW1_INIT | ICW1_ICW4);
    io_wait();
    out(PIC1_DATA, PIC1_OFFSET); // ICW2: Master PIC vector offset
    io_wait();
    out(PIC2_DATA, PIC2_OFFSET); // ICW2: Slave PIC vector offset
    io_wait();
    out(PIC1_DATA, 0b0100); // ICW3: tell Master PIC, slave PIC at IRQ2 (0000 0100)
    io_wait();
    out(PIC2_DATA, 0b0010); // ICW3: tell Slave PIC its cascade identity (0000 0010)
    io_wait();

    out(PIC1_DATA, ICW4_8086);
    io_wait();
    out(PIC2_DATA, ICW4_8086);
    io_wait();

    // Disable all interrupts
    out(PIC1_DATA, PIC_DISABLE_ALL_MASK);
    out(PIC2_DATA, PIC_DISABLE_ALL_MASK);
}

void puts(const char *s, uint8_t fg, uint8_t bg);

static void debug_print_interrupt(uint8_t int_no) {
    static const char HEX[] = "0123456789ABCDEF";
    char buf[16];

    buf[0] = 'I';
    buf[1] = 'N';
    buf[2] = 'T';
    buf[3] = ' ';
    buf[4] = '0';
    buf[5] = 'x';
    buf[6] = HEX[(int_no >> 4) & 0xF];
    buf[7] = HEX[int_no & 0xF];
    buf[8] = '\n';
    buf[9] = '\0';

    puts(buf, 0x0F, 0x00);
}

void main_interrupt_handler(struct InterruptFrame *frame){
    switch (frame->int_number) {
        case PIC1_OFFSET + IRQ_TIMER: {
            pic_ack(IRQ_TIMER);
            
            struct Context ctx = {
                .cpu = frame->cpu,
                .eip = frame->int_stack.eip,
                .eflags = frame->int_stack.eflags,
                .page_directory_virtual_addr = paging_get_current_page_directory_addr()
            };

            // Access Ring 3 ESP at offset 16 from start of int_stack
            // (error_code(4) + eip(4) + cs(4) + eflags(4) = 16)
            uint8_t *isf_base = (uint8_t*)frame + sizeof(struct CPURegister) + sizeof(uint32_t);
            ctx.cpu.stack.esp = *((uint32_t*)(isf_base + 16));

            scheduler_timer_tick();
            scheduler_save_context_to_current_running_pcb(ctx);
            scheduler_switch_to_next_process();
            break;
        }
            
        case PIC1_OFFSET + IRQ_KEYBOARD:
            keyboard_isr();
            pic_ack(IRQ_KEYBOARD);
            break;

 
        case 0x30:  
            syscall(*frame);
            break;

        default:
            framebuffer_clear();
            puts("Unhandled interrupt: ", 0x0F, 0x00);
            debug_print_interrupt(frame->int_number);

            while (1) {
                __asm__ volatile("hlt");
            }
            break;
    }
}

void activate_keyboard_interrupt(void) {
    out(PIC1_DATA, in(PIC1_DATA) & ~(1 << IRQ_KEYBOARD));
}

void activate_timer_interrupt(void) {
    __asm__ volatile("cli");
    // Setup PIT channel 0 for 100 Hz? Prompt doesn't specify.
    // Using default rate (18.2 Hz) simply by unmasking.
    out(PIC1_DATA, in(PIC1_DATA) & ~(1 << IRQ_TIMER));
    __asm__ volatile("sti");
}

static uint8_t k_cursor_row = 0;
static uint8_t k_cursor_col = 0;

void puts(const char *s, uint8_t fg, uint8_t bg) {
    while (*s) {
        char c = *s++;

        if (c == '\n') {
            k_cursor_row++;
            k_cursor_col = 0;
        }
        else if (c == '\b') {
            if (k_cursor_col > 0) {
                k_cursor_col--;
            } else if (k_cursor_row > 0) {
                k_cursor_row--;
                k_cursor_col = FRAMEBUFFER_COLS - 1;
            }
            // framebuffer_write(k_cursor_row, k_cursor_col, ' ', fg, bg);
        }
        else {
            framebuffer_write(k_cursor_row, k_cursor_col, c, fg, bg);
            k_cursor_col++;

            if (k_cursor_col >= FRAMEBUFFER_COLS) {
                k_cursor_col = 0;
                k_cursor_row++;
            }
        }

        if (k_cursor_row >= FRAMEBUFFER_ROWS) {
            framebuffer_clear();
            k_cursor_row = 0;
            k_cursor_col = 0;
        }
    }

    framebuffer_set_cursor(k_cursor_row, k_cursor_col);
}

void set_tss_kernel_current_stack(void) {
    uint32_t stack_ptr;
    // Reading base stack frame instead esp
    __asm__ volatile ("mov %%ebp, %0": "=r"(stack_ptr) : /* <Empty> */);
    // Add 8 because 4 for ret address and other 4 is for stack_ptr variable
    _interrupt_tss_entry.esp0 = stack_ptr + 8; 
}

void syscall(struct InterruptFrame frame) {
    uint32_t eax = frame.cpu.general.eax;
    uint32_t ebx = frame.cpu.general.ebx;
    uint32_t ecx = frame.cpu.general.ecx;
    uint32_t edx = frame.cpu.general.edx;

    switch (eax) {
        // EXT2 read file
        case 0: {
            struct EXT2DriverRequest *req = (struct EXT2DriverRequest*) ebx;
            int8_t res = read(*req);
            *((int32_t*) ecx) = (int32_t) res;
            break;
        }

        // EXT2 write
        case 1: {
            struct EXT2DriverRequest *req = (struct EXT2DriverRequest*) ebx;
            int8_t res = write(req);
            *((int32_t*) ecx) = (int32_t) res;
            break;
        }

        // EXT2 delete
        case 2: {
            struct EXT2DriverRequest *req = (struct EXT2DriverRequest*) ebx;
            int8_t res = delete(*req);
            *((int32_t*) ecx) = (int32_t) res;
            break;
        }

        // EXT2 read_directory
        case 3: {
            struct EXT2DriverRequest *req = (struct EXT2DriverRequest*) ebx;
            int8_t res = read_directory(req);
            *((int32_t*) ecx) = (int32_t) res;
            break;
        }

        // get_keyboard_buffer(char *out)
        case 4:
            get_keyboard_buffer((char*) ebx);
            break;

        // exit
        case 5:
            out16(0x604, 0x2000); // QEMU shutdown (older/virtualbox)
            out(0xF4, 0x00);      // QEMU isa-debug-exit
            out16(0xB004, 0x2000); // Bochs shutdown
            while (1) {
                __asm__ volatile("hlt");
            }
            break;

        case 6:
            puts(
                (char*) ebx,
                (uint8_t) ecx,
                (uint8_t) edx
            );
            break;

        case 7:
            keyboard_state_activate();
            break;

        default:
            break;

        case 9: // exec
            {
                struct EXT2DriverRequest *req = (struct EXT2DriverRequest*) ebx;
                *((int32_t*) ecx) = process_create_user_process(*req);
            }
            break;
        case 10: // exit
            process_destroy(process_get_current_process_pid());
            scheduler_switch_to_next_process();
            break;
        case 11: // kill
            *((int32_t*) ecx) = process_destroy((int32_t)ebx);
            break;
        case 12: // ps
            // TODO
            break;
        case 13: // time
            *((int32_t*) ecx) = (int32_t)scheduler_get_system_time();
            break;
    }
}
