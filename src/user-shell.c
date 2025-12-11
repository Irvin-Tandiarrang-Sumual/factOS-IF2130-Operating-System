#include <stdint.h>
#include <stdbool.h>
#include "header/filesystem/ext2.h"

#define KEY_UP           0x10
#define KEY_DOWN         0x11
#define KEY_LEFT         0x12
#define KEY_RIGHT        0x13

#define MAX_INPUT        256
#define MAX_ARGS         16
#define OUTPUT_BUF_SIZE  4096
#define MAX_PIPE_STAGES  8

/* System Call Wrappers */
void syscall(uint32_t eax, uint32_t ebx, uint32_t ecx, uint32_t edx) {
    __asm__ volatile("mov %0, %%ebx" : /* <Empty> */ : "r"(ebx));
    __asm__ volatile("mov %0, %%ecx" : /* <Empty> */ : "r"(ecx));
    __asm__ volatile("mov %0, %%edx" : /* <Empty> */ : "r"(edx));
    __asm__ volatile("mov %0, %%eax" : /* <Empty> */ : "r"(eax));
    // Note : gcc usually use %eax as intermediate register,
    //        so it need to be the last one to mov
    __asm__ volatile("int $0x30");
}

static void sys_puts(const char *s, uint8_t fg, uint8_t bg) {
    syscall(6, (uint32_t)s, fg, bg);
}

static char sys_getch(void) {
    char c;
    syscall(4, (uint32_t)&c, 0, 0);
    return c;
}

static int32_t sys_ext2_read(struct EXT2DriverRequest *req) {
    int32_t ret;
    syscall(0, (uint32_t)req, (uint32_t)&ret, 0);
    return ret;
}

static int32_t sys_ext2_write(struct EXT2DriverRequest *req) {
    int32_t ret;
    syscall(1, (uint32_t)req, (uint32_t)&ret, 0);
    return ret;
}

static int32_t sys_ext2_delete(struct EXT2DriverRequest *req) {
    int32_t ret;
    syscall(2, (uint32_t)req, (uint32_t)&ret, 0);
    return ret;
}

static int32_t sys_ext2_read_dir(struct EXT2DriverRequest *req) {
    int32_t ret;
    syscall(3, (uint32_t)req, (uint32_t)&ret, 0);
    return ret;
}

static void sys_keyboard_activate(void) {
    syscall(7, 0, 0, 0);
}

static void sys_exit(void) {
    syscall(5, 0, 0, 0);
}

/* String Utilities */
static int str_eq(const char *a, const char *b) {
    while (*a && *b) {
        if (*a != *b) return 0;
        a++; b++;
    }
    return (*a == 0 && *b == 0);
}

static int str_len(const char *s) {
    int n = 0;
    while (*s++) n++;
    return n;
}

static int contains_substr(const char *s, int len, const char *pat) {
    int plen = str_len(pat);
    if (plen == 0) return 1;
    if (plen > len) return 0;

    for (int i = 0; i <= len - plen; i++) {
        int j = 0;
        while (j < plen && s[i + j] == pat[j]) j++;
        if (j == plen) return 1;
    }
    return 0;
}

/* Directory Entry Helpers */
static char *dirent_name_ptr(struct EXT2DirectoryEntry *e) {
    return (char *)((uint8_t *)e + sizeof(struct EXT2DirectoryEntry));
}

static void dirent_get_name(struct EXT2DirectoryEntry *e, char *out, int out_cap) {
    if (out_cap <= 0) return;
    int n = (int)e->name_len;
    if (n >= out_cap) n = out_cap - 1;
    char *src = dirent_name_ptr(e);
    for (int i = 0; i < n; i++) {
        out[i] = src[i];
    }
    out[n] = '\0';
}

static int is_dot(const char *name, int len) {
    return (len == 1 && name[0] == '.');
}

static int is_dotdot(const char *name, int len) {
    return (len == 2 && name[0] == '.' && name[1] == '.');
}

/* Shell State */
static char     cwd_path[128] = "/";
static uint32_t cwd_inode     = 2;
static uint8_t  current_color = 0xF;

/* Scrollback Buffer */
#define SCROLLBACK_LINES 256
#define SCROLLBACK_COLS  80

static char     scrollback[SCROLLBACK_LINES][SCROLLBACK_COLS];
static uint16_t scrollback_start = 0;
static uint16_t scrollback_len   = 0;
static uint16_t scroll_view_pos  = 0;
static char     current_line_buf[SCROLLBACK_COLS];
static uint16_t current_line_len = 0;

static void scrollback_store_current_line(void) {
    int len = current_line_len;
    if (len < 0) len = 0;
    if (len >= SCROLLBACK_COLS)
        len = SCROLLBACK_COLS - 1;

    uint16_t idx;
    if (scrollback_len < SCROLLBACK_LINES) {
        idx = (uint16_t)((scrollback_start + scrollback_len) % SCROLLBACK_LINES);
        scrollback_len++;
    } else {
        idx = scrollback_start;
        scrollback_start = (uint16_t)((scrollback_start + 1) % SCROLLBACK_LINES);
    }

    for (int i = 0; i < len; i++)
        scrollback[idx][i] = current_line_buf[i];
    scrollback[idx][len] = '\0';

    current_line_len    = 0;
    current_line_buf[0] = '\0';
    scroll_view_pos = scrollback_len;
}

static void scrollback_feed_char(char c) {
    if (c == '\r') return;
    if (c == '\n') {
        scrollback_store_current_line();
    } else {
        if (current_line_len + 1 < SCROLLBACK_COLS) {
            current_line_buf[current_line_len++] = c;
            current_line_buf[current_line_len]   = '\0';
        }
    }
}

/* Output Handling */
typedef struct {
    char    *data;
    uint32_t cap;
    uint32_t len;
} StringBuf;

typedef void (*OutputFn)(const char *s, void *ctx);

static void sb_init(StringBuf *sb, char *buf, uint32_t cap) {
    sb->data = buf;
    sb->cap  = cap;
    sb->len  = 0;
    if (cap > 0) buf[0] = 0;
}

static void sb_clear(StringBuf *sb) {
    sb->len = 0;
    if (sb->cap > 0) sb->data[0] = 0;
}

static void sb_append(StringBuf *sb, const char *s) {
    while (*s && sb->len + 1 < sb->cap) {
        sb->data[sb->len++] = *s++;
    }
    if (sb->cap > 0)
        sb->data[sb->len] = 0;
}

static void out_screen(const char *s, void *ctx) {
    (void)ctx;
    const char *p = s;
    while (*p) {
        scrollback_feed_char(*p++);
    }
    sys_puts(s, current_color, 0x0);
}

static void out_buffer(const char *s, void *ctx) {
    StringBuf *sb = (StringBuf *)ctx;
    sb_append(sb, s);
}

