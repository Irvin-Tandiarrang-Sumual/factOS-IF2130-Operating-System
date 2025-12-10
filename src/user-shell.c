#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "header/filesystem/ext2.h"

#define BLOCK_COUNT 64
#define READ_BUF_SIZE (BLOCK_SIZE * BLOCK_COUNT)
#define MAX_PATH_LEN 256
#define MAX_NAME_LEN 255
#define ROOT_DIR_INODE 1

typedef struct {
    char *data;
    int len;
    int cap;
} Buf;

/* xtring.h helpers */
static int ks_strlen(const char *s) {
    int i = 0;
    if (!s) return 0;
    while (s[i]) ++i;
    return i;
}
static int ks_strcmp(const char *a, const char *b) {
    if (!a) a = "";
    if (!b) b = "";
    while (*a && *a == *b) { ++a; ++b; }
    return (unsigned char)*a - (unsigned char)*b;
}
static char *ks_strcpy(char *dst, const char *src) {
    char *ret = dst;
    while ((*dst++ = *src++));
    return ret;
}
static char *ks_strncpy(char *dst, const char *src, int n) {
    int i = 0;
    for (; i < n && src[i]; ++i) dst[i] = src[i];
    for (; i < n; ++i) dst[i] = 0;
    return dst;
}
static char *ks_strncat(char *dst, const char *src, int n) {
    char *p = dst;
    while (*p) ++p;
    int i = 0;
    while (i < n && src[i]) { *p++ = src[i++]; }
    *p = 0;
    return dst;
}
static void *ks_memcpy(void *d, const void *s, int n) {
    unsigned char *dst = (unsigned char*)d;
    const unsigned char *src = (const unsigned char*)s;
    for (int i = 0; i < n; ++i) dst[i] = src[i];
    return d;
}
static int ks_memcmp(const void *a, const void *b, int n) {
    const unsigned char *pa = (const unsigned char*)a;
    const unsigned char *pb = (const unsigned char*)b;
    for (int i = 0; i < n; ++i) {
        if (pa[i] != pb[i]) return pa[i] - pb[i];
    }
    return 0;
}
static void *ks_memset(void *dst, int value, int n) {
    unsigned char *p = (unsigned char*)dst;
    for (int i = 0; i < n; ++i) p[i] = (unsigned char)value;
    return dst;
}

static void buf_init(Buf *buf, char *data, int cap) {
    buf->data = data;
    buf->len = 0;
    buf->cap = cap;
    if (buf->data && buf->cap > 0)
        buf->data[0] = 0;
}

static void buf_clear(Buf *buf) {
    if (!buf || !buf->data) return;
    buf->len = 0;
    buf->data[0] = 0;
}

static void buf_append(Buf *buf, const char *text) {
    if (!buf || !buf->data || !text) return;
    int text_len = ks_strlen(text);
    for (int i = 0; i < text_len && buf->len + 1 < buf->cap; ++i) {
        buf->data[buf->len++] = text[i];
    }
    buf->data[buf->len] = 0;
}

static int split_pipeline(char *line, char **stages, int max) {
    int count = 0;
    char *p = line;
    while (*p && count < max) {
        while (*p == ' ' || *p == '\t') ++p;
        if (!*p) break;
        stages[count++] = p;
        while (*p && *p != '|') ++p;
        if (*p == '|') {
            *p = 0;
            ++p;
        }
    }
    return count;
}

static void parse_cmd(char *line, char *name, int name_sz, char *arg, int arg_sz) {
    while (*line == ' ') ++line;
    int i = 0;
    while (line[i] && line[i] != ' ' && i < name_sz - 1) {
        name[i] = line[i];
        ++i;
    }
    name[i] = 0;
    while (line[i] == ' ') ++i;
    int a = 0;
    while (line[i] && a < arg_sz - 1) {
        arg[a++] = line[i++];
    }
    arg[a] = 0;
}

void syscall(uint32_t eax, uint32_t ebx, uint32_t ecx, uint32_t edx) {
    __asm__ volatile("mov %0, %%ebx" : /* <Empty> */ : "r"(ebx));
    __asm__ volatile("mov %0, %%ecx" : /* <Empty> */ : "r"(ecx));
    __asm__ volatile("mov %0, %%edx" : /* <Empty> */ : "r"(edx));
    __asm__ volatile("mov %0, %%eax" : /* <Empty> */ : "r"(eax));
    __asm__ volatile("int $0x30");
}

