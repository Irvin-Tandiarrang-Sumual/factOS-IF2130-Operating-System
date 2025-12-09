#include <stdint.h>
#include <stddef.h>

// #include <stdio.h>
// #include <stdlib.h>  
// #include <string.h>

#include "header/cpu/interrupt.h"
#include "header/cpu/portio.h"
#include "header/cpu/gdt.h"
#include "header/text/framebuffer.h"
#include "header/driver/keyboard.h"
#include "header/filesystem/ext2.h"
#include "header/stdlib/string.h"
#include "header/driver/disk.h"

struct TSSEntry _interrupt_tss_entry = {
    .ss0 = GDT_KERNEL_DATA_SEGMENT_SELECTOR,
};

void io_wait(void)
{
    out(0x80, 0);
}

void pic_ack(uint8_t irq)
{
    if (irq >= 8)
        out(PIC2_COMMAND, PIC_ACK);
    out(PIC1_COMMAND, PIC_ACK);
}

void pic_remap(void)
{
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

void main_interrupt_handler(struct InterruptFrame frame)
{
    switch (frame.int_number)
    {
    case PIC1_OFFSET + IRQ_KEYBOARD:
        keyboard_isr();
        break;
    case 0x30:
        syscall(frame);
        break;
    default:
        break;
    }
}

void activate_keyboard_interrupt(void)
{
    out(PIC1_DATA, in(PIC1_DATA) & ~(1 << IRQ_KEYBOARD));
}

void set_tss_kernel_current_stack(void)
{
    uint32_t stack_ptr;
    // Reading base stack frame instead esp __asm__ volatile ("mov %%ebp, %0": "=r"(stack_ptr) : /* <Empty> */);
    __asm__ volatile("mov %%ebp, %0" : "=r"(stack_ptr) :);
    // Add 8 because 4 for ret address and other 4 is for stack_ptr variable
    _interrupt_tss_entry.esp0 = stack_ptr + 8;
}

void puts(const char* str, uint32_t len, uint8_t fg_color) {
    for (uint32_t i = 0; i < len; i++) {
        char c = str[i];
        if (c == '\n') {
            currentRow++;
            currentCol = 0;
        } else if (c == '\b') {
            if (currentCol > 0) currentCol--;
        } else if (c == '\t') {
            do {
                framebuffer_write(currentRow, currentCol, ' ', fg_color, 0);
                currentCol++;
            } while ((currentCol % 4) != 0 && currentCol < FRAMEBUFFER_WIDTH);
        } else if (c == '\r') {
            currentCol = 0;
        } else {
            framebuffer_write(currentRow, currentCol, c, fg_color, 0);
            currentCol++;
        }

        if (currentCol >= FRAMEBUFFER_WIDTH) {
            currentCol = 0;
            currentRow++;
        }
        if (currentRow >= FRAMEBUFFER_HEIGHT) {
            framebuffer_clear();
            currentRow = 0;
            currentCol = 0;
        }
    }
    framebuffer_set_cursor(currentRow, currentCol);
}




void syscall(struct InterruptFrame frame) {
    switch (frame.cpu.general.eax) {
        case 0:
            *((int8_t*) frame.cpu.general.ecx) = read(
                (struct EXT2DriverRequest*) frame.cpu.general.ebx
            );
            break;
        case 1:
            *((int8_t*) frame.cpu.general.ecx) = read_directory(
                (struct EXT2DriverRequest*) frame.cpu.general.ebx
            );
            break;
        case 4:
            get_keyboard_buffer((char*) frame.cpu.general.ebx);
            break;
        case 6:
            puts((char*) frame.cpu.general.ebx,
                 frame.cpu.general.ecx,
                 frame.cpu.general.edx);
            break;
        case 7:
            keyboard_state_activate();
            break;
    }
}


