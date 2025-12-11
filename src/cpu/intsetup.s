
global  idt_load
global  no_interrupt_handler
global  isr_stub_table

extern main_interrupt_handler

section .text

; interrupt_handler_stub
; This macro creates a stub for an interrupt handler. 
; It pushes the interrupt number and an error code (if one isn't pushed by the CPU) 
; onto the stack, then jumps to the common interrupt handler.
;
; Parameters:
; %1 - Interrupt number
; %2 - Error code handling (0: push 0, 1: do nothing as CPU pushed error code)
%macro interrupt_handler_stub 2
isr_stub_%1:
    %if %2 == 0
        push 0              ; Push dummy error code for consistency
    %endif
    push %1                 ; Push interrupt number
    jmp common_interrupt_handler
%endmacro

common_interrupt_handler:
    ; Save CPU state
    push ds
    push es
    push fs
    push gs
    pushad

    ; Set up kernel data segment
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax

    ; Call C interrupt handler
    push esp
    call main_interrupt_handler
    add esp, 4

    ; Restore CPU state
    popad
    pop gs
    pop fs
    pop es
    pop ds

    ; Clean up stack (error code and ISR number)
    add esp, 8
    iret

; Define ISR stubs
; Exceptions with error codes: 8, 10, 11, 12, 13, 14, 17, 30
; Everything else pushes 0

%assign i 0
%rep 64
    %if i == 8 || i == 10 || i == 11 || i == 12 || i == 13 || i == 14 || i == 17 || i == 30
        interrupt_handler_stub i, 1
    %else
        interrupt_handler_stub i, 0
    %endif
    %assign i i+1
%endrep


; Function to load IDT
; void idt_load(struct IDTPointer *ptr)
idt_load:
    push ebp
    mov ebp, esp
    mov eax, [ebp + 8]
    lidt [eax]
    pop ebp
    ret

; ISR Stub Table
section .data
global isr_stub_table
isr_stub_table:
%assign i 0
%rep 64
    dd isr_stub_%+i
    %assign i i+1
%endrep