static void k_putc(char c) {
    syscall(6, (uint32_t)&c, 1, 0x0F);
}

static void k_puts(const char *str) {
    if (!str) return;
    uint32_t len = ks_strlen(str);
    if (len == 0) return;
    syscall(6, (uint32_t)str, len, 0x0F);
}

static char k_getc(void) {
    char c = 0;
    syscall(4, (uint32_t)&c, 0, 0);
    return c;
}

static void k_enable_keyboard(void) {
    syscall(7, 0, 0, 0);
}

static int sys_ext2_read_file(struct EXT2DriverRequest *req) {
    int8_t status = 0;
    syscall(0, (uint32_t)req, (uint32_t)&status, 0);
    return status;
}

static int sys_ext2_read_directory(struct EXT2DriverRequest *req) {
    int8_t status = 0;
    syscall(1, (uint32_t)req, (uint32_t)&status, 0);
    return status;
}


static void prompt_print(const char *cwd) {
    k_puts(cwd);
    k_puts("$ ");
}

static char *trim(char *s) {
    while (*s && (*s == ' ' || *s == '\t')) ++s;
    char *end = s + ks_strlen(s) - 1;
    while (end >= s && (*end == ' ' || *end == '\t' || *end == '\r' || *end == '\n')) { *end = 0; --end; }
    return s;
}

struct PathInfo {
    char absolute[MAX_PATH_LEN];
    uint32_t parent_inode;
    uint32_t target_inode;
    uint8_t target_type;
    char name[MAX_NAME_LEN + 1];
    uint8_t name_len;
    bool is_root;
};

static void normalize_path(char *path, int buf_size) {
    if (!path || buf_size <= 0) return;
    char result[MAX_PATH_LEN];
    int res_len = 0;
    result[res_len++] = '/';
    result[res_len] = 0;
    const char *p = path;
    while (*p == '/') ++p;
    while (*p) {
        char segment[MAX_NAME_LEN + 1];
        int len = 0;
        while (*p && *p != '/' && len < MAX_NAME_LEN) segment[len++] = *p++;
        segment[len] = 0;
        while (*p == '/') ++p;
        if (len == 0 || ks_strcmp(segment, ".") == 0) continue;
        if (ks_strcmp(segment, "..") == 0) {
            if (res_len > 1) {
                res_len--;
                while (res_len > 0 && result[res_len - 1] != '/') res_len--;
                result[res_len] = 0;
            }
            continue;
        }
        if (res_len > 1 && res_len < MAX_PATH_LEN - 1)
            result[res_len++] = '/';
        for (int i = 0; i < len && res_len < MAX_PATH_LEN - 1; ++i) {
            result[res_len++] = segment[i];
        }
        result[res_len] = 0;
    }
    if (res_len == 0) {
        result[res_len++] = '/';
        result[res_len] = 0;
    }
    ks_strncpy(path, result, buf_size - 1);
    path[buf_size - 1] = 0;
}

static void build_absolute_path(const char *cwd, const char *input, char *out, int buf_size) {
    if (!out || buf_size <= 0) return;
    if (input && input[0] == '/') {
        ks_strncpy(out, input, buf_size - 1);
    } else if (!input || input[0] == 0) {
        ks_strncpy(out, cwd, buf_size - 1);
    } else {
        ks_strncpy(out, cwd, buf_size - 1);
        int len = ks_strlen(out);
        if (len == 0) {
            out[0] = '/';
            out[1] = 0;
            len = 1;
        }
        if (len > 1 && out[len - 1] != '/') {
            ks_strncat(out, "/", buf_size - len - 1);
        }
        ks_strncat(out, input, buf_size - ks_strlen(out) - 1);
    }
    normalize_path(out, buf_size);
}