static void print_scrollback_window(OutputFn out, void *ctx) {
    const int window_lines = 20;

    if (scrollback_len == 0) {
        out("[no scrollback]\n", ctx);
        return;
    }

    if (scroll_view_pos > scrollback_len)
        scroll_view_pos = scrollback_len;

    uint16_t start = scroll_view_pos;
    if (start > 0 && start + window_lines > scrollback_len) {
        uint16_t needed = (uint16_t)(start + window_lines - scrollback_len);
        if (needed > start)
            needed = start;
        start = (uint16_t)(start - needed);
    }

    out("----[ scrollback ]----\n", ctx);

    uint16_t logical = start;
    int printed = 0;
    while (logical < scrollback_len && printed < window_lines) {
        uint16_t phys = (uint16_t)((scrollback_start + logical) % SCROLLBACK_LINES);
        out(scrollback[phys], ctx);
        out("\n", ctx);
        logical++;
        printed++;
    }

    out("----------------------\n", ctx);
}

/* Command History */
#define HISTORY_MAX 32
static char history[HISTORY_MAX][MAX_INPUT];
static int  history_start = 0;
static int  history_len   = 0;

static void history_add(const char *line) {
    int len = 0;
    int nonspace = 0;
    while (line[len]) {
        if (line[len] != ' ' && line[len] != '\t')
            nonspace = 1;
        len++;
    }
    if (!nonspace) return;

    if (len >= MAX_INPUT)
        len = MAX_INPUT - 1;

    int idx;
    if (history_len < HISTORY_MAX) {
        idx = (history_start + history_len) % HISTORY_MAX;
        history_len++;
    } else {
        idx = history_start;
        history_start = (history_start + 1) % HISTORY_MAX;
    }

    for (int i = 0; i < len; i++)
        history[idx][i] = line[i];
    history[idx][len] = '\0';
}

static int history_get(int logical_index, char *out, int out_cap) {
    if (logical_index < 0 || logical_index >= history_len)
        return 0;

    int phys = (history_start + logical_index) % HISTORY_MAX;
    int i = 0;
    while (i + 1 < out_cap && history[phys][i]) {
        out[i] = history[phys][i];
        i++;
    }
    out[i] = '\0';
    return i;
}

/* Input Handling */
static void read_line(char *buf, uint32_t buf_size) {
    uint32_t len = 0;
    uint32_t cursor = 0;
    buf[0] = 0;
    int history_pos = history_len;

    while (1) {
        char c = sys_getch();
        if (c == 0) continue;

        if (c == '\n' || c == '\r') {
            sys_puts("\n", current_color, 0x0);
            buf[len] = 0;
            return;
        }

        if (c == '\b' || c == 0x7F) {
            if (cursor > 0) {
                // Shift buffer left
                for (uint32_t i = cursor; i < len; i++) {
                    buf[i-1] = buf[i];
                }
                len--;
                cursor--;
                buf[len] = 0;

                // Update screen
                sys_puts("\b", current_color, 0x0);
                for (uint32_t i = cursor; i < len; i++) {
                    char tmp[2] = { buf[i], 0 };
                    sys_puts(tmp, current_color, 0x0);
                }
                sys_puts(" ", current_color, 0x0);
                // Move cursor back
                for (uint32_t i = cursor; i <= len; i++) {
                    sys_puts("\b", current_color, 0x0);
                }
            }
            history_pos = history_len;
            continue;
        }

        if ((unsigned char)c == KEY_LEFT) {
            if (cursor > 0) {
                cursor--;
                sys_puts("\b", current_color, 0x0);
            }
            continue;
        }

        if ((unsigned char)c == KEY_RIGHT) {
            if (cursor < len) {
                char tmp[2] = { buf[cursor], 0 };
                sys_puts(tmp, current_color, 0x0);
                cursor++;
            }
            continue;
        }

        if ((unsigned char)c == KEY_UP) {
            if (history_len > 0) {
                if (history_pos > 0)
                    history_pos--;

                // Clear current line
                while (cursor > 0) {
                    sys_puts("\b", current_color, 0x0);
                    cursor--;
                }
                for (uint32_t i = 0; i < len; i++) sys_puts(" ", current_color, 0x0);
                for (uint32_t i = 0; i < len; i++) sys_puts("\b", current_color, 0x0);

                len = (uint32_t)history_get(history_pos, buf, buf_size);
                cursor = len;
                sys_puts(buf, current_color, 0x0);
            }
            continue;
        }

        if ((unsigned char)c == KEY_DOWN) {
            if (history_len > 0) {
                if (history_pos < history_len)
                    history_pos++;

                // Clear current line
                while (cursor > 0) {
                    sys_puts("\b", current_color, 0x0);
                    cursor--;
                }
                for (uint32_t i = 0; i < len; i++) sys_puts(" ", current_color, 0x0);
                for (uint32_t i = 0; i < len; i++) sys_puts("\b", current_color, 0x0);

                if (history_pos == history_len) {
                    buf[0] = 0;
                    len = 0;
                    cursor = 0;
                } else {
                    len = (uint32_t)history_get(history_pos, buf, buf_size);
                    cursor = len;
                    sys_puts(buf, current_color, 0x0);
                }
            }
            continue;
        }

        if ((unsigned char)c < 0x20 && c != '\t')
            continue;

        if (len + 1 < buf_size) {
            // Shift buffer right
            for (uint32_t i = len; i > cursor; i--) {
                buf[i] = buf[i-1];
            }
            buf[cursor] = c;
            len++;
            cursor++;
            buf[len] = 0;

            // Print char
            char tmp[2] = { c, 0 };
            sys_puts(tmp, current_color, 0x0);
            
            // Print rest of line
            for (uint32_t i = cursor; i < len; i++) {
                tmp[0] = buf[i];
                sys_puts(tmp, current_color, 0x0);
            }
            
            // Move cursor back
            for (uint32_t i = cursor; i < len; i++) {
                sys_puts("\b", current_color, 0x0);
            }
            history_pos = history_len;
        }
    }
}

/* Parsing Utilities */
static int tokenize(char *line, char *argv[], int max_args) {
    int argc = 0;
    while (*line && argc < max_args) {
        while (*line == ' ') line++;
        if (!*line) break;
        argv[argc++] = line;
        while (*line && *line != ' ') line++;
        if (*line == ' ') {
            *line = 0;
            line++;
        }
    }
    return argc;
}

static int parse_pipeline(char *line, char *segments[], int max_segments) {
    int count = 0;
    char *p = line;
    while (*p && count < max_segments) {
        while (*p == ' ') p++;
        if (!*p) break;
        segments[count++] = p;
        while (*p && *p != '|') p++;
        if (*p == '|') {
            *p = 0;
            p++;
        }
    }
    return count;
}

