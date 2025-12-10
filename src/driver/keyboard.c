#include "header/driver/keyboard.h"
#include "header/cpu/portio.h"
#include "header/stdlib/string.h"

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

static volatile char keyboard_buffer[KEYBOARD_BUFFER_SIZE];
static volatile size_t keyboard_buffer_head = 0;
static volatile size_t keyboard_buffer_tail = 0;
static volatile size_t keyboard_buffer_count = 0;

static struct KeyboardDriverState keyboard_state = {false, false, 0, 0};

static bool shift_pressed = false;
static bool ctrl_pressed = false;
static bool alt_pressed = false;
static bool extended_mode = false;

void keyboard_state_activate(void) {
    keyboard_state.keyboard_input_on = true;
}

void keyboard_state_deactivate(void) {
    keyboard_state.keyboard_input_on = false;
}

static void add_to_buffer(char ch) {
    if (keyboard_buffer_count < KEYBOARD_BUFFER_SIZE) {
        keyboard_buffer[keyboard_buffer_head] = ch;
        keyboard_buffer_head = (keyboard_buffer_head + 1) % KEYBOARD_BUFFER_SIZE;
        keyboard_buffer_count++;
    }
}

void get_keyboard_buffer(char *buf) {
    if (keyboard_buffer_count > 0) {
        *buf = keyboard_buffer[keyboard_buffer_tail];
        keyboard_buffer_tail = (keyboard_buffer_tail + 1) % KEYBOARD_BUFFER_SIZE;
        __asm__ volatile("cli");
        keyboard_buffer_count--;
        __asm__ volatile("sti");
    }
    else {
        *buf = 0;
    }
}

char scancode_to_ascii(uint8_t scancode, bool shift) {
    char base_char = keyboard_scancode_1_to_ascii_map[scancode];
    if (!shift) {
        return base_char;
    }
    switch (base_char) {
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
        case '\\': return '|';
        case ';': return ':';
        case '\'': return '"';
        case '`': return '~';
        case ',': return '<';
        case '.': return '>';
        case '/': return '?';
        default:
            if (base_char >= 'a' && base_char <= 'z') {
                return base_char - 'a' + 'A';
            }
            return base_char;
    }
}

void keyboard_process_scancode(uint8_t scancode) {
    if (extended_mode) {
        extended_mode = false;
        switch (scancode) {
            case EXT_SCANCODE_UP:       add_to_buffer(KEY_UP); break;
            case EXT_SCANCODE_DOWN:     add_to_buffer(KEY_DOWN); break;
            case EXT_SCANCODE_LEFT:     add_to_buffer(KEY_LEFT); break;
            case EXT_SCANCODE_RIGHT:    add_to_buffer(KEY_RIGHT); break;
            case EXT_SCANCODE_PAGE_UP:  add_to_buffer(KEY_PAGE_UP); break;
            case EXT_SCANCODE_PAGE_DOWN:add_to_buffer(KEY_PAGE_DOWN); break;
        }
    }
    else if (scancode == EXTENDED_SCANCODE_BYTE) {
        extended_mode = true;
    }
    else {
        if (scancode == 0x2A || scancode == 0x36) { 
            shift_pressed = true;
        }
        else if (scancode == 0xAA || scancode == 0xB6) {
            shift_pressed = false;
        }
        else if (scancode == 0x1D) { 
            ctrl_pressed = true;
        }
        else if (scancode == 0x9D) { 
            ctrl_pressed = false;
        }
        else if (scancode == 0x38) { 
            alt_pressed = true;
        }
        else if (scancode == 0xB8) {
            alt_pressed = false;
        }
        else if ((scancode & 0x80) == 0) {
            char mapped_char = scancode_to_ascii(scancode, shift_pressed);
            if (mapped_char != 0) {
                if (ctrl_pressed) {
                    if (mapped_char == 'c' || mapped_char == 'C') {
                        mapped_char = 3; // Ctrl+C (ETX)
                    }
                }
                add_to_buffer(mapped_char);
                keyboard_state.keyboard_buffer = mapped_char;
            }
        }
    }
}

char keyboard_read_char(void) {
    char c = 0;
    while (!c) {
        get_keyboard_buffer(&c);
    }
    return c;
}

void keyboard_isr(void) {
    uint8_t scancode = in(KEYBOARD_DATA_PORT);
    keyboard_process_scancode(scancode);
    pic_ack(IRQ_KEYBOARD);
}
