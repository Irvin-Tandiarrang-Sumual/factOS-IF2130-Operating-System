#include "header/cpu/idt.h"
#include "header/cpu/gdt.h"         
#include "header/cpu/interrupt.h"
#include "header/cpu/portio.h"
#include "header/stdlib/string.h"

void *isr_stub_table[ISR_STUB_TABLE_LIMIT] = {0};

struct IDT interrupt_descriptor_table __attribute__((aligned(16)));
struct IDTR _idt_idtr;

void initialize_idt(void) {
    memset(&interrupt_descriptor_table, 0, sizeof(interrupt_descriptor_table));

    for (uint8_t i = 0; i < ISR_STUB_TABLE_LIMIT; i++) if (isr_stub_table[i] != 0) set_interrupt_gate(i, isr_stub_table[i], GDT_KERNEL_CODE_SEGMENT_SELECTOR, 0); // Semoga gak ada yg nengok masterpiece ini
    _idt_idtr.base = (uint32_t) &interrupt_descriptor_table;
    _idt_idtr.limit = sizeof(struct IDTGate) * IDT_MAX_ENTRY_COUNT - 1;

    __asm__ volatile("lidt %0" : : "m"(_idt_idtr));
    __asm__ volatile("sti");
}

void set_interrupt_gate(
    uint8_t int_vector, 
    void *handler_address, 
    uint16_t gdt_seg_selector, 
    uint8_t privilege
) {
    struct IDTGate *idt_int_gate = &interrupt_descriptor_table.table[int_vector];

    uint32_t handler_addr = (uint32_t) handler_address;
    idt_int_gate->offset_low  = (uint16_t)(handler_addr & 0xFFFF);
    idt_int_gate->offset_high = (uint16_t)((handler_addr >> 16) & 0xFFFF);
    idt_int_gate->segment = gdt_seg_selector;
    idt_int_gate->dpl_bit = privilege & 0x3;

    idt_int_gate->_r_bit_1  = INTERRUPT_GATE_R_BIT_1;
    idt_int_gate->_r_bit_2  = INTERRUPT_GATE_R_BIT_2;
    idt_int_gate->_r_bit_3  = INTERRUPT_GATE_R_BIT_3;
    idt_int_gate->gate_32   = 1; 
    idt_int_gate->valid_bit = 1; 
}