/* Path & Filesystem Helpers */
static int lookup_entry_in_dir(uint32_t dir_inode, const char *target, uint32_t *out_inode, uint8_t *out_type) {
    char dir_buf[BLOCK_SIZE];
    struct EXT2DriverRequest req = {
        .buf = dir_buf, .name = NULL, .name_len = 0,
        .parent_inode = dir_inode, .buffer_size = sizeof(dir_buf), .is_directory = true
    };

    int32_t rc = sys_ext2_read_dir(&req);
    if (rc != 0) return rc;

    uint32_t off = 0;
    while (off + sizeof(struct EXT2DirectoryEntry) <= BLOCK_SIZE) {
        struct EXT2DirectoryEntry *e = (struct EXT2DirectoryEntry *)((uint8_t *)dir_buf + off);
        if (e->rec_len < sizeof(struct EXT2DirectoryEntry) || e->rec_len == 0) break;
        if (e->inode != 0 && e->name_len > 0) {
            char name[64];
            dirent_get_name(e, name, sizeof(name));
            if (str_eq(name, target)) {
                if (out_inode) *out_inode = e->inode;
                if (out_type)  *out_type  = e->file_type;
                return 0;
            }
        }
        off += e->rec_len;
    }
    return 2;
}

static void str_copy(char *dst, const char *src) {
    while (*src) *dst++ = *src++;
    *dst = 0;
}

static void path_canonicalize(char *path) {
    char *stack[32];
    int top = 0;
    char temp[128];
    str_copy(temp, path);
    
    int is_absolute = (path[0] == '/');
    char *p = temp;
    if (is_absolute) {
        while (*p == '/') p++;
    }
    
    while (*p) {
        char *token = p;
        while (*p && *p != '/') p++;
        if (*p == '/') {
            *p = 0;
            p++;
            while (*p == '/') p++;
        }
        
        if (str_eq(token, ".")) continue;
        if (str_eq(token, "..")) {
            if (top > 0) top--;
            continue;
        }
        if (top < 32) stack[top++] = token;
    }
    
    char *out = path;
    if (is_absolute) *out++ = '/';
    
    for (int i = 0; i < top; i++) {
        char *t = stack[i];
        while (*t) *out++ = *t++;
        if (i < top - 1) *out++ = '/';
    }
    *out = 0;
    if (is_absolute && out == path + 1) *out = 0;
    if (!is_absolute && out == path) {
        *out++ = '.'; *out = 0;
    }
}

static int resolve_parent(const char *path, uint32_t *out_parent, char *out_name) {
    uint32_t curr = cwd_inode;
    const char *p = path;
    
    if (path[0] == '/') {
        curr = 2;
        while (*p == '/') p++;
    }
    
    if (*p == 0) { // Root or empty
        *out_parent = curr;
        out_name[0] = 0;
        return 0;
    }

    while (*p) {
        const char *start = p;
        while (*p && *p != '/') p++;
        int len = p - start;
        
        const char *next = p;
        while (*next == '/') next++;
        
        if (*next == 0) {
            if (len >= 64) return -1;
            for (int i=0; i<len; i++) out_name[i] = start[i];
            out_name[len] = 0;
            *out_parent = curr;
            return 0;
        }
        
        char name[64];
        if (len >= 64) return -1;
        for (int i=0; i<len; i++) name[i] = start[i];
        name[len] = 0;
        
        uint32_t next_inode = 0;
        uint8_t type = 0;
        int rc = lookup_entry_in_dir(curr, name, &next_inode, &type);
        if (rc != 0) return rc;
        if (type != EXT2_FT_DIR) return -4; // Not a directory
        
        curr = next_inode;
        p = next;
    }
    return -1;
}

static void find_recursive(uint32_t dir_inode, const char *dir_path, const char *pattern, OutputFn out, void *ctx) {
    char dir_buf[BLOCK_SIZE];
    struct EXT2DriverRequest req = {
        .buf = dir_buf, .name = NULL, .name_len = 0,
        .parent_inode = dir_inode, .buffer_size = sizeof(dir_buf), .is_directory = true
    };

    if (sys_ext2_read_dir(&req) != 0) return;

    uint32_t off = 0;
    while (off + sizeof(struct EXT2DirectoryEntry) <= BLOCK_SIZE) {
        struct EXT2DirectoryEntry *e = (struct EXT2DirectoryEntry *)((uint8_t *)dir_buf + off);
        if (e->rec_len < sizeof(struct EXT2DirectoryEntry) || e->rec_len == 0) break;

        if (e->inode != 0 && e->name_len > 0) {
            char name[64];
            dirent_get_name(e, name, sizeof(name));
            int nlen = str_len(name);

            if (!is_dot(name, nlen) && !is_dotdot(name, nlen)) {
                if (contains_substr(name, nlen, pattern)) {
                    char path_buf[128];
                    int idx = 0;
                    int limit = (int)sizeof(path_buf) - 1;
                    int dlen = str_len(dir_path);

                    if (dlen == 1 && dir_path[0] == '/') {
                        if (idx < limit) path_buf[idx++] = '/';
                    } else {
                        for (int i = 0; i < dlen && idx < limit; i++) path_buf[idx++] = dir_path[i];
                        if (idx < limit) path_buf[idx++] = '/';
                    }
                    for (int i = 0; i < nlen && idx < limit; i++) path_buf[idx++] = name[i];
                    path_buf[idx] = '\0';
                    out(path_buf, ctx);
                    out("\n", ctx);
                }

                if (e->file_type == EXT2_FT_DIR) {
                    char child_path[128];
                    int idx = 0;
                    int limit = (int)sizeof(child_path) - 1;
                    int dlen = str_len(dir_path);

                    if (dlen == 1 && dir_path[0] == '/') {
                        if (idx < limit) child_path[idx++] = '/';
                    } else {
                        for (int i = 0; i < dlen && idx < limit; i++) child_path[idx++] = dir_path[i];
                        if (idx < limit) child_path[idx++] = '/';
                    }
                    for (int i = 0; i < nlen && idx < limit; i++) child_path[idx++] = name[i];
                    child_path[idx] = '\0';
                    find_recursive(e->inode, child_path, pattern, out, ctx);
                }
            }
        }
        off += e->rec_len;
    }
}

