#include "header/driver/keyboard.h"
#include "header/cpu/portio.h"
#include "header/stdlib/string.h"
#include "header/text/framebuffer.h"
#include <stddef.h>

// #define KBD_KEY_UP    0x10
// #define KBD_KEY_DOWN  0x11

/**
 * Mapping scancode ke ASCII standard QWERTY layout.
 * Index array sesuai dengan scancode set 1.
 */
const char keyboard_scancode_1_to_ascii_map[256] = {
      0, 0x1B, '1', '2', '3', '4', '5', '6',  '7', '8', '9',  '0',  '-', '=', '\b', '\t',
    'q',  'w', 'e', 'r', 't', 'y', 'u', 'i',  'o', 'p', '[',  ']', '\n',   0,  'a',  's',
    'd',  'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`',   0, '\\',  'z', 'x',  'c',  'v',
    'b',  'n', 'm', ',', '.', '/',   0, '*',    0, ' ',   0,    0,    0,   0,    0,    0,
      0,    0,   0,   0,   0,   0,   0,   0,    0,   0, '-',    0,    0,   0,  '+',    0,
      0,    0,   0,   0,   0,   0,   0,   0,    0,   0,   0,    0,    0,   0,    0,    0,
      0,    0,   0,   0,   0,   0,   0,   0,    0,   0,   0,    0,    0,   0,    0,    0,
      0,    0,   0,   0,   0,   0,   0,   0,    0,   0,   0,    0,    0,   0,    0,    0,

      0,    0,   0,   0,   0,   0,   0,   0,    0,   0,   0,    0,    0,   0,    0,    0,
      0,    0,   0,   0,   0,   0,   0,   0,    0,   0,   0,    0,    0,   0,    0,    0,
      0,    0,   0,   0,   0,   0,   0,   0,    0,   0,   0,    0,    0,   0,    0,    0,
      0,    0,   0,   0,   0,   0,   0,   0,    0,   0,   0,    0,    0,   0,    0,    0,
      0,    0,   0,   0,   0,   0,   0,   0,    0,   0,   0,    0,    0,   0,    0,    0,
      0,    0,   0,   0,   0,   0,   0,   0,    0,   0,   0,    0,    0,   0,    0,    0,
      0,    0,   0,   0,   0,   0,   0,   0,    0,   0,   0,    0,    0,   0,    0,    0,
      0,    0,   0,   0,   0,   0,   0,   0,    0,   0,   0,    0,    0,   0,    0,    0,
};

/**
 * State global driver keyboard untuk melacak status tombol modifier dan buffer.
 */
static struct KeyboardDriverState keyboard_state = {
    .read_extended_mode = false,
    .keyboard_input_on  = false,
    .keyboard_buffer    = 0,
    .shift_pressed      = false,
    .caps_lock_on       = false,
    .ctrl_pressed       = false,
};

/**
 * Mengaktifkan input keyboard dan mereset state.
 */
void keyboard_state_activate(void) {
    keyboard_state.keyboard_input_on  = true;
    keyboard_state.read_extended_mode = false;
    keyboard_state.keyboard_buffer    = 0;
    keyboard_state.shift_pressed      = false;
    keyboard_state.caps_lock_on       = false;
    keyboard_state.ctrl_pressed       = false;
}

void keyboard_state_deactivate(void) {
    keyboard_state.keyboard_input_on  = false;
    keyboard_state.read_extended_mode = false;
    keyboard_state.keyboard_buffer    = 0;
    keyboard_state.shift_pressed      = false;
    keyboard_state.caps_lock_on       = false;
    keyboard_state.ctrl_pressed       = false;
}

/**
 * Mengambil karakter dari buffer keyboard dan mengosongkannya.
 * Digunakan oleh shell atau program lain untuk membaca input.
 */
void get_keyboard_buffer(char *buf) {
    if (buf == NULL) return;
    *buf = keyboard_state.keyboard_buffer;
    keyboard_state.keyboard_buffer = 0;
}

bool keyboard_is_ctrl_pressed(void) {
    return keyboard_state.ctrl_pressed;
}

/**
 * Menangani logika tampilan karakter ke layar (framebuffer).
 * Menghandle karakter khusus seperti newline, backspace, dan tab.
 * Juga mengatur posisi kursor.
 */
