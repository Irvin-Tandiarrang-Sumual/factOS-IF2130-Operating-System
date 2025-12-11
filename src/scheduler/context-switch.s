global process_context_switch

section .text

; void process_context_switch(struct Context ctx)
process_context_switch:
    ; Context offsets
    %define OFFSET_EDI 0
    %define OFFSET_ESI 4
    %define OFFSET_EBP 8
    %define OFFSET_ESP 12
    %define OFFSET_EBX 16
    %define OFFSET_EDX 20
    %define OFFSET_ECX 24
    %define OFFSET_EAX 28
    %define OFFSET_GS  32
    %define OFFSET_FS  36
    %define OFFSET_ES  40
    %define OFFSET_DS  44
    %define OFFSET_EIP 48
    %define OFFSET_EFLAGS 52
    %define OFFSET_PDIR 56

    ; Argument 'ctx' is at [esp + 4] (because of return address)

    ; 1. Load Page Directory (CR3)
    mov eax, [esp + 4 + OFFSET_PDIR]
    sub eax, 0xC0000000 ; Convert Virtual to Physical
    mov cr3, eax

    ; 2. Prepare IRET Stack: SS, ESP, EFLAGS, CS, EIP
    
    ; SS (User Data 0x23)
    push 0x23
    
    ; ESP (User Stack)
    mov eax, [esp + 8 + OFFSET_ESP]  ; +8 because we pushed 4 bytes
    push eax
    
    ; EFLAGS
    mov eax, [esp + 12 + OFFSET_EFLAGS] ; +12 because we pushed 8 bytes
    push eax
    
    ; CS (User Code 0x1B)
    push 0x1B
    
    ; EIP
    mov eax, [esp + 20 + OFFSET_EIP] ; +20 because we pushed 16 bytes
    push eax

    ; 3. Load Segments
    ; Arguments now at [esp + 24] (20 bytes pushed + 4 ret)
    
    mov ax, [esp + 24 + OFFSET_DS]
    mov ds, ax
    mov ax, [esp + 24 + OFFSET_ES]
    mov es, ax
    mov ax, [esp + 24 + OFFSET_FS]
    mov fs, ax
    mov ax, [esp + 24 + OFFSET_GS]
    mov gs, ax

    ; 4. Load General Purpose Registers
    mov edi, [esp + 24 + OFFSET_EDI]
    mov esi, [esp + 24 + OFFSET_ESI]
    mov ebp, [esp + 24 + OFFSET_EBP]
    mov ebx, [esp + 24 + OFFSET_EBX]
    mov edx, [esp + 24 + OFFSET_EDX]
    mov ecx, [esp + 24 + OFFSET_ECX]
    mov eax, [esp + 24 + OFFSET_EAX]

    iret