/* Commands */
static void cmd_echo(int argc, char *argv[], const char *input, OutputFn out, void *ctx);
static void cmd_cd(int argc, char *argv[], const char *input, OutputFn out, void *ctx);
static void cmd_ls(int argc, char *argv[], const char *input, OutputFn out, void *ctx);
static void cmd_mkdir(int argc, char *argv[], const char *input, OutputFn out, void *ctx);
static void cmd_cat(int argc, char *argv[], const char *input, OutputFn out, void *ctx);
static void cmd_cp(int argc, char *argv[], const char *input, OutputFn out, void *ctx);
static void cmd_rm(int argc, char *argv[], const char *input, OutputFn out, void *ctx);
static void cmd_mv(int argc, char *argv[], const char *input, OutputFn out, void *ctx);
static void cmd_find(int argc, char *argv[], const char *input, OutputFn out, void *ctx);
static void cmd_grep(int argc, char *argv[], const char *input, OutputFn out, void *ctx);
static void cmd_touch(int argc, char *argv[], const char *input, OutputFn out, void *ctx);
static void cmd_writefile(int argc, char *argv[], const char *input, OutputFn out, void *ctx);
static void cmd_scrollup(int argc, char *argv[], const char *input, OutputFn out, void *ctx);
static void cmd_scrolldown(int argc, char *argv[], const char *input, OutputFn out, void *ctx);
static void cmd_help(int argc, char *argv[], const char *input, OutputFn out, void *ctx);
static void cmd_exec(int argc, char *argv[], const char *input, OutputFn out, void *ctx);
static void cmd_kill(int argc, char *argv[], const char *input, OutputFn out, void *ctx);
static void cmd_ps(int argc, char *argv[], const char *input, OutputFn out, void *ctx);

static void cmd_echo(int argc, char *argv[], const char *input, OutputFn out, void *ctx) {
    (void)input;
    for (int i = 1; i < argc; i++) {
        out(argv[i], ctx);
        if (i + 1 < argc) out(" ", ctx);
    }
    out("\n", ctx);
}

static void cmd_cd(int argc, char *argv[], const char *input, OutputFn out, void *ctx) {
    (void)input;
    if (argc < 2) {
        current_color = 0xC;
        out("Error: Missing operand.\n", ctx);
        current_color = 0xF;
        return;
    }

    const char *target = argv[1];
    uint32_t parent_inode;
    char name[64];
    
    int rc = resolve_parent(target, &parent_inode, name);
    if (rc != 0) {
        current_color = 0xC;
        if (rc == -4) out("Error: Not a directory component.\n", ctx);
        else if (rc == 2) out("Error: Directory not found.\n", ctx);
        else out("Error: Invalid path.\n", ctx);
        current_color = 0xF;
        return;
    }

    uint32_t new_inode = parent_inode;
    if (name[0] != 0) {
        uint8_t type;
        rc = lookup_entry_in_dir(parent_inode, name, &new_inode, &type);
        if (rc != 0) {
            current_color = 0xC;
            if (rc == 2) out("Error: Directory not found.\n", ctx);
            else out("Error: Filesystem error.\n", ctx);
            current_color = 0xF;
            return;
        }
        if (type != EXT2_FT_DIR) {
            current_color = 0xC;
            out("Error: Not a directory.\n", ctx);
            current_color = 0xF;
            return;
        }
    }

    cwd_inode = new_inode;
    
    // Update path
    if (target[0] == '/') {
        str_copy(cwd_path, target);
    } else {
        int len = str_len(cwd_path);
        if (len > 1 && cwd_path[len-1] != '/') {
            cwd_path[len] = '/';
            cwd_path[len+1] = 0;
        }
        // Append target
        char *d = cwd_path;
        while (*d) d++;
        const char *s = target;
        while (*s) *d++ = *s++;
        *d = 0;
    }
    path_canonicalize(cwd_path);
}

static void cmd_ls(int argc, char *argv[], const char *input, OutputFn out, void *ctx) {
    (void)input;
    uint32_t parent_inode = cwd_inode;
    char name[64];
    name[0] = 0;

    if (argc >= 2) {
        int rc = resolve_parent(argv[1], &parent_inode, name);
        if (rc != 0) {
            current_color = 0xC;
            if (rc == -4) out("Error: Not a directory component.\n", ctx);
            else if (rc == 2) out("Error: Directory not found.\n", ctx);
            else out("Error: Invalid path.\n", ctx);
            current_color = 0xF;
            return;
        }
        if (name[0] != 0) {
            uint8_t type;
            uint32_t next_inode;
            rc = lookup_entry_in_dir(parent_inode, name, &next_inode, &type);
            if (rc != 0) {
                current_color = 0xC;
                out("Error: Directory not found.\n", ctx);
                current_color = 0xF;
                return;
            }
            if (type != EXT2_FT_DIR) {
                current_color = 0xC;
                out("Error: Not a directory.\n", ctx);
                current_color = 0xF;
                return;
            }
            parent_inode = next_inode;
            name[0] = 0; 
        }
    }

    char dir_buf[BLOCK_SIZE];
    struct EXT2DriverRequest req = {
        .buf = dir_buf, .name = (name[0] ? name : NULL), .name_len = (uint8_t)str_len(name),
        .parent_inode = parent_inode, .buffer_size = sizeof(dir_buf), .is_directory = true
    };

    int32_t rc = sys_ext2_read_dir(&req);
    if (rc != 0) {
        current_color = 0xC;
        if (rc == 1) out("Error: Not a directory.\n", ctx);
        else if (rc == 2) out("Error: Directory not found.\n", ctx);
        else if (rc == 3) out("Error: Invalid parent directory.\n", ctx);
        else out("Error: Filesystem error.\n", ctx);
        current_color = 0xF;
        return;
    }

    current_color = 0x9; 
    out(".  ", ctx);
    out("..  ", ctx);
    current_color = 0xF;

    uint32_t off = 0;
    while (off + sizeof(struct EXT2DirectoryEntry) <= BLOCK_SIZE) {
        struct EXT2DirectoryEntry *e = (struct EXT2DirectoryEntry *)((uint8_t *)dir_buf + off);
        if (e->rec_len < sizeof(struct EXT2DirectoryEntry) || e->rec_len == 0) break;

        if (e->inode != 0 && e->name_len > 0) {
            char entry_name[64];
            dirent_get_name(e, entry_name, sizeof(entry_name));
            
            if (!is_dot(entry_name, e->name_len) && !is_dotdot(entry_name, e->name_len)) {
                if (e->file_type == EXT2_FT_DIR) current_color = 0x9; // Blue
                else current_color = 0xF; // White

                out(entry_name, ctx);
                out("  ", ctx);
            }
        }
        off += e->rec_len;
    }
    current_color = 0xF;
    out("\n", ctx);
}