void process_keyboard_buffer(char *buf) {
    static int row = 0, col = 0;
    if (buf == NULL) return;

    char c = *buf;
    if (!c) return;

    switch (c) {
        case '\n':
            row++;
            col = 0;
            break;

        case '\b':
            if (col > 0) {
                col--;
                framebuffer_write(row, col, ' ', 0xF, 0);
            }
            else if (row > 0) {
                row--;
                col = FRAMEBUFFER_COLS - 1;
                framebuffer_write(row, col, ' ', 0xF, 0);
            }
            break;

        case '\t': {
            const int tab = 4;
            int next = ((col / tab) + 1) * tab;
            while (col < next && col < FRAMEBUFFER_COLS) {
                framebuffer_write(row, col, ' ', 0xF, 0);
                col++;
            }
            break;
        }

        default:
            framebuffer_write(row, col, c, 0xF, 0);
            col++;
            break;
    }

    if (col >= FRAMEBUFFER_COLS) {
        col = 0;
        row++;
    }

    if (row >= FRAMEBUFFER_ROWS) {
        row = FRAMEBUFFER_ROWS - 1;
    }

    framebuffer_set_cursor(row, col);

    *buf = 0;
}

static char apply_shift_symbol(char c) {
    switch (c) {
        case '1': return '!';
        case '2': return '@';
        case '3': return '#';
        case '4': return '$';
        case '5': return '%';
        case '6': return '^';
        case '7': return '&';
        case '8': return '*';
        case '9': return '(';
        case '0': return ')';
        case '-': return '_';
        case '=': return '+';
        case '[': return '{';
        case ']': return '}';
        case ';': return ':';
        case '\'': return '"';
        case '`': return '~';
        case '\\': return '|';
        case ',': return '<';
        case '.': return '>';
        case '/': return '?';
        default:  return c;
    }
}

/**
 * Interrupt Service Routine untuk Keyboard.
 * Dipanggil ketika ada interrupt dari keyboard (IRQ 1).
 * Membaca scancode dari port I/O, mengupdate state modifier,
 * dan mengkonversi scancode ke karakter ASCII.
 */
void keyboard_isr(void) {
    uint8_t scancode = in(KEYBOARD_DATA_PORT);

    if (!keyboard_state.keyboard_input_on) {
        return;
    }

    // Handle extended scancode (e.g. arrow keys, right ctrl/alt)
    if (scancode == EXTENDED_SCANCODE_BYTE) {
        keyboard_state.read_extended_mode = true;
        return;
    }

    // Handle key release (break code). Bit 7 diset berarti tombol dilepas.
    if (scancode & 0x80) {
        uint8_t base = scancode & 0x7F;

        if (base == SCANCODE_LSHIFT || base == SCANCODE_RSHIFT) {
            keyboard_state.shift_pressed = false;
        }
        else if (base == SCANCODE_LCTRL) {
            keyboard_state.ctrl_pressed = false;
        }

        if (keyboard_state.read_extended_mode) {
            if (scancode == (0x80 | SCANCODE_LCTRL)) {
                keyboard_state.ctrl_pressed = false;
            }
        }

        keyboard_state.read_extended_mode = false;
        return;
    }

    if (keyboard_state.read_extended_mode) {
        if (scancode == SCANCODE_LCTRL) {
            keyboard_state.ctrl_pressed = true;
        }
        else if (scancode == (0x80 | SCANCODE_LCTRL)) {
            keyboard_state.ctrl_pressed = false;
        }
        else if (scancode == EXT_SCANCODE_UP) {
            keyboard_state.keyboard_buffer = KEY_UP;
        }
        else if (scancode == EXT_SCANCODE_DOWN) {
            keyboard_state.keyboard_buffer = KEY_DOWN;
        }
        else if (scancode == EXT_SCANCODE_LEFT) {
            keyboard_state.keyboard_buffer = KEY_LEFT;
        }
        else if (scancode == EXT_SCANCODE_RIGHT) {
            keyboard_state.keyboard_buffer = KEY_RIGHT;
        }

        keyboard_state.read_extended_mode = false;
        return;
    }

    if (scancode == SCANCODE_LSHIFT || scancode == SCANCODE_RSHIFT) {
        keyboard_state.shift_pressed = true;
        return;
    }

    if (scancode == SCANCODE_LCTRL) {
        keyboard_state.ctrl_pressed = true;
        return;
    }

    if (scancode == SCANCODE_CAPSLOCK) {
        keyboard_state.caps_lock_on = !keyboard_state.caps_lock_on;
        return;
    }

    // Konversi scancode ke ASCII
    char ascii = keyboard_scancode_1_to_ascii_map[scancode];
    if (ascii == 0) {
        return;
    }

    char out = ascii;

    if (ascii >= 'a' && ascii <= 'z') {
        bool upper = keyboard_state.shift_pressed ^ keyboard_state.caps_lock_on;
        if (upper) {
            out = (char)(ascii - 'a' + 'A');
        }
    }
    else {
        if (keyboard_state.shift_pressed) {
            out = apply_shift_symbol(ascii);
        }
    }

    if (keyboard_state.ctrl_pressed) {
        if ((out >= 'a' && out <= 'z') || (out >= 'A' && out <= 'Z')) {
            char upper = (out >= 'a' && out <= 'z') ? (char)(out - 'a' + 'A') : out;
            out = (char)(upper - 'A' + 1);
        }
    }

    keyboard_state.keyboard_buffer = out;
}
