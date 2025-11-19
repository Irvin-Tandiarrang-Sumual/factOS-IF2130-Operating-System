#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "header/stdlib/string.h"
#include "header/filesystem/ext2.h"

#define SUPERBLOCK_LBA 1
#define BGT_LBA 2
#define ROOT_INODE_NO  1
#define INODE_TABLE_START_LBA (BGT_LBA + 1) 

static struct EXT2Superblock cached_sb;
static struct EXT2BlockGroupDescriptorTable cached_bgdt;
static bool fs_initialized = false;
static bool metadata_dirty = false;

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

char *get_entry_name(void *entry) {
    return (char *)((struct EXT2DirectoryEntry *)entry + 1);
}

uint16_t get_entry_record_len(uint8_t name_len) {
    uint16_t base_size = sizeof(struct EXT2DirectoryEntry) + name_len;
    return (base_size + 3) & ~3;
}

void init_directory_entries(struct BlockBuffer *dir_block, uint32_t current_inode, uint32_t parent_inode) {
    memset(dir_block->buf, 0, BLOCK_SIZE);

    struct EXT2DirectoryEntry *entry_self = (struct EXT2DirectoryEntry *)dir_block->buf;
    entry_self->inode = current_inode;
    entry_self->rec_len = get_entry_record_len(1);
    entry_self->name_len = 1;
    entry_self->file_type = EXT2_FT_DIR;
    char *name_self = get_entry_name(entry_self);
    name_self[0] = '.';

    if (entry_self->rec_len >= BLOCK_SIZE) return; // Error: tidak muat

    struct EXT2DirectoryEntry *entry_parent = (struct EXT2DirectoryEntry *)(dir_block->buf + entry_self->rec_len);
    entry_parent->inode = parent_inode;
    entry_parent->rec_len = BLOCK_SIZE - entry_self->rec_len;
    entry_parent->name_len = 2;
    entry_parent->file_type = EXT2_FT_DIR;
    char *name_parent = get_entry_name(entry_parent);
    name_parent[0] = '.';
    name_parent[1] = '.';
}

void set_bitmap(struct BlockBuffer *bitmap, uint32_t bit_index) {
    bitmap->buf[bit_index / 8] |= (1 << (bit_index % 8));
}

static void set_bit(struct BlockBuffer* bitmap, uint32_t bit_index) {
    if (bit_index == 0) return;
    uint32_t actual_index = bit_index - 1; 
    uint32_t byte_index = actual_index / 8; 
    uint8_t bit_mask = 1 << (actual_index % 8); 
    if (byte_index < BLOCK_SIZE) {
        bitmap->buf[byte_index] |= bit_mask; 
    }
}

static void clear_bit(struct BlockBuffer* bitmap, uint32_t bit_index) {
    if (bit_index == 0) return; 
    uint32_t actual_index = bit_index - 1; 
    uint32_t byte_index = actual_index / 8; 
    uint8_t bit_mask = 1 << (actual_index % 8); 
    if (byte_index < BLOCK_SIZE) {
        bitmap->buf[byte_index] &= ~bit_mask;
    }
}