static void cmd_mkdir(int argc, char *argv[], const char *input, OutputFn out, void *ctx) {
    (void)input;
    if (argc < 2) {
        current_color = 0xC;
        out("Error: Missing operand.\n", ctx);
        current_color = 0xF;
        return;
    }

    uint32_t parent_inode;
    char name[64];
    int rc = resolve_parent(argv[1], &parent_inode, name);
    if (rc != 0) {
        current_color = 0xC;
        if (rc == -4) out("Error: Not a directory component.\n", ctx);
        else if (rc == 2) out("Error: Directory not found.\n", ctx);
        else out("Error: Invalid path.\n", ctx);
        current_color = 0xF;
        return;
    }

    uint8_t nlen = (uint8_t)str_len(name);
    if (nlen == 0) {
        current_color = 0xC;
        out("Error: Invalid name.\n", ctx);
        current_color = 0xF;
        return;
    }

    struct EXT2DriverRequest req = {
        .buf = NULL, .name = name, .name_len = nlen,
        .parent_inode = parent_inode, .buffer_size = 0, .is_directory = true
    };

    rc = sys_ext2_write(&req);
    if (rc != 0) {
        current_color = 0xC;
        if (rc == 1) out("Error: Directory or file already exists.\n", ctx);
        else if (rc == 2) out("Error: Invalid parent directory.\n", ctx);
        else out("Error: Filesystem error.\n", ctx);
        current_color = 0xF;
    }
}

static void cmd_cat(int argc, char *argv[], const char *input, OutputFn out, void *ctx) {
    if (argc >= 2) {
        uint32_t parent_inode;
        char name[64];
        int rc = resolve_parent(argv[1], &parent_inode, name);
        if (rc != 0) {
            current_color = 0xC;
            if (rc == -4) out("Error: Not a directory component.\n", ctx);
            else if (rc == 2) out("Error: Directory not found.\n", ctx);
            else out("Error: Invalid path.\n", ctx);
            current_color = 0xF;
            return;
        }
        if (name[0] == 0) {
            current_color = 0xC;
            out("Error: Is a directory.\n", ctx);
            current_color = 0xF;
            return;
        }

        static char file_buf[2048];
        for (uint32_t i = 0; i < sizeof(file_buf); i++) file_buf[i] = 0;

        struct EXT2DriverRequest req = {
            .buf = file_buf, .name = name, .name_len = (uint8_t)str_len(name),
            .parent_inode = parent_inode, .buffer_size = sizeof(file_buf), .is_directory = false
        };

        rc = sys_ext2_read(&req);
        if (rc == 0) {
            int l = str_len(file_buf);
            out(file_buf, ctx);
            if (l == 0 || file_buf[l - 1] != '\n') out("\n", ctx);
        } else {
            current_color = 0xC;
            if (rc == 1) out("Error: Not a file.\n", ctx);
            else if (rc == 2) out("Error: File too large.\n", ctx);
            else if (rc == 3) out("Error: File not found.\n", ctx);
            else if (rc == 4) out("Error: Invalid parent directory.\n", ctx);
            else out("Error: Unknown error.\n", ctx);
            current_color = 0xF;
        }
        return;
    }

    if (!input) {
        current_color = 0xC;
        out("Error: No input (use file or pipeline).\n", ctx);
        current_color = 0xF;
        return;
    }
    out(input, ctx);
}

static void cmd_cp(int argc, char *argv[], const char *input, OutputFn out, void *ctx) {
    (void)input;
    if (argc < 3) {
        current_color = 0xC;
        out("Error: Usage: cp <src> <dst>\n", ctx);
        current_color = 0xF;
        return;
    }

    uint32_t src_parent, dst_parent;
    char src_name[64], dst_name[64];
    int rc;

    rc = resolve_parent(argv[1], &src_parent, src_name);
    if (rc != 0) {
        current_color = 0xC;
        out("Error: Invalid source path.\n", ctx);
        current_color = 0xF;
        return;
    }
    if (src_name[0] == 0) {
        current_color = 0xC;
        out("Error: Source is a directory.\n", ctx);
        current_color = 0xF;
        return;
    }

    rc = resolve_parent(argv[2], &dst_parent, dst_name);
    if (rc != 0) {
        current_color = 0xC;
        out("Error: Invalid destination path.\n", ctx);
        current_color = 0xF;
        return;
    }
    if (dst_name[0] == 0) {
        current_color = 0xC;
        out("Error: Destination is a directory.\n", ctx);
        current_color = 0xF;
        return;
    }

    static char buf[OUTPUT_BUF_SIZE];
    struct EXT2DriverRequest rreq = {
        .buf = buf, .name = src_name, .name_len = (uint8_t)str_len(src_name),
        .parent_inode = src_parent, .buffer_size = sizeof(buf), .is_directory = false
    };

    rc = sys_ext2_read(&rreq);
    if (rc != 0) {
        current_color = 0xC;
        if (rc == 3) out("Error: Source file not found.\n", ctx);
        else if (rc == 1) out("Error: Source is not a file.\n", ctx);
        else if (rc == 2) out("Error: File too large.\n", ctx);
        else out("Error: Read error.\n", ctx);
        current_color = 0xF;
        return;
    }

    uint32_t size = (uint32_t)str_len(buf);
    struct EXT2DriverRequest wreq = {
        .buf = buf, .name = dst_name, .name_len = (uint8_t)str_len(dst_name),
        .parent_inode = dst_parent, .buffer_size = size, .is_directory = false
    };

    rc = sys_ext2_write(&wreq);
    if (rc != 0) {
        current_color = 0xC;
        if (rc == 1) out("Error: Destination already exists.\n", ctx);
        else if (rc == 2) out("Error: Invalid parent directory.\n", ctx);
        else out("Error: Write error.\n", ctx);
        current_color = 0xF;
    }
}

static void cmd_rm(int argc, char *argv[], const char *input, OutputFn out, void *ctx) {
    (void)input;
    if (argc < 2) {
        current_color = 0xC;
        out("Error: Missing operand.\n", ctx);
        current_color = 0xF;
        return;
    }

    for (int i = 1; i < argc; i++) {
        uint32_t parent_inode;
        char name[64];
        int rc = resolve_parent(argv[i], &parent_inode, name);
        if (rc != 0) {
            current_color = 0xC;
            out("Error: Invalid path.\n", ctx);
            current_color = 0xF;
            continue;
        }
        if (name[0] == 0) {
            current_color = 0xC;
            out("Error: Cannot remove root or directory itself.\n", ctx);
            current_color = 0xF;
            continue;
        }

        struct EXT2DriverRequest req = {
            .buf = NULL, .name = name, .name_len = (uint8_t)str_len(name),
            .parent_inode = parent_inode, .buffer_size = 0, .is_directory = false
        };

        rc = sys_ext2_delete(&req);
        if (rc != 0) {
            current_color = 0xC;
            if (rc == 1) { out("Error: File not found: ", ctx); out(name, ctx); out("\n", ctx); }
            else if (rc == 2) out("Error: Cannot remove directory (not empty?).\n", ctx);
            else if (rc == 3) out("Error: Invalid parent directory.\n", ctx);
            else out("Error: Filesystem error.\n", ctx);
            current_color = 0xF;
        }
    }
}