static int read_directory_into(uint32_t inode, uint8_t *buffer, uint32_t buf_size, uint32_t *bytes_out) {
    if (!buffer || buf_size == 0) return -1;
    struct EXT2DriverRequest req = {
        .buf = buffer,
        .parent_inode = inode,
        .buffer_size = buf_size,
        .is_directory = true,
    };
    req.bytes_read_or_written = 0;
    ks_memset(buffer, 0, buf_size);
    int status = sys_ext2_read_directory(&req);
    if (bytes_out) *bytes_out = req.bytes_read_or_written;
    return status;
}

static bool lookup_child_inode(uint32_t dir_inode, const char *name, uint8_t name_len, uint32_t *child_inode, uint8_t *file_type) {
    if (!name || name_len == 0) return false;
    static uint8_t dir_buf[READ_BUF_SIZE];
    uint32_t bytes = 0;
    if (read_directory_into(dir_inode, dir_buf, READ_BUF_SIZE, &bytes) != 0) return false;
    if (bytes == 0 || bytes > READ_BUF_SIZE) bytes = READ_BUF_SIZE;
    uint32_t offset = 0;
    while (offset + sizeof(struct EXT2DirectoryEntry) <= bytes) {
        struct EXT2DirectoryEntry *entry = (struct EXT2DirectoryEntry *)(dir_buf + offset);
        if (entry->rec_len == 0) break;
        if (entry->inode != 0 && entry->name_len == name_len) {
            const char *entry_name = (const char *)(entry + 1);
            if (ks_memcmp(entry_name, name, name_len) == 0) {
                if (child_inode) *child_inode = entry->inode;
                if (file_type) *file_type = entry->file_type;
                return true;
            }
        }
        offset += entry->rec_len;
    }
    return false;
}

static bool resolve_absolute_path(const char *abs_path, struct PathInfo *info) {
    if (!abs_path || !info || abs_path[0] != '/') return false;
    uint32_t current_inode = ROOT_DIR_INODE;
    uint32_t parent_inode = ROOT_DIR_INODE;
    uint8_t current_type = EXT2_FT_DIR;
    char last_name[MAX_NAME_LEN + 1] = {0};
    uint8_t last_len = 0;
    const char *p = abs_path;
    while (*p == '/') ++p;
    if (*p == 0) {
        info->target_inode = ROOT_DIR_INODE;
        info->parent_inode = ROOT_DIR_INODE;
        info->target_type = EXT2_FT_DIR;
        info->name_len = 1;
        info->name[0] = '/';
        info->name[1] = 0;
        info->is_root = true;
        return true;
    }
    while (*p) {
        char token[MAX_NAME_LEN + 1];
        int len = 0;
        while (*p && *p != '/' && len < MAX_NAME_LEN) token[len++] = *p++;
        token[len] = 0;
        while (*p == '/') ++p;
        uint32_t child_inode;
        uint8_t child_type;
        if (!lookup_child_inode(current_inode, token, (uint8_t)len, &child_inode, &child_type))
            return false;
        parent_inode = current_inode;
        current_inode = child_inode;
        current_type = child_type;
        ks_strncpy(last_name, token, MAX_NAME_LEN);
        last_len = len;
        if (*p && child_type != EXT2_FT_DIR)
            return false;
    }
    info->target_inode = current_inode;
    info->parent_inode = parent_inode;
    info->target_type = current_type;
    info->name_len = last_len;
    ks_strncpy(info->name, last_name, MAX_NAME_LEN);
    info->name[last_len] = 0;
    info->is_root = false;
    return true;
}

static bool resolve_path_info(const char *cwd, const char *path, struct PathInfo *info) {
    if (!info) return false;
    char temp[MAX_PATH_LEN];
    build_absolute_path(cwd ? cwd : "/", path, temp, MAX_PATH_LEN);
    ks_strncpy(info->absolute, temp, MAX_PATH_LEN - 1);
    info->absolute[MAX_PATH_LEN - 1] = 0;
    return resolve_absolute_path(info->absolute, info);
}

