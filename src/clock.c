#include <stdint.h>

void syscall(uint32_t eax, uint32_t ebx, uint32_t ecx, uint32_t edx) {
    __asm__ volatile("mov %0, %%ebx" : /* <Empty> */ : "r"(ebx));
    __asm__ volatile("mov %0, %%ecx" : /* <Empty> */ : "r"(ecx));
    __asm__ volatile("mov %0, %%edx" : /* <Empty> */ : "r"(edx));
    __asm__ volatile("mov %0, %%eax" : /* <Empty> */ : "r"(eax));
    __asm__ volatile("int $0x30");
}

void sys_puts(const char *s, uint8_t fg, uint8_t bg) {
    syscall(6, (uint32_t)s, fg, bg);
}

uint32_t sys_time(void) {
    uint32_t ret;
    syscall(13, 0, (uint32_t)&ret, 0);
    return ret;
}

void print_int(uint32_t n) {
    char buf[16];
    int i = 0;
    if (n == 0) buf[i++] = '0';
    while (n > 0) {
        buf[i++] = (n % 10) + '0';
        n /= 10;
    }
    // Reverse
    for (int j=0; j<i/2; j++) {
        char t = buf[j];
        buf[j] = buf[i-1-j];
        buf[i-1-j] = t;
    }
    buf[i] = 0;
    sys_puts(buf, 0xF, 0x0);
}

int main(void) {
    uint32_t last_tick = 0;
    sys_puts("Clock started (PID unknown)\n", 0xF, 0x0);
    
    while (1) {
        uint32_t tick = sys_time();
        if (tick != last_tick && (tick % 18) == 0) { // Every ~1 sec
            // \r doesn't work well with sys_puts logic (it appends char by char).
            // user-shell sys_puts usage handled logic. interrupt.c puts() handles \n, \b.
            // \r? interrupt.c puts() doesn't seem to handle \r.
            // I'll print newline for now.
            // Or implementing \r in kernel puts?
            // "Recap" objective doesn't ask for cursor control in kernel.
            // I'll just print on new line.
            sys_puts("Time: ", 0xF, 0x0);
            print_int(tick / 18);
            sys_puts(" s\n", 0xF, 0x0);
            last_tick = tick;
        }
    }
    return 0;
}
