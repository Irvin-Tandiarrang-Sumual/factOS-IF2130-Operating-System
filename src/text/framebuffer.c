#include "header/text/framebuffer.h"
#include "header/cpu/portio.h"
#include <stdint.h>

#define DEFAULT_FG 0x07   
#define DEFAULT_BG 0x00  

void framebuffer_write(uint8_t row, uint8_t col, char c, uint8_t fg, uint8_t bg) {
    if (row >= FRAMEBUFFER_ROWS || col >= FRAMEBUFFER_COLS) return;

    uint16_t index = (row * FRAMEBUFFER_COLS + col) * 2;
    uint8_t attr = (uint8_t) ((bg << 4) | (fg & 0x0F));
    FRAMEBUFFER_MEMORY_OFFSET[index]     = (uint8_t) c;
    FRAMEBUFFER_MEMORY_OFFSET[index + 1] = attr;
}

void framebuffer_set_cursor(uint8_t row, uint8_t col) {
    if (row >= FRAMEBUFFER_ROWS || col >= FRAMEBUFFER_COLS) return;
    uint16_t pos = (uint16_t) (row * FRAMEBUFFER_COLS + col);
    out(0x3D4, 0x0E);
    out(0x3D5, (uint8_t) ((pos >> 8) & 0xFF));
    out(0x3D4, 0x0F);
    out(0x3D5, (uint8_t) (pos & 0xFF));
}

void framebuffer_clear(void) {
    uint8_t attr = (uint8_t) ((DEFAULT_BG << 4) | (DEFAULT_FG & 0x0F));
    for (uint32_t r = 0; r < FRAMEBUFFER_ROWS; ++r) {
        for (uint32_t c = 0; c < FRAMEBUFFER_COLS; ++c) {
            uint32_t idx = (r * FRAMEBUFFER_COLS + c) * 2;
            FRAMEBUFFER_MEMORY_OFFSET[idx]     = ' ';
            FRAMEBUFFER_MEMORY_OFFSET[idx + 1] = attr;
        }
    }
    framebuffer_set_cursor(0, 0);
}