void create_ext2(void) {
    struct BlockBuffer generic_buffer;

    memset(&generic_buffer, 0, sizeof(struct BlockBuffer));
    memcpy(generic_buffer.buf, fs_signature, BLOCK_SIZE);
    write_blocks(&generic_buffer, BOOT_SECTOR, 1);

    uint32_t block_bitmap_lba = BGT_LBA + 1;
    uint32_t inode_bitmap_lba = block_bitmap_lba + 1;
    uint32_t inode_table_start_lba = inode_bitmap_lba + 1;
    uint32_t first_data_block_lba = inode_table_start_lba + INODES_TABLE_BLOCK_COUNT;
    uint32_t root_data_block_lba = first_data_block_lba;
    uint32_t metadata_blocks_count = 1 + 1 + 1 + 1 + 1 + INODES_TABLE_BLOCK_COUNT + 1;

    memset(&generic_buffer, 0, sizeof(struct BlockBuffer));
    struct EXT2Superblock *sb = (struct EXT2Superblock *)generic_buffer.buf;
    sb->s_inodes_count = INODES_PER_GROUP * GROUPS_COUNT;
    sb->s_blocks_count = BLOCKS_PER_GROUP * GROUPS_COUNT;
    sb->s_r_blocks_count = 0;
    sb->s_free_blocks_count = sb->s_blocks_count - metadata_blocks_count;
    sb->s_free_inodes_count = sb->s_inodes_count - 1; 
    sb->s_first_data_block = SUPERBLOCK_LBA;
    sb->s_first_ino = ROOT_INODE_NO;
    sb->s_blocks_per_group = BLOCKS_PER_GROUP;
    sb->s_frags_per_group = BLOCKS_PER_GROUP;
    sb->s_inodes_per_group = INODES_PER_GROUP;
    sb->s_magic = EXT2_SUPER_MAGIC;
    sb->s_prealloc_blocks = 0;
    sb->s_prealloc_dir_blocks = 0;
    write_blocks(&generic_buffer, SUPERBLOCK_LBA, 1);   
    memcpy(&cached_sb, sb, sizeof(struct EXT2Superblock)); 

    memset(&generic_buffer, 0, sizeof(struct BlockBuffer));
    struct EXT2BlockGroupDescriptorTable *bgdt = (struct EXT2BlockGroupDescriptorTable *)generic_buffer.buf;
    bgdt->table[0].bg_block_bitmap = block_bitmap_lba;
    bgdt->table[0].bg_inode_bitmap = inode_bitmap_lba;
    bgdt->table[0].bg_inode_table = inode_table_start_lba;
    bgdt->table[0].bg_free_blocks_count = sb->s_free_blocks_count; 
    bgdt->table[0].bg_free_inodes_count = sb->s_free_inodes_count;
    bgdt->table[0].bg_used_dirs_count = 1; 
    write_blocks(&generic_buffer, BGT_LBA, 1);
    memcpy(&cached_bgdt, bgdt, sizeof(struct EXT2BlockGroupDescriptorTable)); 

    memset(&generic_buffer, 0, sizeof(struct BlockBuffer));
    for (uint32_t i = 0; i < metadata_blocks_count; ++i) {
        uint32_t block_to_mark = (i < (metadata_blocks_count - 1)) ? i : root_data_block_lba;
        set_bitmap(&generic_buffer, block_to_mark);
    }
    write_blocks(&generic_buffer, block_bitmap_lba, 1);

    memset(&generic_buffer, 0, sizeof(struct BlockBuffer));
    uint32_t root_inode_index = ROOT_INODE_NO - 1;
    set_bitmap(&generic_buffer, root_inode_index);
    write_blocks(&generic_buffer, inode_bitmap_lba, 1);

    memset(&generic_buffer, 0, sizeof(struct BlockBuffer));
    struct EXT2Inode *inode_table = (struct EXT2Inode *)generic_buffer.buf;
    uint32_t root_inode_idx_in_table = root_inode_index % INODES_PER_TABLE;
    inode_table[root_inode_idx_in_table].i_mode = EXT2_S_IFDIR | 0755; 
    inode_table[root_inode_idx_in_table].i_size = BLOCK_SIZE;
    inode_table[root_inode_idx_in_table].i_blocks = BLOCK_SIZE / 512;
    inode_table[root_inode_idx_in_table].i_block[0] = root_data_block_lba;
    write_blocks(&generic_buffer, inode_table_start_lba, 1);
    if (INODES_TABLE_BLOCK_COUNT > 1) {
        memset(&generic_buffer, 0, sizeof(struct BlockBuffer));
        for (uint32_t i = 1; i < INODES_TABLE_BLOCK_COUNT; ++i) {
            write_blocks(&generic_buffer, inode_table_start_lba + i, 1);
        }
    }

    memset(&generic_buffer, 0, sizeof(struct BlockBuffer));
    init_directory_entries(&generic_buffer, ROOT_INODE_NO, ROOT_INODE_NO);
    write_blocks(&generic_buffer, root_data_block_lba, 1);
}