static void cmd_ls(const char *cwd, const char *path) {
    const char *target = (path && path[0]) ? path : cwd;
    struct PathInfo info;
    if (!resolve_path_info(cwd, target, &info)) {
        k_puts("ls: path not found\n");
        return;
    }
    if (info.target_type == EXT2_FT_REG_FILE) {
        if (info.name_len > 0) {
            k_puts(info.name);
        } else {
            k_puts(info.absolute);
        }
        k_putc('\n');
        return;
    }
    static uint8_t dir_buf[READ_BUF_SIZE];
    uint32_t bytes = 0;
    if (read_directory_into(info.target_inode, dir_buf, READ_BUF_SIZE, &bytes) != 0) {
        k_puts("ls: cannot read directory\n");
        return;
    }
    if (bytes == 0 || bytes > READ_BUF_SIZE) bytes = READ_BUF_SIZE;
    uint32_t offset = 0;
    bool printed = false;
    while (offset + sizeof(struct EXT2DirectoryEntry) <= bytes) {
        struct EXT2DirectoryEntry *entry = (struct EXT2DirectoryEntry *)(dir_buf + offset);
        if (entry->rec_len == 0) break;
        if (entry->inode != 0 && entry->name_len > 0) {
            const char *entry_name = (const char *)(entry + 1);
            bool is_self = (entry->name_len == 1 && entry_name[0] == '.');
            bool is_parent = (entry->name_len == 2 && entry_name[0] == '.' && entry_name[1] == '.');
            if (!is_self && !is_parent) {
                char name_buf[MAX_NAME_LEN + 2];
                int len = entry->name_len < MAX_NAME_LEN ? entry->name_len : MAX_NAME_LEN;
                for (int i = 0; i < len; ++i) name_buf[i] = entry_name[i];
                name_buf[len] = 0;
                k_puts(name_buf);
                if (entry->file_type == EXT2_FT_DIR)
                    k_putc('/');
                k_putc('\n');
                printed = true;
            }
        }
        offset += entry->rec_len;
    }
    if (!printed) k_putc('\n');
}

static void cmd_cat(const char *cwd, const char *path) {
    if (!path || path[0] == 0) {
        k_puts("cat: missing operand\n");
        return;
    }
    struct PathInfo info;
    if (!resolve_path_info(cwd, path, &info)) {
        k_puts("cat: file not found\n");
        return;
    }
    if (info.target_type != EXT2_FT_REG_FILE) {
        k_puts("cat: not a file\n");
        return;
    }
    static char file_buf[READ_BUF_SIZE];
    struct EXT2DriverRequest req = {
        .buf = file_buf,
        .name = info.name,
        .name_len = info.name_len,
        .parent_inode = info.parent_inode,
        .buffer_size = READ_BUF_SIZE - 1,
        .is_directory = false,
    };
    req.bytes_read_or_written = 0;
    int status = sys_ext2_read_file(&req);
    if (status != 0) {
        k_puts("cat: read error\n");
        return;
    }
    int len = req.bytes_read_or_written;
    if (len < 0 || len >= READ_BUF_SIZE) len = READ_BUF_SIZE - 1;
    file_buf[len] = 0;
    k_puts(file_buf);
    if (len == 0 || file_buf[len - 1] != '\n')
        k_putc('\n');
}

static int ext2_read_to(char *buf, const char *cwd, const char *path, int max_size) {
    if (!buf || max_size <= 0) return -1;
    struct PathInfo info;
    if (!resolve_path_info(cwd, path, &info)) return -1;
    if (info.target_type != EXT2_FT_REG_FILE) return -1;
    struct EXT2DriverRequest req = {
        .buf = buf,
        .name = info.name,
        .name_len = info.name_len,
        .parent_inode = info.parent_inode,
        .buffer_size = max_size - 1,
        .is_directory = false,
    };
    req.bytes_read_or_written = 0;
    int status = sys_ext2_read_file(&req);
    if (status != 0) return status;
    int len = req.bytes_read_or_written;
    if (len < 0 || len >= max_size) len = max_size - 1;
    buf[len] = 0;
    return 0;
}

static void cmd_grep_from_buf(const char *pattern, Buf *inbuf) {
    if (!pattern || !inbuf || inbuf->len == 0) return;
    char *s = inbuf->data;
    int pos = 0;
    int patlen = ks_strlen(pattern);
    while (pos < inbuf->len) {
        int line_start = pos;
        while (pos < inbuf->len && s[pos] != '\n') ++pos;
        int line_end = pos;
        int line_len = line_end - line_start;
        bool found = false;
        if (line_len >= patlen) {
            for (int i = 0; i + patlen <= line_len; ++i) {
                if (ks_memcmp(&s[line_start + i], pattern, patlen) == 0) { found = true; break; }
            }
        }
        if (found) {
            for (int i = line_start; i < line_end; ++i) k_putc(s[i]);
            k_putc('\n');
        }
        if (pos < inbuf->len && s[pos] == '\n') ++pos;
    }
}

