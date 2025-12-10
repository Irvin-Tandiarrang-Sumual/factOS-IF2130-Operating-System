#include <stdint.h>
#include <stdbool.h>
#include "header/cpu/gdt.h"
#include "header/cpu/idt.h"
#include "header/kernel-entrypoint.h"
#include "header/text/framebuffer.h"
#include "header/driver/keyboard.h"
#include "header/driver/disk.h"
//#include "header/memory/paging.h"
#include "header/filesystem/ext2.h"
#include "header/stdlib/string.h"

// Helper variables for framebuffer
static uint8_t current_row = 0;
static uint8_t current_col = 0;

// Helper function to print string to framebuffer
void print(const char *str) {
    while (*str) {
        if (*str == '\n') {
            current_row++;
            current_col = 0;
            if (current_row >= FRAMEBUFFER_HEIGHT) {
                current_row = 0;
                framebuffer_clear();
            }
        } else {
            framebuffer_write(current_row, current_col, *str, 0x0F, 0x00);
            current_col++;
            if (current_col >= FRAMEBUFFER_WIDTH) {
                current_col = 0;
                current_row++;
                if (current_row >= FRAMEBUFFER_HEIGHT) {
                    current_row = 0;
                    framebuffer_clear();
                }
            }
        }
        str++;
    }
    framebuffer_set_cursor(current_row, current_col);
}

// Helper to print single char
void print_char(char c) {
    if (c == '\n') {
        current_row++;
        current_col = 0;
        if (current_row >= FRAMEBUFFER_HEIGHT) {
            current_row = 0;
            framebuffer_clear();
        }
    } else {
        framebuffer_write(current_row, current_col, c, 0x0F, 0x00);
        current_col++;
        if (current_col >= FRAMEBUFFER_WIDTH) {
            current_col = 0;
            current_row++;
            if (current_row >= FRAMEBUFFER_HEIGHT) {
                current_row = 0;
                framebuffer_clear();
            }
        }
    }
    framebuffer_set_cursor(current_row, current_col);
}

// String helpers
size_t strlen(const char *str) {
    size_t len = 0;
    while (str[len]) len++;
    return len;
}

int strcmp(const char *s1, const char *s2) {
    while (*s1 && (*s1 == *s2)) {
        s1++;
        s2++;
    }
    return *(const unsigned char*)s1 - *(const unsigned char*)s2;
}

void strcpy(char *dest, const char *src) {
    while ((*dest++ = *src++));
}

// Shell state
uint32_t current_dir_inode = 1; // Root
char current_path[256] = "/";

void read_line(char *buf, size_t max_len) {
    size_t i = 0;
    while (true) {
        char c = keyboard_read_char();
        if (c == '\n') {
            print("\n");
            buf[i] = '\0';
            break;
        } else if (c == '\b') {
            if (i > 0) {
                i--;
                // Simple backspace handling
                if (current_col > 0) {
                    current_col--;
                } else if (current_row > 0) {
                    current_row--;
                    current_col = FRAMEBUFFER_WIDTH - 1;
                }
                framebuffer_write(current_row, current_col, ' ', 0x0F, 0x00);
                framebuffer_set_cursor(current_row, current_col);
            }
        } else {
            if (i < max_len - 1) {
                buf[i++] = c;
                print_char(c);
            }
        }
    }
}

void cmd_ls() {
    struct EXT2Inode inode = get_inode(current_dir_inode);
    struct BlockBuffer buf;
    
    // Read first block of directory
    read_blocks(&buf, inode.i_block[0], 1);
    
    struct EXT2DirectoryEntry *entry = get_directory_entry(&buf, 0);
    uint32_t offset = 0;
    
    while (offset < BLOCK_SIZE && entry->rec_len > 0) {
        if (entry->inode != 0) {
            char name[256];
            memcpy(name, get_entry_name(entry), entry->name_len);
            name[entry->name_len] = '\0';
            
            print(name);
            if (entry->file_type == EXT2_FT_DIR) print("/");
            print("  ");
        }
        offset += entry->rec_len;
        entry = get_next_directory_entry(entry);
    }
    print("\n");
}