static void cmd_mv(int argc, char *argv[], const char *input, OutputFn out, void *ctx) {
    (void)input;
    if (argc < 3) {
        current_color = 0xC;
        out("Error: Usage: mv <src> <dst>\n", ctx);
        current_color = 0xF;
        return;
    }

    uint32_t src_parent, dst_parent;
    char src_name[64], dst_name[64];
    int rc;

    rc = resolve_parent(argv[1], &src_parent, src_name);
    if (rc != 0 || src_name[0] == 0) {
        current_color = 0xC;
        out("Error: Invalid source path.\n", ctx);
        current_color = 0xF;
        return;
    }

    rc = resolve_parent(argv[2], &dst_parent, dst_name);
    if (rc != 0 || dst_name[0] == 0) {
        current_color = 0xC;
        out("Error: Invalid destination path.\n", ctx);
        current_color = 0xF;
        return;
    }

    static char buf[OUTPUT_BUF_SIZE];
    struct EXT2DriverRequest rreq = {
        .buf = buf, .name = src_name, .name_len = (uint8_t)str_len(src_name),
        .parent_inode = src_parent, .buffer_size = sizeof(buf), .is_directory = false
    };

    rc = sys_ext2_read(&rreq);
    if (rc != 0) {
        current_color = 0xC;
        if (rc == 3) out("Error: Source not found.\n", ctx);
        else if (rc == 1) out("Error: Source is not a file (directory move not supported).\n", ctx);
        else if (rc == 2) out("Error: File too large.\n", ctx);
        else out("Error: Read error.\n", ctx);
        current_color = 0xF;
        return;
    }

    uint32_t size = (uint32_t)str_len(buf);
    struct EXT2DriverRequest wreq = {
        .buf = buf, .name = dst_name, .name_len = (uint8_t)str_len(dst_name),
        .parent_inode = dst_parent, .buffer_size = size, .is_directory = false
    };

    rc = sys_ext2_write(&wreq);
    if (rc != 0) {
        current_color = 0xC;
        if (rc == 1) out("Error: Destination already exists.\n", ctx);
        else if (rc == 2) out("Error: Invalid parent directory.\n", ctx);
        else out("Error: Write error.\n", ctx);
        current_color = 0xF;
        return;
    }

    struct EXT2DriverRequest dreq = {
        .buf = NULL, .name = src_name, .name_len = (uint8_t)str_len(src_name),
        .parent_inode = src_parent, .buffer_size = 0, .is_directory = false
    };

    if (sys_ext2_delete(&dreq) != 0) {
        current_color = 0xC;
        out("Error: Warning: New file created, but failed to delete old.\n", ctx);
        current_color = 0xF;
    }
}

static void cmd_find(int argc, char *argv[], const char *input, OutputFn out, void *ctx) {
    (void)input;
    if (argc < 2) {
        current_color = 0xC;
        out("Error: Missing name to search.\n", ctx);
        current_color = 0xF;
        return;
    }
    // Spec says "entire file system", so start from root
    find_recursive(2, "", argv[1], out, ctx);
}

static void cmd_grep(int argc, char *argv[], const char *input, OutputFn out, void *ctx) {
    if (argc < 2) {
        current_color = 0xC;
        out("Error: Missing PATTERN.\n", ctx);
        current_color = 0xF;
        return;
    }

    const char *pattern = argv[1];
    const char *text_to_search = input;
    static char file_buf[2048]; // Buffer for file content if needed

    if (argc >= 3) {
        // grep PATTERN <file>
        uint32_t parent;
        char name[64];
        int rc = resolve_parent(argv[2], &parent, name);
        if (rc != 0 || name[0] == 0) {
            current_color = 0xC;
            out("Error: Invalid file path.\n", ctx);
            current_color = 0xF;
            return;
        }
        
        for (uint32_t i = 0; i < sizeof(file_buf); i++) file_buf[i] = 0;
        struct EXT2DriverRequest req = {
            .buf = file_buf, .name = name, .name_len = (uint8_t)str_len(name),
            .parent_inode = parent, .buffer_size = sizeof(file_buf), .is_directory = false
        };
        
        rc = sys_ext2_read(&req);
        if (rc != 0) {
            current_color = 0xC;
            out("Error: Cannot read file.\n", ctx);
            current_color = 0xF;
            return;
        }
        text_to_search = file_buf;
    }

    if (!text_to_search) {
        current_color = 0xC;
        out("Error: No input provided.\n", ctx);
        current_color = 0xF;
        return;
    }

    const char *line_start = text_to_search;
    const char *p = text_to_search;
    while (1) {
        if (*p == '\n' || *p == '\0') {
            int len = p - line_start;
            if (len > 0 && contains_substr(line_start, len, pattern)) {
                for (int i = 0; i < len; i++) {
                    char tmp[2] = { line_start[i], 0 };
                    out(tmp, ctx);
                }
                out("\n", ctx);
            }
            if (*p == '\0') break;
            p++;
            line_start = p;
        } else {
            p++;
        }
    }
}

static void cmd_touch(int argc, char *argv[], const char *input, OutputFn out, void *ctx) {
    (void)input;
    if (argc < 2) {
        current_color = 0xC;
        out("Error: Missing operand.\n", ctx);
        current_color = 0xF;
        return;
    }

    for (int i = 1; i < argc; i++) {
        uint32_t parent_inode;
        char name[64];
        int rc = resolve_parent(argv[i], &parent_inode, name);
        if (rc != 0) {
            current_color = 0xC;
            out("Error: Invalid path.\n", ctx);
            current_color = 0xF;
            continue;
        }
        if (name[0] == 0) {
            current_color = 0xC;
            out("Error: Invalid name.\n", ctx);
            current_color = 0xF;
            continue;
        }

        char dummy[2] = { '\n', '\0' };
        struct EXT2DriverRequest req = {
            .buf = dummy, .name = name, .name_len = (uint8_t)str_len(name),
            .parent_inode = parent_inode, .buffer_size = 1, .is_directory = false
        };

        rc = sys_ext2_write(&req);
        if (rc != 0) {
            current_color = 0xC;
            if (rc == 1) { out("Error: File already exists: ", ctx); out(name, ctx); out("\n", ctx); }
            else if (rc == 2) out("Error: Invalid parent directory.\n", ctx);
            else out("Error: Filesystem error.\n", ctx);
            current_color = 0xF;
        }
    }
}