static void run_pipeline(char *line, char *cwd) {
    const int MAX_STAGES = 8;
    char *stages[MAX_STAGES];
    int nst = split_pipeline(line, stages, MAX_STAGES);
    static char bufmem1[READ_BUF_SIZE];
    static char bufmem2[READ_BUF_SIZE];
    Buf inbuf, outbuf;
    buf_init(&inbuf, bufmem1, sizeof bufmem1);
    buf_init(&outbuf, bufmem2, sizeof bufmem2);

    for (int s = 0; s < nst; ++s) {
        char name[64] = {0}, arg[256] = {0};
        parse_cmd(stages[s], name, sizeof name, arg, sizeof arg);

        buf_clear(&outbuf);

        if (name[0] == 0){}
        else if (ks_strcmp(name, "cd") == 0) {
            const char *target = arg[0] ? arg : "/";
            struct PathInfo info;
            if (!resolve_path_info(cwd, target, &info)) {
                k_puts("cd: path not found\n");
            } else if (info.target_type != EXT2_FT_DIR) {
                k_puts("cd: not a directory\n");
            } else {
                ks_strncpy(cwd, info.absolute, 255);
                cwd[255] = 0;
            }
            buf_clear(&inbuf);
        }
        else if (ks_strcmp(name, "ls") == 0) {
            cmd_ls(cwd, arg);
            buf_clear(&inbuf);
        }
        else if (ks_strcmp(name, "cat") == 0) {
            if (arg[0] == 0) {
                if (inbuf.len > 0) {
                    for (int i = 0; i < inbuf.len; ++i) k_putc(inbuf.data[i]);
                } else {
                    k_puts("cat: missing operand\n");
                }
            } else {
                cmd_cat(cwd, arg);
            }
            buf_clear(&inbuf);
        }
        else if (ks_strcmp(name, "grep") == 0) {
            if (arg[0] == 0) {}
            else {
                if (inbuf.len > 0) cmd_grep_from_buf(arg, &inbuf);
                else {
                    static char fbuf[READ_BUF_SIZE];
                    if (ext2_read_to(fbuf, cwd, arg, READ_BUF_SIZE) == 0) {
                        Buf fb = { fbuf, ks_strlen(fbuf), READ_BUF_SIZE };
                        cmd_grep_from_buf(arg, &fb);
                    } else k_puts("grep: nothing to search\n");
                }
            }
            buf_clear(&inbuf);
        }
        else {
            buf_append(&outbuf, name);
            if (arg[0]) { buf_append(&outbuf, " "); buf_append(&outbuf, arg); }
            buf_append(&outbuf, "\n");
        }

        if (outbuf.len > 0) {
            int n = outbuf.len < inbuf.cap ? outbuf.len : inbuf.cap - 1;
            ks_memcpy(inbuf.data, outbuf.data, n);
            inbuf.len = n;
            inbuf.data[inbuf.len] = 0;
        } else {
            buf_clear(&inbuf);
        }
    }

    if (inbuf.len > 0) {
        for (int i = 0; i < inbuf.len; ++i) k_putc(inbuf.data[i]);
    }
}


int main(void) {
    char cwd[256];
    ks_strcpy(cwd, "/");
    k_enable_keyboard();
    for (;;) {
        prompt_print(cwd);

        // read chars until newline 
        char line[512]; int pos = 0;
        while (true) {
            char c = k_getc();
            if (c == 0) continue;
            if (c == '\r') continue;
            if (c == '\n') { line[pos] = 0; k_putc('\n'); break; }
            if (c == 8 || c == 127) { if (pos > 0) { --pos; /* backspace not erasing on screen */ } continue; }
            if (pos + 1 < (int)sizeof line) { line[pos++] = c; k_putc(c); }
        }
        char *cmdline = trim(line);
        if (cmdline[0] == 0) continue;
        run_pipeline(cmdline, cwd);
    }

    return 0;
}