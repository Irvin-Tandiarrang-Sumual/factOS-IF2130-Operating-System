#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "header/filesystem/ext2.h"

#define BLOCK_COUNT 64
#define READ_BUF_SIZE (BLOCK_SIZE * BLOCK_COUNT)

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
static char *ks_strcat(char *dst, const char *src) {
    char *p = dst;
    while (*p) ++p;
    while ((*p++ = *src++));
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

void syscall(uint32_t eax, uint32_t ebx, uint32_t ecx, uint32_t edx) {
    __asm__ volatile("mov %0, %%ebx" : /* <Empty> */ : "r"(ebx));
    __asm__ volatile("mov %0, %%ecx" : /* <Empty> */ : "r"(ecx));
    __asm__ volatile("mov %0, %%edx" : /* <Empty> */ : "r"(edx));
    __asm__ volatile("mov %0, %%eax" : /* <Empty> */ : "r"(eax));
    __asm__ volatile("int $0x30");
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
            if (arg[0] == 0) { /* go root */ arg[0] = '/'; arg[1] = 0; }
            if (ks_strcmp(arg, "/") == 0) { ks_strcpy(cwd, "/"); }
            else if (ks_strcmp(arg, "..") == 0) {
                int L = ks_strlen(cwd);
                if (L > 1) { //strip last segment 
                    for (int i = L - 1; i > 0; --i) {
                        if (cwd[i] == '/') { cwd[i + 1] = 0; break; }
                        cwd[i] = 0;
                    }
                }
            } else {
                // only accept absolute paths or simple names relative to cwd 
                if (arg[0] == '/') ks_strncpy(cwd, arg, 255);
                else {
                    if (cwd[ks_strlen(cwd) - 1] != '/') ks_strncat(cwd, "/", 1);
                    ks_strncat(cwd, arg, 255 - ks_strlen(cwd));
                }
            }
        }
        else if (ks_strcmp(name, "ls") == 0) {
            const char *p = arg[0] ? arg : cwd;
            cmd_ls(p);
            // ls writes directly to screen, no outbuf 
            buf_clear(&inbuf);
        }
        else if (ks_strcmp(name, "cat") == 0) {
            const char *p = arg[0] ? arg : cwd;
            // if no arg and inbuf present, print inbuf 
            if (arg[0] == 0 && inbuf.len > 0) {
                for (int i = 0; i < inbuf.len; ++i) k_putc(inbuf.data[i]);
            } else {
                cmd_cat(p);
            }
            buf_clear(&inbuf);
        }
        else if (ks_strcmp(name, "grep") == 0) {
            if (arg[0] == 0) {}
            else {
                if (inbuf.len > 0) cmd_grep_from_buf(arg, &inbuf);
                else {
                    static char fbuf[READ_BUF_SIZE];
                    if (ext2_read_to(fbuf, arg, READ_BUF_SIZE) == 0) {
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