static void cmd_writefile(int argc, char *argv[], const char *input, OutputFn out, void *ctx) {
    if (argc < 2) {
        current_color = 0xC;
        out("Error: Usage: write <filename>\n", ctx);
        current_color = 0xF;
        return;
    }

    uint32_t parent_inode;
    char name[64];
    int rc = resolve_parent(argv[1], &parent_inode, name);
    if (rc != 0) {
        current_color = 0xC;
        out("Error: Invalid path.\n", ctx);
        current_color = 0xF;
        return;
    }
    if (name[0] == 0) {
        current_color = 0xC;
        out("Error: Invalid name.\n", ctx);
        current_color = 0xF;
        return;
    }

    const char *src = input;
    static char buf[OUTPUT_BUF_SIZE];

    if (!src || src[0] == '\0') {
        out("Enter file contents. End with a single '.' on a line.\n", ctx);
        uint32_t pos = 0;
        while (1) {
            if (pos + 2 >= OUTPUT_BUF_SIZE) {
                current_color = 0xC;
                out("Error: Internal buffer full, stopping input.\n", ctx);
                current_color = 0xF;
                break;
            }
            char line[MAX_INPUT];
            read_line(line, MAX_INPUT);
            if (line[0] == '.' && line[1] == '\0') break;
            int l = str_len(line);
            for (int i = 0; i < l && pos + 1 < OUTPUT_BUF_SIZE; i++) buf[pos++] = line[i];
            if (pos + 1 < OUTPUT_BUF_SIZE) buf[pos++] = '\n';
        }
        buf[pos] = '\0';
        src = buf;
    }

    uint32_t size = (uint32_t)str_len(src);
    if (size == 0) {
        buf[0] = '\n'; buf[1] = '\0';
        src = buf; size = 1;
    }

    struct EXT2DriverRequest req = {
        .buf = (void *)src, .name = name, .name_len = (uint8_t)str_len(name),
        .parent_inode = parent_inode, .buffer_size = size, .is_directory = false
    };

    rc = sys_ext2_write(&req);
    if (rc == 0) {
        out("write: ok\n", ctx);
        return;
    }

    if (rc == 1) {
        struct EXT2DriverRequest dreq = {
            .buf = NULL, .name = name, .name_len = (uint8_t)str_len(name),
            .parent_inode = parent_inode, .buffer_size = 0, .is_directory = false
        };

        if (sys_ext2_delete(&dreq) != 0) {
            current_color = 0xC;
            out("Error: Cannot overwrite (failed to delete existing file).\n", ctx);
            current_color = 0xF;
            return;
        }

        rc = sys_ext2_write(&req);
        if (rc == 0) {
            out("Success: File overwritten.\n", ctx);
        } else {
            current_color = 0xC;
            if (rc == 2) out("Error: Invalid parent directory after overwrite.\n", ctx);
            else out("Error: Filesystem error after overwrite.\n", ctx);
            current_color = 0xF;
        }
        return;
    }

    current_color = 0xC;
    if (rc == 2) out("Error: Invalid parent directory.\n", ctx);
    else out("Error: Filesystem error.\n", ctx);
    current_color = 0xF;
}

static void cmd_scrollup(int argc, char *argv[], const char *input, OutputFn out, void *ctx) {
    (void)argc; (void)argv; (void)input;
    if (scrollback_len == 0) {
        current_color = 0xC;
        out("Error: No history.\n", ctx);
        current_color = 0xF;
        return;
    }
    const uint16_t step = 10;
    if (scroll_view_pos > step) scroll_view_pos = (uint16_t)(scroll_view_pos - step);
    else scroll_view_pos = 0;
    print_scrollback_window(out, ctx);
}

static void cmd_scrolldown(int argc, char *argv[], const char *input, OutputFn out, void *ctx) {
    (void)argc; (void)argv; (void)input;
    if (scrollback_len == 0) {
        current_color = 0xC;
        out("Error: No history.\n", ctx);
        current_color = 0xF;
        return;
    }
    const uint16_t step = 10;
    if (scroll_view_pos + step < scrollback_len) scroll_view_pos = (uint16_t)(scroll_view_pos + step);
    else scroll_view_pos = scrollback_len;
    print_scrollback_window(out, ctx);
}

static void cmd_help(int argc, char *argv[], const char *input, OutputFn out, void *ctx) {
    (void)argc; (void)argv; (void)input;
    out("Available commands:\n", ctx);
    out("  cd <dir>       Change current directory\n", ctx);
    out("  ls             List directory contents\n", ctx);
    out("  mkdir <name>   Create a new directory\n", ctx);
    out("  cat <file>     Display file contents\n", ctx);
    out("  cp <src> <dst> Copy a file\n", ctx);
    out("  rm <name>      Remove a file\n", ctx);
    out("  mv <src> <dst> Move or rename a file\n", ctx);
    out("  find <name>    Search for files recursively\n", ctx);
    out("  grep <pat>     Search for pattern in input\n", ctx);
    out("  echo <text>    Display text\n", ctx);
    out("  touch <name>   Create an empty file\n", ctx);
    out("  write <name>   Create a file with content\n", ctx);
    out("  scrollup       Scroll output up\n", ctx);
    out("  scrolldown     Scroll output down\n", ctx);
    out("  help           Show this help message\n", ctx);
    out("  exit           Exit the shell\n", ctx);
    out("\n", ctx);
    out("Pipeline supported, e.g.:\n", ctx);
    out("  ls | grep txt\n", ctx);
}

/* Command Dispatcher */
static void run_command(int argc, char *argv[], const char *input, OutputFn out, void *ctx) {
    if (argc == 0) return;

    if (str_eq(argv[0], "echo")) cmd_echo(argc, argv, input, out, ctx);
    else if (str_eq(argv[0], "cd")) cmd_cd(argc, argv, input, out, ctx);
    else if (str_eq(argv[0], "ls")) cmd_ls(argc, argv, input, out, ctx);
    else if (str_eq(argv[0], "mkdir")) cmd_mkdir(argc, argv, input, out, ctx);
    else if (str_eq(argv[0], "cat")) cmd_cat(argc, argv, input, out, ctx);
    else if (str_eq(argv[0], "cp")) cmd_cp(argc, argv, input, out, ctx);
    else if (str_eq(argv[0], "rm")) cmd_rm(argc, argv, input, out, ctx);
    else if (str_eq(argv[0], "mv")) cmd_mv(argc, argv, input, out, ctx);
    else if (str_eq(argv[0], "find")) cmd_find(argc, argv, input, out, ctx);
    else if (str_eq(argv[0], "grep")) cmd_grep(argc, argv, input, out, ctx);
    else if (str_eq(argv[0], "touch")) cmd_touch(argc, argv, input, out, ctx);
    else if (str_eq(argv[0], "write")) cmd_writefile(argc, argv, input, out, ctx);
    else if (str_eq(argv[0], "scrollup")) cmd_scrollup(argc, argv, input, out, ctx);
    else if (str_eq(argv[0], "scrolldown")) cmd_scrolldown(argc, argv, input, out, ctx);
    else if (str_eq(argv[0], "help")) cmd_help(argc, argv, input, out, ctx);
    else if (str_eq(argv[0], "exit")) {
        out("Bye.\n", ctx);
        sys_exit();
    }
    else if (str_eq(argv[0], "exec")) cmd_exec(argc, argv, input, out, ctx);
    else if (str_eq(argv[0], "kill")) cmd_kill(argc, argv, input, out, ctx);
    else if (str_eq(argv[0], "ps"))   cmd_ps(argc, argv, input, out, ctx);
    else {
        current_color = 0xC;
        out("Error: Unknown command: ", ctx);
        out(argv[0], ctx);
        out("\n", ctx);
        current_color = 0xF;
    }
}

