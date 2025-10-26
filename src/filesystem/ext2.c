#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "header/stdlib/string.h"
#include "header/filesystem/ext2.h"

#define SUPERLOCK_LBA 1
#define BGT_LBA 2

static struct EXT2SuperBlock cached_sb;
static struct EXT2SuperBlock cached_bgdt;
static bool fs_initialized = false;

const uint8_t fs_signature[BLOCK_SIZE] = {
    'C',
    'o',
    'u',
    'r',
    's',
    'e',
    ' ',
    ' ',
    ' ',
    ' ',
    ' ',
    ' ',
    ' ',
    ' ',
    ' ',
    ' ',
    'D',
    'e',
    's',
    'i',
    'g',
    'n',
    'e',
    'd',
    ' ',
    'b',
    'y',
    ' ',
    ' ',
    ' ',
    ' ',
    ' ',
    'L',
    'a',
    'b',
    ' ',
    'S',
    'i',
    's',
    't',
    'e',
    'r',
    ' ',
    'I',
    'T',
    'B',
    ' ',
    ' ',
    'M',
    'a',
    'd',
    'e',
    ' ',
    'w',
    'i',
    't',
    'h',
    ' ',
    '<',
    '3',
    ' ',
    ' ',
    ' ',
    ' ',
    '-',
    '-',
    '-',
    '-',
    '-',
    '-',
    '-',
    '-',
    '-',
    '-',
    '-',
    '2',
    '0',
    '2',
    '5',
    '\n',
    [BLOCK_SIZE - 2] = 'O',
    [BLOCK_SIZE - 1] = 'k',
};

void create_ext2()
{
}

bool is_empty_storage()
{
    struct BlockBuffer boot_sector_buffer;
    read_blocks(&boot_sector, BOOT_SECTOR, 1);
    int result = memcmp(boot_sector_buffer.buf, fs_signature, BLOCK_SIZE);
    return result != 0;
}

void initialize_filesystem_ext2(void)
{
    if (fs_initialized)
    {
        return;
    }

    if (is_empty_storage())
    {
        create_ext2();
    }
    else
    {
        struct BlockBuffer sb_buffer;
        struct BlockBuffer bgdt_buffer;

        read_blocks(&sb_buffer, SUPERLOCK_LBA, 1);
        read_blocks(&bgdt_buffer, BGT_LBA, 1);

        memcpy(&cached_sb, sb_buffer.buf, sizeof(struct EXT2Superblock));
        memcpy(&cached_bgdt, bgdt_buffer.buf, sizeof(struct EXT2BlockGroupDescriptorTable));

        if (cached_sb.s_magic != EXT2_SUPER_MAGIC)
        {
            while (1)
                ;
        }
    };
    fs_initialized = true;
}