bool is_empty_storage()
{
    struct BlockBuffer boot_sector_buffer;
    read_blocks(&boot_sector_buffer, BOOT_SECTOR, 1);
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

        read_blocks(&sb_buffer, SUPERBLOCK_LBA, 1);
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

bool read_inode(uint32_t inode_num, struct EXT2Inode* inode_buf) {
    if (!fs_initialized || inode_num == 0 || inode_num > cached_sb.s_inodes_count) {
        return false;
    }

    uint32_t block_group = 0; 
    uint32_t local_index = (inode_num - 1); 
    uint32_t inode_table_lba = cached_bgdt.table[block_group].bg_inode_table;
    uint32_t block_offset_in_table = local_index / INODES_PER_TABLE;
    uint32_t index_in_block = local_index % INODES_PER_TABLE;

    if (block_offset_in_table >= INODES_TABLE_BLOCK_COUNT) {
        return false; 
    }

    struct BlockBuffer block_buf;
    read_blocks(&block_buf, inode_table_lba + block_offset_in_table, 1);

    struct EXT2Inode* inode_ptr_in_block = (struct EXT2Inode*)block_buf.buf;
    memcpy(inode_buf, &inode_ptr_in_block[index_in_block], sizeof(struct EXT2Inode));

    return true;
}

bool write_inode(uint32_t inode_num, const struct EXT2Inode* inode_buf) {
    if (!fs_initialized || inode_num == 0 || inode_num > cached_sb.s_inodes_count) {
        return false;
    }

    uint32_t block_group = 0; 
    uint32_t local_index = (inode_num - 1); 
    uint32_t inode_table_lba = cached_bgdt.table[block_group].bg_inode_table;
    uint32_t block_offset_in_table = local_index / INODES_PER_TABLE;
    uint32_t index_in_block = local_index % INODES_PER_TABLE;

    if (block_offset_in_table >= INODES_TABLE_BLOCK_COUNT) {
        return false; 
    }

    struct BlockBuffer block_buf;
    read_blocks(&block_buf, inode_table_lba + block_offset_in_table, 1);

    struct EXT2Inode* inode_ptr_in_block = (struct EXT2Inode*)block_buf.buf;
    memcpy(&inode_ptr_in_block[index_in_block], inode_buf, sizeof(struct EXT2Inode));

    write_blocks(&block_buf, inode_table_lba + block_offset_in_table, 1);

    return true;
}

bool find_entry_in_directory(uint32_t parent_inode_num, const char* name, uint8_t name_len, struct EXT2DirectoryEntry* result_entry) {
    struct EXT2Inode parent_inode;
    if (!read_inode(parent_inode_num, &parent_inode) || !(parent_inode.i_mode & EXT2_S_IFDIR)) {
        return false;
    }

    struct BlockBuffer block_buf;
    uint32_t current_offset_in_block;

    for (int i = 0; i < 12 && parent_inode.i_block[i] != 0; ++i) {
        read_blocks(&block_buf, parent_inode.i_block[i], 1);
        current_offset_in_block = 0;

        while (current_offset_in_block < BLOCK_SIZE) {
            struct EXT2DirectoryEntry* entry = (struct EXT2DirectoryEntry*)((uint8_t*)block_buf.buf + current_offset_in_block);

            if (entry->rec_len == 0) {
                break; 
            }
            if (entry->inode != 0 && entry->name_len == name_len) {
                char *entry_name = get_entry_name(entry);
                if (memcmp(entry_name, name, name_len) == 0) {    
                    memcpy(result_entry, entry, sizeof(struct EXT2DirectoryEntry) + name_len);
                    return true; 
                }
            }
            current_offset_in_block += entry->rec_len;
        }
    }
    return false;
}

uint32_t allocate_inode(void) {
    if (!fs_initialized || cached_sb.s_free_inodes_count == 0) {
        return 0; 
    }

    uint32_t block_group = 0;
    uint32_t inode_bitmap_lba = cached_bgdt.table[block_group].bg_inode_bitmap;
    struct BlockBuffer inode_bitmap_buf;
    read_blocks(&inode_bitmap_buf, inode_bitmap_lba, 1);

    uint32_t free_inode_num = 0;
    for (uint32_t i = ROOT_INODE_NO; i < cached_sb.s_inodes_per_group; ++i) {
        uint32_t byte_index = i / 8;
        uint8_t bit_mask = 1 << (i % 8);
        if (byte_index < BLOCK_SIZE && !(inode_bitmap_buf.buf[byte_index] & bit_mask)) {
            free_inode_num = i + 1; 
            break;
        }
    }
    if (free_inode_num == 0) {
        return 0; 
    }

    set_bit(&inode_bitmap_buf, free_inode_num);
    write_blocks(&inode_bitmap_buf, inode_bitmap_lba, 1);

    cached_sb.s_free_inodes_count--;
    cached_bgdt.table[block_group].bg_free_inodes_count--;
    metadata_dirty = true; 

    struct EXT2Inode zero_inode = {0};
    write_inode(free_inode_num, &zero_inode);

    return free_inode_num;
}

bool free_inode(uint32_t inode_num) {
    if (!fs_initialized || inode_num == 0 || inode_num > cached_sb.s_inodes_count) {
        return false;
    }

    uint32_t block_group = 0;
    uint32_t inode_bitmap_lba = cached_bgdt.table[block_group].bg_inode_bitmap;
    struct BlockBuffer inode_bitmap_buf;
    read_blocks(&inode_bitmap_buf, inode_bitmap_lba, 1);

    uint32_t actual_index = inode_num - 1;
    uint32_t byte_index = actual_index / 8;
    if (byte_index >= BLOCK_SIZE) return false; 
    uint8_t bit_mask = 1 << (actual_index % 8);
    if (!(inode_bitmap_buf.buf[byte_index] & bit_mask)) {
        return false; 
    }

    clear_bit(&inode_bitmap_buf, inode_num);
    write_blocks(&inode_bitmap_buf, inode_bitmap_lba, 1);

    cached_sb.s_free_inodes_count++;
    cached_bgdt.table[block_group].bg_free_inodes_count++;
    metadata_dirty = true;

    struct EXT2Inode zero_inode = {0};
    write_inode(inode_num, &zero_inode);

    return true;
}

uint32_t allocate_block(void) {
    if (!fs_initialized || cached_sb.s_free_blocks_count == 0) {
        return 0; 
    }

    uint32_t block_group = 0;
    uint32_t block_bitmap_lba = cached_bgdt.table[block_group].bg_block_bitmap;
    struct BlockBuffer block_bitmap_buf;
    read_blocks(&block_bitmap_buf, block_bitmap_lba, 1);

    uint32_t first_data_block_index = cached_bgdt.table[block_group].bg_inode_table + INODES_TABLE_BLOCK_COUNT - 1;
    uint32_t free_block_num = 0; 

    for (uint32_t i = first_data_block_index; i < cached_sb.s_blocks_per_group; ++i) {
        uint32_t byte_index = i / 8;
        uint8_t bit_mask = 1 << (i % 8);
        if (byte_index < BLOCK_SIZE && !(block_bitmap_buf.buf[byte_index] & bit_mask)) {
            free_block_num = i + 1; 
            break;
        }
    }

    if (free_block_num == 0) {
        return 0;
    }

    set_bit(&block_bitmap_buf, free_block_num);
    write_blocks(&block_bitmap_buf, block_bitmap_lba, 1);

    cached_sb.s_free_blocks_count--;
    cached_bgdt.table[block_group].bg_free_blocks_count--;
    metadata_dirty = true;

    return free_block_num;
}

bool free_block(uint32_t block_num) {
    if (!fs_initialized || block_num == 0) {
        return false;
    }

    uint32_t block_group = 0;
    uint32_t block_bitmap_lba = cached_bgdt.table[block_group].bg_block_bitmap;
    struct BlockBuffer block_bitmap_buf;
    read_blocks(&block_bitmap_buf, block_bitmap_lba, 1);

    uint32_t actual_index = block_num - 1;
    uint32_t byte_index = actual_index / 8;
    if (byte_index >= BLOCK_SIZE) return false; 
    uint8_t bit_mask = 1 << (actual_index % 8);
    if (!(block_bitmap_buf.buf[byte_index] & bit_mask)) {
        return false; 
    }

    clear_bit(&block_bitmap_buf, block_num);
    write_blocks(&block_bitmap_buf, block_bitmap_lba, 1);

    cached_sb.s_free_blocks_count++;
    cached_bgdt.table[block_group].bg_free_blocks_count++;
    metadata_dirty = true;

    return true;
}

bool add_directory_entry(uint32_t parent_inode_num, uint32_t child_inode_num, const char* name, uint8_t name_len, uint8_t file_type) {
    struct EXT2Inode parent_inode;
    if (!read_inode(parent_inode_num, &parent_inode) || !(parent_inode.i_mode & EXT2_S_IFDIR)) {
        return false;
    }

    struct BlockBuffer block_buf;
    uint16_t needed_len = get_entry_record_len(name_len); 

    for (int i = 0; i < 12; ++i) {
        uint32_t block_lba = parent_inode.i_block[i];

        if (block_lba == 0) {
            uint32_t new_block_lba = allocate_block();
            if (new_block_lba == 0) return false; 

            parent_inode.i_block[i] = new_block_lba;
            parent_inode.i_blocks += (BLOCK_SIZE / 512);
            parent_inode.i_size += BLOCK_SIZE; 
            if (!write_inode(parent_inode_num, &parent_inode)) {
                 free_block(new_block_lba);
                 return false;
            }

            memset(block_buf.buf, 0, BLOCK_SIZE);
            struct EXT2DirectoryEntry* new_entry = (struct EXT2DirectoryEntry*)block_buf.buf;
            new_entry->inode = child_inode_num;
            new_entry->rec_len = BLOCK_SIZE; 
            new_entry->name_len = name_len;
            new_entry->file_type = file_type;
            memcpy(new_entry->name, name, name_len);

            write_blocks(&block_buf, new_block_lba, 1);
            return true; 
        }

        read_blocks(&block_buf, block_lba, 1);
        uint32_t current_offset = 0;
        while (current_offset < BLOCK_SIZE) {
            struct EXT2DirectoryEntry* entry = (struct EXT2DirectoryEntry*)((uint8_t*)block_buf.buf + current_offset);

            if (entry->rec_len == 0) break;

            uint16_t current_actual_len = get_entry_record_len(entry->name_len);
            uint16_t remaining_space = entry->rec_len - current_actual_len;

            if (entry->inode != 0 && remaining_space >= needed_len) {
                entry->rec_len = current_actual_len;

                struct EXT2DirectoryEntry* new_entry = (struct EXT2DirectoryEntry*)((uint8_t*)entry + current_actual_len);
                new_entry->inode = child_inode_num;
                new_entry->rec_len = remaining_space; 
                new_entry->name_len = name_len;
                new_entry->file_type = file_type;
                memcpy(new_entry->name, name, name_len);

                write_blocks(&block_buf, block_lba, 1);
                return true; 
            }
            current_offset += entry->rec_len;
        }
    }
    return false; 
}

bool is_directory_empty(uint32_t inode_num) {
    struct EXT2Inode dir_inode;
    if (!read_inode(inode_num, &dir_inode) || !(dir_inode.i_mode & EXT2_S_IFDIR)) {
        return false;
    }
    
    struct BlockBuffer block_buf;
    uint32_t expected_entries = 2;
    uint32_t entry_count = 0;
    if (dir_inode.i_block[0] == 0) {
        return true; 
    }
    
    read_blocks(&block_buf, dir_inode.i_block[0], 1);
    uint32_t current_offset = 0;
    
    while (current_offset < BLOCK_SIZE) {
        struct EXT2DirectoryEntry *entry = (struct EXT2DirectoryEntry *)(block_buf.buf + current_offset);
        
        if (entry->rec_len == 0) {
            break;
        }
        
        if (entry->inode != 0) {
            entry_count++;
        }
        
        current_offset += entry->rec_len;
    }
    
    return entry_count <= expected_entries;
}

static bool remove_directory_entry(uint32_t parent_inode_num, const char *name, uint8_t name_len) {
    struct EXT2Inode parent_inode;
    if (!read_inode(parent_inode_num, &parent_inode) || !(parent_inode.i_mode & EXT2_S_IFDIR)) {
        return false;
    }
    
    struct BlockBuffer block_buf;
    
    for (int i = 0; i < 12 && parent_inode.i_block[i] != 0; ++i) {
        read_blocks(&block_buf, parent_inode.i_block[i], 1);
        uint32_t current_offset = 0;
        struct EXT2DirectoryEntry *prev_entry = NULL;
        
        while (current_offset < BLOCK_SIZE) {
            struct EXT2DirectoryEntry *entry = (struct EXT2DirectoryEntry *)(block_buf.buf + current_offset);
            
            if (entry->rec_len == 0) {
                break;
            }
            
            if (entry->inode != 0 && entry->name_len == name_len && 
                memcmp(entry->name, name, name_len) == 0) {
                if (prev_entry) {
                    prev_entry->rec_len += entry->rec_len;
                } else {
                    entry->inode = 0;
                }
                
                write_blocks(&block_buf, parent_inode.i_block[i], 1);
                return true;
            }
            
            prev_entry = entry;
            current_offset += entry->rec_len;
        }
    }
    
    return false; 
}

uint32_t calculate_blocks_needed(uint32_t size_bytes) {
    if (size_bytes == 0) return 0;
    return (size_bytes + BLOCK_SIZE - 1) / BLOCK_SIZE;
}

void sync_filesystem_metadata(void) {
    if (!metadata_dirty) return; 

    struct BlockBuffer sb_buf;
    memset(sb_buf.buf, 0, BLOCK_SIZE); 
    memcpy(sb_buf.buf, &cached_sb, sizeof(struct EXT2Superblock));
    write_blocks(&sb_buf, SUPERBLOCK_LBA, 1);

    struct BlockBuffer bgdt_buf;
    memset(bgdt_buf.buf, 0, BLOCK_SIZE); 
    memcpy(bgdt_buf.buf, &cached_bgdt, sizeof(struct EXT2BlockGroupDescriptorTable));
    write_blocks(&bgdt_buf, BGT_LBA, 1);

    metadata_dirty = false; 
}

int8_t read(struct EXT2DriverRequest *request) {
    if (!request || !request->name || request->name_len == 0) {
        return -1; // Invalid request
    }

    struct EXT2DirectoryEntry entry;
    if (!find_entry_in_directory(request->parent_inode, request->name, request->name_len, &entry)) {
        return 3; // File tidak ditemukan
    }

    if (entry.file_type != EXT2_FT_REG_FILE) {
        return 1; // Bukan sebuah file
    }

    struct EXT2Inode file_inode;
    if (!read_inode(entry.inode, &file_inode)) {
        return 4; // Parent folder / inode tidak dapat dibaca
    }

    if (request->buffer_size < file_inode.i_size) {
        return 2; // Buffer tidak cukup
    }

    uint8_t *buffer_ptr = (uint8_t *)request->buf;
    uint32_t remaining_size = file_inode.i_size;
    struct BlockBuffer block_buf; 

    for (int i = 0; i < 12; ++i) {
        if (remaining_size == 0) break;
        if (file_inode.i_block[i] == 0) break; 

        read_blocks(&block_buf, file_inode.i_block[i], 1);
        uint32_t bytes_to_copy = (remaining_size > BLOCK_SIZE) ? BLOCK_SIZE : remaining_size;
        memcpy(buffer_ptr, block_buf.buf, bytes_to_copy);

        buffer_ptr += bytes_to_copy;
        remaining_size -= bytes_to_copy;
    }

    if (remaining_size > 0) {
        if (file_inode.i_block[12] == 0) return -1; 

        struct BlockBuffer indirect_block_buf;
        read_blocks(&indirect_block_buf, file_inode.i_block[12], 1);

        uint32_t *indirect_pointers = (uint32_t *)indirect_block_buf.buf;
        const int pointers_per_block = BLOCK_SIZE / sizeof(uint32_t);

        for (int i = 0; i < pointers_per_block; ++i) {
            if (remaining_size == 0) break;
            if (indirect_pointers[i] == 0) break;

            read_blocks(&block_buf, indirect_pointers[i], 1);
            uint32_t bytes_to_copy = (remaining_size > BLOCK_SIZE) ? BLOCK_SIZE : remaining_size;
            memcpy(buffer_ptr, block_buf.buf, bytes_to_copy);

            buffer_ptr += bytes_to_copy;
            remaining_size -= bytes_to_copy;
        }
    }

    if (remaining_size > 0) return -1; 

    request->bytes_read_or_written = file_inode.i_size;
    return 0; 
}

int8_t read_directory(struct EXT2DriverRequest *request) {
    if (!request || !request->buf || request->parent_inode == 0) return -1; 

    struct EXT2Inode dir_inode;
    if (!read_inode(request->parent_inode, &dir_inode)) return 3; // Parent folder invalid

    if (!(dir_inode.i_mode & EXT2_S_IFDIR)) return 1; // Bukan sebuah folder
    if (dir_inode.i_size == 0 || dir_inode.i_block[0] == 0) return 2; // Folder tidak ditemukan
    uint32_t size_to_read = dir_inode.i_size;
    if (size_to_read > request->buffer_size) size_to_read = request->buffer_size;

    uint32_t bytes_copied = 0;
    uint8_t *buf_ptr = (uint8_t*)request->buf;
    struct BlockBuffer block_buf;

    // Read direct blocks
    for (int i = 0; i < 12 && bytes_copied < size_to_read; i++) {
        if (dir_inode.i_block[i] == 0) break;
        read_blocks(&block_buf, dir_inode.i_block[i], 1);
        uint32_t bytes_left = size_to_read - bytes_copied;
        uint32_t to_copy = (bytes_left > BLOCK_SIZE) ? BLOCK_SIZE : bytes_left;
        memcpy(buf_ptr, block_buf.buf, to_copy);

        buf_ptr += to_copy;
        bytes_copied += to_copy;
    }

    request->bytes_read_or_written = bytes_copied;
    return 0; // Success
}

int8_t write(struct EXT2DriverRequest *request) {
    if (!request || (!request->buf && !request->is_directory) || !request->name || request->name_len == 0)
        return -1; 

    struct EXT2Inode parent_inode;
    if (!read_inode(request->parent_inode, &parent_inode) || !(parent_inode.i_mode & EXT2_S_IFDIR))
        return 2; // Parent folder invalid

    struct EXT2DirectoryEntry existing_entry;
    if (find_entry_in_directory(request->parent_inode, request->name, request->name_len, &existing_entry))
        return 1; // Entry dengan nama sudah ada

    uint32_t new_inode_num = allocate_inode();
    if (new_inode_num == 0) return -1; 

    struct EXT2Inode new_inode = {0};

    if (request->is_directory) {
        new_inode.i_mode = EXT2_S_IFDIR | 0755;
        uint32_t dir_block = allocate_block();
        if (dir_block == 0) {
            free_inode(new_inode_num);
            return -1; 
        }
        new_inode.i_block[0] = dir_block;
        new_inode.i_size = BLOCK_SIZE;
        new_inode.i_blocks = BLOCK_SIZE / 512;

        struct BlockBuffer dir_buffer;
        init_directory_entries(&dir_buffer, new_inode_num, request->parent_inode);
        write_blocks(&dir_buffer, dir_block, 1);

    } else {
        new_inode.i_mode = EXT2_S_IFREG | 0644;
        new_inode.i_size = request->buffer_size;
        uint32_t blocks_needed = calculate_blocks_needed(request->buffer_size);
        const uint32_t pointers_per_block = BLOCK_SIZE / sizeof(uint32_t);

        if (blocks_needed > 12 + pointers_per_block) {
            free_inode(new_inode_num);
            return -1; 
        }

        new_inode.i_blocks = blocks_needed * (BLOCK_SIZE / 512);
        uint8_t *buf_ptr = (uint8_t*)request->buf;
        uint32_t remaining = request->buffer_size;

        uint32_t i;
        for (i = 0; i < blocks_needed && i < 12; ++i) {
            uint32_t blk = allocate_block();
            if (blk == 0) {
                for (uint32_t j = 0; j < i; ++j) free_block(new_inode.i_block[j]);
                free_inode(new_inode_num);
                return -1;
            }
            new_inode.i_block[i] = blk;

            struct BlockBuffer block_buf;
            memset(block_buf.buf, 0, BLOCK_SIZE);
            uint32_t to_write = (remaining > BLOCK_SIZE) ? BLOCK_SIZE : remaining;
            memcpy(block_buf.buf, buf_ptr, to_write);
            write_blocks(&block_buf, blk, 1);

            buf_ptr += to_write;
            remaining -= to_write;
        }

        if (blocks_needed > 12) {
            uint32_t indirect_blk = allocate_block();
            if (indirect_blk == 0) {
                for (uint32_t j = 0; j < 12; ++j) free_block(new_inode.i_block[j]);
                free_inode(new_inode_num);
                return -1;
            }
            new_inode.i_block[12] = indirect_blk;

            struct BlockBuffer indirect_buf;
            memset(indirect_buf.buf, 0, BLOCK_SIZE);
            uint32_t *indirect_ptrs = (uint32_t*)indirect_buf.buf;

            uint32_t k = 0;
            while (i < blocks_needed && k < pointers_per_block) {
                uint32_t data_blk = allocate_block();
                if (data_blk == 0) {
                    for (uint32_t j = 0; j < 12; ++j) free_block(new_inode.i_block[j]);
                    for (uint32_t t = 0; t < k; ++t) free_block(indirect_ptrs[t]);
                    free_block(indirect_blk);
                    free_inode(new_inode_num);
                    return -1;
                }
                indirect_ptrs[k++] = data_blk;

                struct BlockBuffer block_buf;
                memset(block_buf.buf, 0, BLOCK_SIZE);
                uint32_t to_write = (remaining > BLOCK_SIZE) ? BLOCK_SIZE : remaining;
                memcpy(block_buf.buf, buf_ptr, to_write);
                write_blocks(&block_buf, data_blk, 1);

                buf_ptr += to_write;
                remaining -= to_write;
                i++;
            }
            write_blocks(&indirect_buf, indirect_blk, 1);
        }
    }

    if (!write_inode(new_inode_num, &new_inode)) {
        free_inode(new_inode_num);
        return -1;
    }

    uint8_t file_type = request->is_directory ? EXT2_FT_DIR : EXT2_FT_REG_FILE;
    if (!add_directory_entry(request->parent_inode, new_inode_num, request->name, request->name_len, file_type)) {
        for (int j = 0; j < 12 && new_inode.i_block[j] != 0; ++j) free_block(new_inode.i_block[j]);
        if (new_inode.i_block[12] != 0) free_block(new_inode.i_block[12]);
        free_inode(new_inode_num);
        return -1;
    }

    sync_filesystem_metadata();
    return 0; //Sukses
}

int8_t delete(struct EXT2DriverRequest request) {
    if (!request.name || request.name_len == 0) return -1; 

    struct EXT2DirectoryEntry entry;
    if (!find_entry_in_directory(request.parent_inode, request.name, request.name_len, &entry)) return 1; // Not found

    struct EXT2Inode target_inode;
    if (!read_inode(entry.inode, &target_inode)) return 3; // Parent folder invalid

    if (entry.file_type == EXT2_FT_DIR && !is_directory_empty(entry.inode)) return 2; // Folder yang akan dihapus tidak kosong

    for (int i = 0; i < 12 && target_inode.i_block[i] != 0; i++) free_block(target_inode.i_block[i]);
    if (target_inode.i_block[12] != 0) {
        struct BlockBuffer indirect_buf;
        read_blocks(&indirect_buf, target_inode.i_block[12], 1);
        uint32_t *indirect_ptrs = (uint32_t*)indirect_buf.buf;
        int pointers_per_block = BLOCK_SIZE / sizeof(uint32_t);
        for (int i = 0; i < pointers_per_block; i++) {
            if (indirect_ptrs[i] == 0) break;
            free_block(indirect_ptrs[i]);
        }
        free_block(target_inode.i_block[12]);
    }

    if (!remove_directory_entry(request.parent_inode, request.name, request.name_len)) return -1; 
    if (!free_inode(entry.inode)) return -1; 

    sync_filesystem_metadata();
    return 0; // Success
}