// ---- New Command Implementations ----

static int32_t sys_exec(struct EXT2DriverRequest *req) {
    int32_t ret;
    syscall(9, (uint32_t)req, (uint32_t)&ret, 0);
    return ret;
}

static int32_t sys_kill(int32_t pid) {
    int32_t ret;
    syscall(11, (uint32_t)pid, (uint32_t)&ret, 0);
    return ret;
}

static int parse_int(const char *s) {
    int res = 0;
    while (*s) {
        if (*s < '0' || *s > '9') return -1;
        res = res * 10 + (*s - '0');
        s++;
    }
    return res;
}

static void cmd_exec(int argc, char *argv[], const char *input, OutputFn out, void *ctx) {
    (void)input;
    if (argc < 2) {
        current_color = 0xC;
        out("Error: Usage: exec <filename>\n", ctx);
        current_color = 0xF;
        return;
    }

    uint32_t parent_inode;
    char name[64];
    int rc = resolve_parent(argv[1], &parent_inode, name);
    if (rc != 0 || name[0] == 0) {
        current_color = 0xC;
        out("Error: Invalid path.\n", ctx);
        current_color = 0xF;
        return;
    }

    // Dummy buffer for executable reading (kernel handles it, but request struct needs buffer pointer?)
    // process_create_user_process allocates its own buffer.
    // But it uses 'read(request)'. 'read' uses req->buf.
    // Wait! process_create_user_process calls 'read(request)'?
    // Review process.c:
    // It allocates 'void *ptr = (void*)0'.
    // Then req.buf = ptr.
    // req.buffer_size = count * 4096.
    // It MODIFIES the passed request struct.
    // So we just need to pass metadata (parent, name).
    // The kernel implementation overrides buf and buffer_size.
    
    struct EXT2DriverRequest req = {
        .buf = NULL, .name = name, .name_len = (uint8_t)str_len(name),
        .parent_inode = parent_inode, .buffer_size = 0, .is_directory = false
    };

    int32_t ret_pid = sys_exec(&req);
    if (ret_pid > 0) {
        out("Process created. PID: ", ctx);
        // Print PID (simple int to string)
        char buf[16];
        int i = 0;
        int n = ret_pid;
        if (n == 0) buf[i++] = '0';
        else {
            while (n > 0) {
                buf[i++] = (n % 10) + '0';
                n /= 10;
            }
        }
        // Reverse
        for (int j=0; j<i/2; j++) {
            char t = buf[j];
            buf[j] = buf[i-1-j];
            buf[i-1-j] = t;
        }
        buf[i] = 0;
        out(buf, ctx);
        out("\n", ctx);
    } else {
        current_color = 0xC;
        out("Error: Execution failed.\n", ctx);
        current_color = 0xF;
    }
}

static void cmd_kill(int argc, char *argv[], const char *input, OutputFn out, void *ctx) {
    (void)input;
    if (argc < 2) {
        current_color = 0xC;
        out("Error: Usage: kill <pid>\n", ctx);
        current_color = 0xF;
        return;
    }
    
    int pid = parse_int(argv[1]);
    if (pid <= 0) {
        current_color = 0xC;
        out("Error: Invalid PID.\n", ctx);
        current_color = 0xF;
        return;
    }

    if (sys_kill((int32_t)pid)) {
        out("Process killed.\n", ctx);
    } else {
        current_color = 0xC;
        out("Error: Failed to kill process (not found?).\n", ctx);
        current_color = 0xF;
    }
}

static void cmd_ps(int argc, char *argv[], const char *input, OutputFn out, void *ctx) {
    (void)argc; (void)argv; (void)input;
    out("PID   State\n", ctx);
    out("TODO: Implement sys_ps\n", ctx);
}

static void execute_line(char *line) {
    char *segments[MAX_PIPE_STAGES];
    int nseg = parse_pipeline(line, segments, MAX_PIPE_STAGES);
    if (nseg <= 0) return;

    if (nseg == 1) {
        char *argv[MAX_ARGS];
        int argc = tokenize(segments[0], argv, MAX_ARGS);
        if (argc == 0) return;
        run_command(argc, argv, NULL, out_screen, NULL);
        return;
    }

    static char pipe_buf1[OUTPUT_BUF_SIZE];
    static char pipe_buf2[OUTPUT_BUF_SIZE];

    StringBuf bufA, bufB;
    sb_init(&bufA, pipe_buf1, OUTPUT_BUF_SIZE);
    sb_init(&bufB, pipe_buf2, OUTPUT_BUF_SIZE);

    const char *input = NULL;
    StringBuf *curOut  = &bufA;
    StringBuf *lastOut = NULL;

    for (int i = 0; i < nseg; i++) {
        char *argv[MAX_ARGS];
        int argc = tokenize(segments[i], argv, MAX_ARGS);
        if (argc == 0) continue;

        sb_clear(curOut);
        run_command(argc, argv, input, out_buffer, curOut);

        lastOut = curOut;
        input   = curOut->data;
        curOut  = (curOut == &bufA) ? &bufB : &bufA;
    }

    if (lastOut && lastOut->len > 0) {
        out_screen(lastOut->data, NULL);
        if (lastOut->data[lastOut->len - 1] != '\n')
            out_screen("\n", NULL);
    }
}

int main(void) {
    sys_keyboard_activate();
    sys_puts("Welcome to factOS!\n", 0xA, 0x0);
    sys_puts("Type 'help' for available commands.\n\n", 0xF, 0x0);

    char line[MAX_INPUT];
    scrollback_len   = 0;
    scrollback_start = 0;
    scroll_view_pos  = 0;
    current_line_len = 0;
    current_line_buf[0] = '\0';

    while (true) {
        sys_puts("factOS:", 0xA, 0x0);
        sys_puts(cwd_path, 0xB, 0x0);
        sys_puts("$ ", 0xF, 0x0);

        current_color = 0xF;
        read_line(line, MAX_INPUT);
        if (line[0] == 0) continue;

        history_add(line);
        execute_line(line);
    }
    return 0;
}