void cmd_cd(char *path) {
    if (strcmp(path, "/") == 0) {
        current_dir_inode = 1;
        strcpy(current_path, "/");
        return;
    }
    
    // Search for directory in current directory
    struct EXT2Inode inode = get_inode(current_dir_inode);
    struct BlockBuffer buf;
    read_blocks(&buf, inode.i_block[0], 1);
    
    struct EXT2DirectoryEntry *entry = get_directory_entry(&buf, 0);
    uint32_t offset = 0;
    bool found = false;
    
    while (offset < BLOCK_SIZE && entry->rec_len > 0) {
        if (entry->inode != 0 && entry->file_type == EXT2_FT_DIR) {
            if (strlen(path) == entry->name_len && 
                memcmp(get_entry_name(entry), path, entry->name_len) == 0) {
                current_dir_inode = entry->inode;
                found = true;
                // Update path (simple append)
                size_t len = strlen(current_path);
                if (current_path[len-1] != '/') {
                    current_path[len] = '/';
                    current_path[len+1] = '\0';
                    len++;
                }
                strcpy(current_path + len, path);
                break;
            }
        }
        offset += entry->rec_len;
        entry = get_next_directory_entry(entry);
    }
    
    if (!found) {
        print("Directory not found\n");
    }
}

void cmd_cat(char *filename) {
    struct EXT2DriverRequest req;
    char buf[512]; // Small buffer for display
    memset(buf, 0, 512);
    
    req.parent_inode = current_dir_inode;
    req.name = filename;
    req.name_len = strlen(filename);
    req.buf = buf;
    req.buffer_size = 512;
    
    int8_t res = read(&req);
    if (res == 0) {
        print(buf);
        print("\n");
    } else {
        print("Error reading file\n");
    }
}

void cmd_mkdir(char *dirname) {
    struct EXT2DriverRequest req;
    req.parent_inode = current_dir_inode;
    req.name = dirname;
    req.name_len = strlen(dirname);
    req.is_directory = true;
    req.buffer_size = 0;
    
    int8_t res = write(&req);
    if (res != 0) print("Error creating directory\n");
}

void cmd_rm(char *name) {
    struct EXT2DriverRequest req;
    req.parent_inode = current_dir_inode;
    req.name = name;
    req.name_len = strlen(name);
    req.is_directory = false; // Try file first
    
    int8_t res = delete(req);
    if (res != 0) {
        // Try directory
        req.is_directory = true;
        res = delete(req);
        if (res != 0) print("Error deleting\n");
    }
}

void shell() {
    char cmd_buf[256];
    print("Welcome to factOS!\n");
    print("Type 'help' for commands.\n");
    
    while (true) {
        print("user@factos:");
        print(current_path);
        print("$ ");
        
        read_line(cmd_buf, 256);
        
        // Parse command
        char *cmd = cmd_buf;
        char *arg = NULL;
        
        // Split cmd and arg
        int i = 0;
        while (cmd_buf[i] && cmd_buf[i] != ' ') i++;
        if (cmd_buf[i] == ' ') {
            cmd_buf[i] = '\0';
            arg = &cmd_buf[i+1];
        }
        
        if (strcmp(cmd, "ls") == 0) {
            cmd_ls();
        } else if (strcmp(cmd, "cd") == 0) {
            if (arg) cmd_cd(arg);
            else print("Usage: cd <dir>\n");
        } else if (strcmp(cmd, "cat") == 0) {
            if (arg) cmd_cat(arg);
            else print("Usage: cat <file>\n");
        } else if (strcmp(cmd, "mkdir") == 0) {
            if (arg) cmd_mkdir(arg);
            else print("Usage: mkdir <dir>\n");
        } else if (strcmp(cmd, "rm") == 0) {
            if (arg) cmd_rm(arg);
            else print("Usage: rm <name>\n");
        } else if (strcmp(cmd, "clear") == 0) {
            framebuffer_clear();
            current_row = 0;
            current_col = 0;
            framebuffer_set_cursor(0, 0);
        } else if (strcmp(cmd, "help") == 0) {
            print("Available commands:\n");
            print("  ls            - List files\n");
            print("  cd <dir>      - Change directory\n");
            print("  cat <file>    - Read file\n");
            print("  mkdir <dir>   - Create directory\n");
            print("  rm <name>     - Remove file/directory\n");
            print("  clear         - Clear screen\n");
        } else if (strlen(cmd) > 0) {
            print("Unknown command: ");
            print(cmd);
            print("\n");
        }
    }
}

void kernel_setup(void)
{
    load_gdt(&_gdt_gdtr);
    pic_remap();
    initialize_idt();
    activate_keyboard_interrupt();
    framebuffer_clear();
    framebuffer_set_cursor(0, 0);

    initialize_filesystem_ext2();
    keyboard_state_activate();
    
    shell();
}