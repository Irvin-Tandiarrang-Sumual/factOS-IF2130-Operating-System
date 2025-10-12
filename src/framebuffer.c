#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "header/text/framebuffer.h"
#include "header/stdlib/string.h"
#include "header/cpu/portio.h"

void framebuffer_write(uint8_t row, uint8_t col, char c, uint8_t fg, uint8_t bg)
{
    volatile uint16_t *framebuffer = (volatile uint16_t *)FRAMEBUFFER_MEMORY_OFFSET;
    uint16_t offset = row * FRAMEBUFFER_WIDTH + col;
    uint16_t attrib = (bg << 4) | (fg & 0x0F);
    framebuffer[offset] = c | (attrib << 8);
}

void framebuffer_set_cursor(uint8_t r, uint8_t c)
{
    uint16_t pos = r * FRAMEBUFFER_WIDTH + c;

    out(CURSOR_PORT_CMD, 0x0F);
    out(CURSOR_PORT_DATA, (uint8_t)(pos & 0xFF));

    out(CURSOR_PORT_CMD, 0x0E);
    out(CURSOR_PORT_DATA, (uint8_t)((pos >> 8) & 0xFF));
}

void framebuffer_clear(void)
{
    uint8_t *framebuffer = (uint8_t *)FRAMEBUFFER_MEMORY_OFFSET;

    memset((void *)FRAMEBUFFER_MEMORY_OFFSET, 0,
           FRAMEBUFFER_WIDTH * FRAMEBUFFER_HEIGHT * 2);

    for (int i = 1; i < FRAMEBUFFER_WIDTH * FRAMEBUFFER_HEIGHT * 2; i += 2)
    {
        framebuffer[i] = 0x07;
    }
}
