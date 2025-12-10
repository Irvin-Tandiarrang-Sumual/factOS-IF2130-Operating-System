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
static struct BlockBuffer temp_buff;

const uint8_t fs_signature[BLOCK_SIZE] = {
    'C', 'o', 'u', 'r', 's', 'e', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ',  ' ',
    'D', 'e', 's', 'i', 'g', 'n', 'e', 'd', ' ', 'b', 'y', ' ', ' ', ' ', ' ',  ' ',
    'L', 'a', 'b', ' ', 'S', 'i', 's', 't', 'e', 'r', ' ', 'I', 'T', 'B', ' ',  ' ',
    'M', 'a', 'd', 'e', ' ', 'w', 'i', 't', 'h', ' ', '<', '3', ' ', ' ', ' ',  ' ',
    '-', '-', '-', '-', '-', '-', '-', '-', '-', '-', '-', '2', '0', '2', '5', '\n',
    [BLOCK_SIZE-2] = 'O',
    [BLOCK_SIZE-1] = 'k',
};

// =================== REGULAR FUNCTIONS ============================*/

char *get_entry_name(void *entry) {
    return (char*)((struct EXT2DirectoryEntry*)entry + 1);
}

struct EXT2DirectoryEntry *get_directory_entry(void *ptr, uint32_t offset) {
    return (struct EXT2DirectoryEntry *)((uint8_t*)ptr + offset);
}

struct EXT2DirectoryEntry *get_next_directory_entry(struct EXT2DirectoryEntry *entry) {
    return (struct EXT2DirectoryEntry*)((uint8_t*)entry + entry->rec_len);
}

uint16_t get_entry_record_len(uint8_t name_len) {
    uint16_t base_size = sizeof(struct EXT2DirectoryEntry) + name_len;
    return (base_size + 3) & ~3; 
}

uint32_t get_dir_first_child_offset(void *ptr) {
    struct EXT2DirectoryEntry *current = (struct EXT2DirectoryEntry*)ptr;
    // Skip "."
    if (current->inode != 0 && current->name_len == 1) {
        current = get_next_directory_entry(current);
    }
    // Skip ".."
    if (current->inode != 0 && current->name_len == 2) {
        current = get_next_directory_entry(current);
    }
    
    return (uint32_t)((uint8_t*)current - (uint8_t*)ptr);
}

// =================== MAIN FUNCTION OF EXT32 FILESYSTEM ============================*/

uint32_t inode_to_bgd(uint32_t inode) {
    if (inode == 0) return 0;
    return (inode - 1) / INODES_PER_GROUP;
}

uint32_t inode_to_local(uint32_t inode) {
    if (inode == 0) return 0;
    return (inode - 1) % INODES_PER_GROUP;
}

void init_directory_table(struct EXT2Inode *node, uint32_t inode, uint32_t parent_inode) {
    struct BlockBuffer b;
    memset(&b, 0, BLOCK_SIZE);

    struct EXT2DirectoryEntry *entry_self = (struct EXT2DirectoryEntry *) &b;
    entry_self->inode = inode;
    entry_self->rec_len = 12;
    entry_self->name_len = 1;
    entry_self->file_type = EXT2_FT_DIR;
    char *name_self = get_entry_name(entry_self);
    memcpy(name_self, ".", 1);

    struct EXT2DirectoryEntry *entry_parent = (struct EXT2DirectoryEntry *)((uint8_t*)entry_self + entry_self->rec_len);
    entry_parent->inode = parent_inode;
    entry_parent->rec_len = BLOCK_SIZE - 12;
    entry_parent->name_len = 2;
    entry_parent->file_type = EXT2_FT_DIR;
    char *name_parent = get_entry_name(entry_parent);
    memcpy(name_parent, "..", 2);

    allocate_node_blocks(&b, node, inode_to_bgd(inode));
}

bool is_empty_storage(void) {
    struct BlockBuffer boot_sector_buffer;
    read_blocks(&boot_sector_buffer, BOOT_SECTOR, 1);
    return memcmp(&boot_sector_buffer, fs_signature, BLOCK_SIZE) != 0;
}

void create_ext2(void) {
    struct BlockBuffer generic_buffer;
    memset(&generic_buffer, 0, BLOCK_SIZE);

    write_blocks(fs_signature, BOOT_SECTOR, 1);

    cached_sb.s_inodes_count = INODES_PER_GROUP * GROUPS_COUNT;
    cached_sb.s_blocks_count = BLOCKS_PER_GROUP * GROUPS_COUNT;
    cached_sb.s_r_blocks_count = 0;
    cached_sb.s_first_data_block = 1;
    cached_sb.s_first_ino = 1;
    cached_sb.s_blocks_per_group = BLOCKS_PER_GROUP;
    cached_sb.s_frags_per_group = BLOCKS_PER_GROUP;
    cached_sb.s_inodes_per_group = INODES_PER_GROUP;
    cached_sb.s_magic = EXT2_SUPER_MAGIC;

    for (uint32_t i = 0; i < GROUPS_COUNT; i++) {
        uint32_t group_base = i * BLOCKS_PER_GROUP;
        uint32_t cursor = group_base;
        if (i == 0) {
            cursor += 3;
        }
        cached_bgdt.table[i].bg_block_bitmap = cursor++;
        cached_bgdt.table[i].bg_inode_bitmap = cursor++;
        cached_bgdt.table[i].bg_inode_table = cursor;
        cursor += INODES_TABLE_BLOCK_COUNT;

        uint32_t reserved_blocks = 2 + INODES_TABLE_BLOCK_COUNT;
        if (i == 0) {
            reserved_blocks += 3; 
        }
        cached_bgdt.table[i].bg_free_blocks_count = BLOCKS_PER_GROUP - reserved_blocks;
        cached_bgdt.table[i].bg_free_inodes_count = INODES_PER_GROUP;
        cached_bgdt.table[i].bg_used_dirs_count = 0;
    }

    for (uint32_t i = 0; i < GROUPS_COUNT; i++) {
        struct BlockBuffer block_bitmap;
        memset(&block_bitmap, 0, BLOCK_SIZE);

        uint32_t group_base = i * BLOCKS_PER_GROUP;

        if (i == 0) {
            set_bit(&block_bitmap, 0, true);  // boot sector
            set_bit(&block_bitmap, 1, true);  // superblock
            set_bit(&block_bitmap, 2, true);  // BGD table
        }
        uint32_t bitmap_local = cached_bgdt.table[i].bg_block_bitmap - group_base;
        uint32_t inode_bitmap_local = cached_bgdt.table[i].bg_inode_bitmap - group_base;
        uint32_t inode_table_local = cached_bgdt.table[i].bg_inode_table - group_base;

        set_bit(&block_bitmap, bitmap_local, true);
        set_bit(&block_bitmap, inode_bitmap_local, true);
        for (uint32_t j = 0; j < INODES_TABLE_BLOCK_COUNT; j++) {
            set_bit(&block_bitmap, inode_table_local + j, true);
        }

        write_blocks(&block_bitmap, cached_bgdt.table[i].bg_block_bitmap, 1);
        write_blocks(&generic_buffer, cached_bgdt.table[i].bg_inode_bitmap, 1);
        for (uint32_t j = 0; j < INODES_TABLE_BLOCK_COUNT; j++) {
            write_blocks(&generic_buffer, cached_bgdt.table[i].bg_inode_table + j, 1);
        }
    }

    uint32_t root_inode_idx = allocate_node();
    struct EXT2Inode root_inode;
    memset(&root_inode, 0, sizeof(struct EXT2Inode));
    
    root_inode.i_mode = EXT2_S_IFDIR;
    root_inode.i_size = BLOCK_SIZE;
    root_inode.i_blocks = BLOCK_SIZE / 512;
    init_directory_table(&root_inode, root_inode_idx, root_inode_idx);
    sync_node(&root_inode, root_inode_idx);

    cached_bgdt.table[0].bg_used_dirs_count++;
    cached_sb.s_free_inodes_count = (INODES_PER_GROUP * GROUPS_COUNT) - 1;
    cached_sb.s_free_blocks_count = 0;
    for (uint32_t i = 0; i < GROUPS_COUNT; i++) {
        cached_sb.s_free_blocks_count += cached_bgdt.table[i].bg_free_blocks_count;
    }
    cached_sb.s_free_blocks_count -= 1; 
    
    write_blocks(&cached_sb, 1, 1);
    write_blocks(&cached_bgdt, 2, 1);
}

void initialize_filesystem_ext2(void) {
    if (is_empty_storage()) {
        create_ext2();
    }
    else {
        read_blocks(&cached_sb, 1, 1);
        read_blocks(&cached_bgdt, 2, 1);
    }
}

bool is_directory_empty(uint32_t inode) {
    struct EXT2Inode node = get_inode(inode);
    if (!(node.i_mode & EXT2_S_IFDIR)) {
        return false;
    }
    if (node.i_block[0] == 0) {
        return true;
    }
    read_blocks(&temp_buff, node.i_block[0], 1);
    uint32_t offset = 0;
    while (offset < BLOCK_SIZE) {
        struct EXT2DirectoryEntry* entry = (struct EXT2DirectoryEntry*)((uint8_t*)&temp_buff + offset);
        if (entry->rec_len == 0) break;
        if (entry->inode != 0) {
            char *name = get_entry_name(entry);
            if (!(entry->name_len == 1 && name[0] == '.') && !(entry->name_len == 2 && name[0] == '.' && name[1] == '.')) {
                return false;
            }
        }
        offset += entry->rec_len;
    }
    return true;
}

// =============================== CRUD FUNC ======================================== */

int8_t read_directory(struct EXT2DriverRequest *prequest) {
    struct EXT2Inode parent = get_inode(prequest->parent_inode);
    if (!(parent.i_mode & EXT2_S_IFDIR)) return 3; // Parent folder tidak dapat dibaca / invalid
    read_blocks(&temp_buff, parent.i_block[0], 1);

    bool found = false;
    struct EXT2DirectoryEntry *entry = get_directory_entry(&temp_buff, 0);
    uint32_t read_offset = 0;

    while (read_offset < BLOCK_SIZE) {
        if (entry->rec_len == 0) break;
        if (entry->inode != 0 && entry->name_len == prequest->name_len && memcmp(get_entry_name(entry), prequest->name, prequest->name_len) == 0) {
            found = true;
            break;
        }
        read_offset += entry->rec_len;
        if (read_offset >= BLOCK_SIZE) break;
        entry = get_next_directory_entry(entry);
    }

    if (!found) return 2; // Folder tidak ditemukan

    if (entry->file_type != EXT2_FT_DIR) return 1; // Bukan folder

    struct EXT2Inode dir_inode = get_inode(entry->inode);
    if (!(dir_inode.i_mode & EXT2_S_IFDIR)) return 1; // Parent folder tidak valid
    if (prequest->buffer_size < dir_inode.i_size) return -1; // buffernya gak cukup (error selain kategori spek buku)

    read_blocks(prequest->buf, dir_inode.i_block[0], 1);
    return 0; 
}

int8_t read(struct EXT2DriverRequest *request) {
    struct EXT2Inode file_inode = get_inode(request->parent_inode);
    if (!(file_inode.i_mode & EXT2_S_IFDIR)) return 4; // parent invalid

    read_blocks(&temp_buff, file_inode.i_block[0], 1);

    struct EXT2DirectoryEntry *entry = get_directory_entry(&temp_buff, 0);
    bool found = false;
    uint32_t read_offset = 0;
    
    while (read_offset < BLOCK_SIZE) {
        if (entry->rec_len == 0) break;
        if (entry->inode != 0 && entry->file_type == EXT2_FT_REG_FILE && entry->name_len == request->name_len && memcmp(get_entry_name(entry), request->name, request->name_len) == 0) {
            found = true;
            break;
        }
        
        read_offset += entry->rec_len;
        if (read_offset >= BLOCK_SIZE) break;
        entry = get_next_directory_entry(entry);
    }

    if (!found) return 3; // File tidak ditemukan

    struct EXT2Inode child_inode = get_inode(entry->inode);
    if (!(child_inode.i_mode & EXT2_S_IFREG)) return 1; // Bukan file
    if (request->buffer_size < child_inode.i_size) return 2; // Buffer gak cukup
    uint32_t blocks_to_read = ((file_inode.i_blocks) / (BLOCK_SIZE / 512)); 
    for (uint32_t i = 0; i < blocks_to_read; i++) {
        uint32_t physical_block = get_physical_block(&file_inode, i);
        if (physical_block == UINT32_MAX) break; 
        
        read_blocks((uint8_t*)request->buf + (i * BLOCK_SIZE), physical_block, 1);
    }
    
    return 0; 
}

int8_t write(struct EXT2DriverRequest *request) {
    struct EXT2Inode parent = get_inode(request->parent_inode);
    if (!(parent.i_mode & EXT2_S_IFDIR)) return 2; // parent bukan directory
    read_blocks(&temp_buff, parent.i_block[0], 1);
    
    struct EXT2DirectoryEntry *entry = get_directory_entry(&temp_buff, 0);
    uint32_t check_offset = 0;
    while (check_offset < BLOCK_SIZE) {
        if (entry->rec_len == 0) break;
        if (entry->inode != 0 && entry->name_len == request->name_len && memcmp(get_entry_name(entry), request->name, request->name_len) == 0) {
            return 1; 
        }
        check_offset += entry->rec_len;
        if (check_offset >= BLOCK_SIZE) break;
        entry = get_next_directory_entry(entry);
    }
    
    entry = get_directory_entry(&temp_buff, 0);
    struct EXT2DirectoryEntry *prev_entry = NULL;
    bool found_slot = false;
    uint32_t offset = 0;
    uint16_t needed_len = get_entry_record_len(request->name_len);

    while (offset < BLOCK_SIZE) {
        if (entry->rec_len == 0) break;
        if ((uint8_t*)entry + sizeof(struct EXT2DirectoryEntry) > (uint8_t*)&temp_buff + BLOCK_SIZE) {
            break;
        }
        if (entry->inode == 0 && entry->rec_len > 0) {
            if (entry->rec_len >= needed_len) {
                found_slot = true;
                break;
            }
        }
        if (entry->inode != 0) {
            prev_entry = entry;
        }
        
        offset += entry->rec_len;
        if (offset >= BLOCK_SIZE) break;
        
        entry = get_next_directory_entry(entry);
    }
    
    if (!found_slot && prev_entry != NULL) {
        uint16_t actual_len = get_entry_record_len(prev_entry->name_len);
        
        if (prev_entry->rec_len >= actual_len + needed_len) {
            uint32_t prev_offset = (uint8_t*)prev_entry - (uint8_t*)&temp_buff;
            uint32_t new_entry_offset = prev_offset + actual_len;
            
            if (new_entry_offset + needed_len <= BLOCK_SIZE) {
                entry = (struct EXT2DirectoryEntry*)((uint8_t*)prev_entry + actual_len);
                entry->rec_len = prev_entry->rec_len - actual_len;
                prev_entry->rec_len = actual_len;
                found_slot = true;
            }
        }
    }
    
    if (!found_slot) return 15;

    uint32_t new_inode_idx = allocate_node();
    if (new_inode_idx == 0) return 16; 
    
    struct EXT2Inode new_inode;
    memset(&new_inode, 0, sizeof(struct EXT2Inode));
    
    if (request->buffer_size == 0) {
        // CREATE dir
        new_inode.i_mode = EXT2_S_IFDIR;
        new_inode.i_size = BLOCK_SIZE;
        new_inode.i_blocks = BLOCK_SIZE / 512;
        
        init_directory_table(&new_inode, new_inode_idx, request->parent_inode);
        sync_node(&new_inode, new_inode_idx);
        uint32_t bgd_idx = inode_to_bgd(new_inode_idx);
        cached_bgdt.table[bgd_idx].bg_used_dirs_count++;
        
        entry->file_type = EXT2_FT_DIR;
    }
    else {
        // CREATE file
        new_inode.i_mode = EXT2_S_IFREG;
        new_inode.i_size = request->buffer_size;
        uint32_t blocks_needed = (request->buffer_size + BLOCK_SIZE - 1) / BLOCK_SIZE;
        new_inode.i_blocks = blocks_needed * (BLOCK_SIZE / 512);
        
        allocate_node_blocks(request->buf, &new_inode, inode_to_bgd(new_inode_idx));
        sync_node(&new_inode, new_inode_idx);
        
        entry->file_type = EXT2_FT_REG_FILE;
    }
    
    entry->inode = new_inode_idx;
    entry->name_len = request->name_len;
    char *entry_name_ptr = get_entry_name(entry);
    
    uint32_t entry_offset = (uint8_t*)entry - (uint8_t*)&temp_buff;
    uint32_t name_offset = entry_offset + sizeof(struct EXT2DirectoryEntry);
    if (name_offset + request->name_len <= BLOCK_SIZE) {
        memcpy(entry_name_ptr, request->name, request->name_len);
    }
    else {
        return 17;
    }
    
    write_blocks(&temp_buff, parent.i_block[0], 1);

    write_blocks(&cached_sb, 1, 1);
    write_blocks(&cached_bgdt, 2, 1);
    
    return 0; 
}

int8_t delete(struct EXT2DriverRequest request) {
    if (!request.name || request.name_len == 0) return -1; 
    struct EXT2Inode parent = get_inode(request.parent_inode);

    // Check parent directory valid
    if (!(parent.i_mode & EXT2_S_IFDIR)) return 3; 
    if (parent.i_block[0] == 0) return 3; 

    struct BlockBuffer dir_buff;
    read_blocks(&dir_buff, parent.i_block[0], 1);

    struct EXT2DirectoryEntry *entry = get_directory_entry(&dir_buff, 0);
    bool found = false;
    uint32_t del_offset = 0;
    
    while (del_offset < BLOCK_SIZE) {
        if (entry->rec_len == 0) break;
        if (entry->inode != 0 && entry->name_len == request.name_len && memcmp(get_entry_name(entry), request.name, request.name_len) == 0) {
            found = true;
            break;
        }
        
        del_offset += entry->rec_len;
        if (del_offset >= BLOCK_SIZE) break;
        entry = get_next_directory_entry(entry);
    }
    
    if (!found) return 1; // Entry not found
    uint32_t target_inode = entry->inode;
    
    if (request.is_directory || entry->file_type == EXT2_FT_DIR) {
        if (!is_directory_empty(target_inode)) {
            return 2; // Dirnya gak kosong
        }
        uint32_t bgd_idx = inode_to_bgd(target_inode);
        cached_bgdt.table[bgd_idx].bg_used_dirs_count--;
    }
    
    deallocate_node(target_inode);
    entry->inode = 0;
    
    write_blocks(&dir_buff, parent.i_block[0], 1);
    write_blocks(&cached_sb, 1, 1);
    write_blocks(&cached_bgdt, 2, 1);
    return 0; 
}

// =============================== MEMORY FUNC ======================================== */

uint32_t allocate_node(void) {
    for (uint32_t i = 0; i < GROUPS_COUNT; i++) {
        if (cached_bgdt.table[i].bg_free_inodes_count > 0) {
            struct BlockBuffer inode_bitmap;
            read_blocks(&inode_bitmap, cached_bgdt.table[i].bg_inode_bitmap, 1);
            
            uint32_t inode_index = find_free_bit(&inode_bitmap);
            if (inode_index != UINT32_MAX) {
                set_bit(&inode_bitmap, inode_index, true);
                write_blocks(&inode_bitmap, cached_bgdt.table[i].bg_inode_bitmap, 1);

                cached_bgdt.table[i].bg_free_inodes_count--;
                cached_sb.s_free_inodes_count--;

                return i * INODES_PER_GROUP + inode_index + 1;
            }
        }
    }
    return 0;  
}

void deallocate_node(uint32_t inode) {
    if (inode == 0) return;
    
    struct EXT2Inode node = get_inode(inode);
    uint32_t blocks_count = (node.i_blocks / (BLOCK_SIZE / 512)); 
    deallocate_blocks(node.i_block, blocks_count);
    
    uint32_t bgd_index = inode_to_bgd(inode);
    uint32_t local_index = inode_to_local(inode);
    
    struct BlockBuffer inode_bitmap;
    read_blocks(&inode_bitmap, cached_bgdt.table[bgd_index].bg_inode_bitmap, 1);
    
    set_bit(&inode_bitmap, local_index, false);
    write_blocks(&inode_bitmap, cached_bgdt.table[bgd_index].bg_inode_bitmap, 1);
    
    cached_bgdt.table[bgd_index].bg_free_inodes_count++;
    cached_sb.s_free_inodes_count++;
}

void deallocate_blocks(void *loc, uint32_t blocks) {
    uint32_t *locations = (uint32_t*)loc;
    struct BlockBuffer bitmap;
    uint32_t last_bgd = UINT32_MAX;
    bool bgd_loaded = false;
    
    deallocate_block(locations, blocks, &bitmap, 0, &last_bgd, &bgd_loaded);
    if (bgd_loaded && last_bgd != UINT32_MAX) {
        write_blocks(&bitmap, cached_bgdt.table[last_bgd].bg_block_bitmap, 1);
    }
}

uint32_t deallocate_block(uint32_t *locations, uint32_t blocks, struct BlockBuffer *bitmap, uint32_t depth, uint32_t *last_bgd, bool *bgd_loaded) {
    uint32_t direct_count = depth;
    direct_count = (blocks < DIRECT_BLOCK_COUNT) ? blocks : DIRECT_BLOCK_COUNT;
    for (uint32_t i = 0; i < direct_count; i++) {
        if (locations[i] == 0) continue;
        
        uint32_t block_idx = locations[i];
        uint32_t bgd_idx = block_idx / BLOCKS_PER_GROUP;
        uint32_t local_block_idx = block_idx % BLOCKS_PER_GROUP;
        if (!(*bgd_loaded) || *last_bgd != bgd_idx) {
            if ((*bgd_loaded) && *last_bgd != UINT32_MAX) {
                write_blocks(bitmap, cached_bgdt.table[*last_bgd].bg_block_bitmap, 1);
            }
            read_blocks(bitmap, cached_bgdt.table[bgd_idx].bg_block_bitmap, 1);
            *last_bgd = bgd_idx;
            *bgd_loaded = true;
        }
        
        set_bit(bitmap, local_block_idx, false);
        cached_bgdt.table[bgd_idx].bg_free_blocks_count++;
        cached_sb.s_free_blocks_count++;
    }
    
    // Single indirect block
    if (blocks > DIRECT_BLOCK_COUNT && locations[SINGLE_INDIRECT_INDEX] != 0) {
        deallocate_indirect_blocks(locations[SINGLE_INDIRECT_INDEX], 1, bitmap, last_bgd, bgd_loaded);
    }
    
    // Double indirect block
    if (blocks > DIRECT_BLOCK_COUNT + BLOCK_POINTERS_PER_BLOCK &&  locations[DOUBLE_INDIRECT_INDEX] != 0) {
        deallocate_indirect_blocks(locations[DOUBLE_INDIRECT_INDEX], 2, bitmap, last_bgd, bgd_loaded);
    }
    
    // Triple indirect block
    if (blocks > DIRECT_BLOCK_COUNT + BLOCK_POINTERS_PER_BLOCK + (BLOCK_POINTERS_PER_BLOCK * BLOCK_POINTERS_PER_BLOCK) && locations[TRIPLE_INDIRECT_INDEX] != 0) {
        deallocate_indirect_blocks(locations[TRIPLE_INDIRECT_INDEX], 3, bitmap, last_bgd, bgd_loaded);
    }
    return *last_bgd;
}

void allocate_node_blocks(void *ptr, struct EXT2Inode *node, uint32_t prefered_bgd) {
    uint32_t blocks_needed = (node->i_blocks / (BLOCK_SIZE / 512)); 
    uint8_t *data = (uint8_t*)ptr;
    uint32_t blocks_allocated = 0;
    uint32_t direct_blocks = (blocks_needed < DIRECT_BLOCK_COUNT) ? blocks_needed : DIRECT_BLOCK_COUNT;
    for (uint32_t i = 0; i < direct_blocks; i++) {
        uint32_t block_addr = allocate_single_block(prefered_bgd);
        if (block_addr == 0) return; // No space
        
        node->i_block[i] = block_addr;
        if (data != NULL) {
            struct BlockBuffer write_buffer;
            memset(&write_buffer, 0, BLOCK_SIZE);
            
            uint32_t offset = i * BLOCK_SIZE;
            uint32_t bytes_to_copy = BLOCK_SIZE;
            
            if (node->i_size < (offset + BLOCK_SIZE)) {
                if (node->i_size > offset) {
                    bytes_to_copy = node->i_size - offset;
                }
                else {
                    bytes_to_copy = 0;
                }
            }
            if (bytes_to_copy > 0) {
                memcpy(write_buffer.buf, data + offset, bytes_to_copy);
            }
            write_blocks(&write_buffer, block_addr, 1);
        }
        blocks_allocated++;
    }
    if (blocks_allocated >= blocks_needed) return;
    
    uint32_t remaining = blocks_needed - blocks_allocated;
    uint32_t single_indirect_blocks = (remaining < BLOCK_POINTERS_PER_BLOCK) ? remaining : BLOCK_POINTERS_PER_BLOCK;
    
    if (single_indirect_blocks > 0) {
        uint32_t indirect_block = allocate_single_block(prefered_bgd);
        if (indirect_block == 0) return; // No space
        
        node->i_block[SINGLE_INDIRECT_INDEX] = indirect_block;
        
        uint32_t allocated = allocate_indirect_blocks(node, data, blocks_allocated, single_indirect_blocks, 1, indirect_block, prefered_bgd);
        blocks_allocated += allocated;
        remaining -= allocated;
    }
    if (blocks_allocated >= blocks_needed) return;
    
    uint32_t double_indirect_capacity = BLOCK_POINTERS_PER_BLOCK * BLOCK_POINTERS_PER_BLOCK;
    uint32_t double_indirect_blocks = (remaining < double_indirect_capacity) ? remaining : double_indirect_capacity;
    
    if (double_indirect_blocks > 0) {
        uint32_t double_indirect_block = allocate_single_block(prefered_bgd);
        if (double_indirect_block == 0) return; // No space
        node->i_block[DOUBLE_INDIRECT_INDEX] = double_indirect_block;
        
        uint32_t allocated = allocate_indirect_blocks(node, data, blocks_allocated, double_indirect_blocks, 2, double_indirect_block, prefered_bgd);
        blocks_allocated += allocated;
        remaining -= allocated;
    }
    
    if (blocks_allocated >= blocks_needed) return;
    
    // Triple indirect blocks
    if (remaining > 0) {
        uint32_t triple_indirect_block = allocate_single_block(prefered_bgd);
        if (triple_indirect_block == 0) return; // No space
        
        node->i_block[TRIPLE_INDIRECT_INDEX] = triple_indirect_block;
        allocate_indirect_blocks(node, data, blocks_allocated, remaining, 3, triple_indirect_block, prefered_bgd);
    }
}

void sync_node(struct EXT2Inode *node, uint32_t inode_idx) {
    uint32_t bgd_index = inode_to_bgd(inode_idx);
    uint32_t local_index = inode_to_local(inode_idx);
    uint32_t inode_table_block = cached_bgdt.table[bgd_index].bg_inode_table;
    uint32_t block_offset = local_index / INODES_PER_TABLE;
    uint32_t block_index = local_index % INODES_PER_TABLE;

    struct BlockBuffer inode_block_buffer;
    read_blocks(&inode_block_buffer, inode_table_block + block_offset, 1);
    
    struct EXT2Inode* inode_in_block = (struct EXT2Inode*)&inode_block_buffer;
    memcpy(&inode_in_block[block_index], node, sizeof(struct EXT2Inode));

    write_blocks(&inode_block_buffer, inode_table_block + block_offset, 1);
}

uint32_t get_physical_block(struct EXT2Inode *node, uint32_t logical_block_index) {
    if (logical_block_index < DIRECT_BLOCK_COUNT) {
        return node->i_block[logical_block_index];
    } 
    else if (logical_block_index < DIRECT_BLOCK_COUNT + BLOCK_POINTERS_PER_BLOCK) {
        // Single indirect
        if (node->i_block[SINGLE_INDIRECT_INDEX] == 0) return UINT32_MAX;
        struct BlockBuffer indirect_block;
        uint32_t indirect_index = logical_block_index - DIRECT_BLOCK_COUNT;
        read_blocks(&indirect_block, node->i_block[SINGLE_INDIRECT_INDEX], 1);

        uint32_t *block_pointers = (uint32_t*)indirect_block.buf;
        return block_pointers[indirect_index];
        
    } 
    else if (logical_block_index < DIRECT_BLOCK_COUNT + BLOCK_POINTERS_PER_BLOCK + (BLOCK_POINTERS_PER_BLOCK * BLOCK_POINTERS_PER_BLOCK)) {
        // Double indirect
        if (node->i_block[DOUBLE_INDIRECT_INDEX] == 0) return UINT32_MAX;

        struct BlockBuffer first_indirect_block;
        uint32_t offset = logical_block_index - DIRECT_BLOCK_COUNT - BLOCK_POINTERS_PER_BLOCK;
        uint32_t first_index = offset / BLOCK_POINTERS_PER_BLOCK;
        uint32_t second_index = offset % BLOCK_POINTERS_PER_BLOCK;
        read_blocks(&first_indirect_block, node->i_block[DOUBLE_INDIRECT_INDEX], 1);
        uint32_t *first_level_pointers = (uint32_t*)first_indirect_block.buf;
        if (first_level_pointers[first_index] == 0) return UINT32_MAX;

        struct BlockBuffer second_indirect_block;
        read_blocks(&second_indirect_block, first_level_pointers[first_index], 1);
        uint32_t *second_level_pointers = (uint32_t*)second_indirect_block.buf;

        return second_level_pointers[second_index];
    } 
    else {
        // Triple indirect
        if (node->i_block[TRIPLE_INDIRECT_INDEX] == 0) return UINT32_MAX;

        struct BlockBuffer first_indirect_block;
        read_blocks(&first_indirect_block, node->i_block[TRIPLE_INDIRECT_INDEX], 1);
        uint32_t *first_level_pointers = (uint32_t*)first_indirect_block.buf;

        uint32_t offset = logical_block_index - DIRECT_BLOCK_COUNT - BLOCK_POINTERS_PER_BLOCK - (BLOCK_POINTERS_PER_BLOCK * BLOCK_POINTERS_PER_BLOCK);
        uint32_t blocks_per_double = BLOCK_POINTERS_PER_BLOCK * BLOCK_POINTERS_PER_BLOCK;
        uint32_t first_index = offset / blocks_per_double;
        uint32_t remainder = offset % blocks_per_double;
        uint32_t second_index = remainder / BLOCK_POINTERS_PER_BLOCK;
        uint32_t third_index = remainder % BLOCK_POINTERS_PER_BLOCK;

        if (first_level_pointers[first_index] == 0) return UINT32_MAX;
        struct BlockBuffer second_indirect_block;
        read_blocks(&second_indirect_block, first_level_pointers[first_index], 1);
        uint32_t *second_level_pointers = (uint32_t*)second_indirect_block.buf;

        if (second_level_pointers[second_index] == 0) return UINT32_MAX;
        struct BlockBuffer third_indirect_block;
        read_blocks(&third_indirect_block, second_level_pointers[second_index], 1);
        uint32_t *third_level_pointers = (uint32_t*)third_indirect_block.buf;

        return third_level_pointers[third_index];
    }
}

uint32_t allocate_single_block(uint32_t preferred_bgd) {
    uint32_t current_bgd = preferred_bgd;
    
    for (uint32_t attempt = 0; attempt < GROUPS_COUNT; attempt++) {
        if (cached_bgdt.table[current_bgd].bg_free_blocks_count > 0) {
            struct BlockBuffer block_bitmap;
            read_blocks(&block_bitmap, cached_bgdt.table[current_bgd].bg_block_bitmap, 1);
            
            uint32_t local_block_index = find_free_bit(&block_bitmap);
            if (local_block_index != UINT32_MAX) {
                set_bit(&block_bitmap, local_block_index, true);
                write_blocks(&block_bitmap, cached_bgdt.table[current_bgd].bg_block_bitmap, 1);
                cached_bgdt.table[current_bgd].bg_free_blocks_count--;
                cached_sb.s_free_blocks_count--;
                uint32_t global_block_index = current_bgd * BLOCKS_PER_GROUP + local_block_index;
                return global_block_index;
            }
        }
        current_bgd = (current_bgd + 1) % GROUPS_COUNT;
    }
    return 0; 
}

uint32_t allocate_indirect_blocks(struct EXT2Inode *node, uint8_t *data, uint32_t logical_start, uint32_t blocks_count, uint32_t depth, uint32_t indirect_block_addr, uint32_t preferred_bgd) {
    if (depth == 0 || blocks_count == 0) return 0;
    struct BlockBuffer indirect_buffer;
    memset(&indirect_buffer, 0, BLOCK_SIZE);
    uint32_t *pointers = (uint32_t*)indirect_buffer.buf;
    uint32_t blocks_allocated = 0;
    
    if (depth == 1) {
        for (uint32_t i = 0; i < blocks_count && i < BLOCK_POINTERS_PER_BLOCK; i++) {
            uint32_t block_addr = allocate_single_block(preferred_bgd);
            if (block_addr == 0) break; // Out of space
            
            pointers[i] = block_addr;
            if (data != NULL) {
                struct BlockBuffer write_buffer;
                memset(&write_buffer, 0, BLOCK_SIZE);
                
                uint32_t data_offset = (logical_start + i) * BLOCK_SIZE;
                uint32_t bytes_to_copy = BLOCK_SIZE;
                
                if (node->i_size < (data_offset + BLOCK_SIZE)) {
                    if (node->i_size > data_offset) {
                        bytes_to_copy = node->i_size - data_offset;
                    }
                    else {
                        bytes_to_copy = 0;
                    }
                }
                if (bytes_to_copy > 0) memcpy(write_buffer.buf, data + data_offset, bytes_to_copy);
                write_blocks(&write_buffer, block_addr, 1);
            }
            
            blocks_allocated++;
        }
    }
    else {
        uint32_t blocks_per_entry = 1;
        for (uint32_t d = 1; d < depth; d++) {
            blocks_per_entry *= BLOCK_POINTERS_PER_BLOCK;
        }
        
        uint32_t remaining = blocks_count;
        uint32_t current_logical = logical_start;
        
        for (uint32_t i = 0; i < BLOCK_POINTERS_PER_BLOCK && remaining > 0; i++) {
            uint32_t sub_indirect_block = allocate_single_block(preferred_bgd);
            if (sub_indirect_block == 0) break; // 
            
            pointers[i] = sub_indirect_block;
            
            uint32_t blocks_for_this_entry = (remaining > blocks_per_entry) ? blocks_per_entry : remaining;
            uint32_t allocated = allocate_indirect_blocks(node, data, current_logical, blocks_for_this_entry, depth - 1,sub_indirect_block, preferred_bgd);
            
            blocks_allocated += allocated;
            remaining -= allocated;
            current_logical += allocated;
            
            if (allocated < blocks_for_this_entry) break; 
        }
    }
    write_blocks(&indirect_buffer, indirect_block_addr, 1);
    
    return blocks_allocated;
}

void deallocate_indirect_blocks(uint32_t indirect_block_addr, uint32_t depth, struct BlockBuffer *bitmap, uint32_t *last_bgd, bool *bgd_loaded) {
    if (indirect_block_addr == 0 || depth == 0) return;
    
    struct BlockBuffer indirect_buffer;
    read_blocks(&indirect_buffer, indirect_block_addr, 1);
    uint32_t *pointers = (uint32_t*)indirect_buffer.buf;
    
    if (depth == 1) {
        for (uint32_t i = 0; i < BLOCK_POINTERS_PER_BLOCK; i++) {
            if (pointers[i] == 0) continue;
            
            uint32_t block_idx = pointers[i];
            uint32_t bgd_idx = block_idx / BLOCKS_PER_GROUP;
            uint32_t local_block_idx = block_idx % BLOCKS_PER_GROUP;
            
            if (!(*bgd_loaded) || *last_bgd != bgd_idx) {
                if ((*bgd_loaded) && *last_bgd != UINT32_MAX) {
                    write_blocks(bitmap, cached_bgdt.table[*last_bgd].bg_block_bitmap, 1);
                }
                read_blocks(bitmap, cached_bgdt.table[bgd_idx].bg_block_bitmap, 1);
                *last_bgd = bgd_idx;
                *bgd_loaded = true;
            }
            
            set_bit(bitmap, local_block_idx, false);
            cached_bgdt.table[bgd_idx].bg_free_blocks_count++;
            cached_sb.s_free_blocks_count++;
        }
    }
    else {
        for (uint32_t i = 0; i < BLOCK_POINTERS_PER_BLOCK; i++) {
            if (pointers[i] != 0) {
                deallocate_indirect_blocks(pointers[i], depth - 1, bitmap, last_bgd, bgd_loaded);
            }
        }
    }
    uint32_t bgd_idx = indirect_block_addr / BLOCKS_PER_GROUP;
    uint32_t local_block_idx = indirect_block_addr % BLOCKS_PER_GROUP;
    
    if (!(*bgd_loaded) || *last_bgd != bgd_idx) {
        if ((*bgd_loaded) && *last_bgd != UINT32_MAX) {
            write_blocks(bitmap, cached_bgdt.table[*last_bgd].bg_block_bitmap, 1);
        }
        read_blocks(bitmap, cached_bgdt.table[bgd_idx].bg_block_bitmap, 1);
        *last_bgd = bgd_idx;
        *bgd_loaded = true;
    }
    
    set_bit(bitmap, local_block_idx, false);
    cached_bgdt.table[bgd_idx].bg_free_blocks_count++;
    cached_sb.s_free_blocks_count++;
}

// =============================== HELPER FUNC ======================================== */

struct EXT2Inode get_inode(uint32_t inode) {
    struct EXT2Inode empty_inode;
    memset(&empty_inode, 0, sizeof(struct EXT2Inode));
    
    if (inode == 0 || inode > cached_sb.s_inodes_count) return empty_inode;
    
    uint32_t bgd_index = inode_to_bgd(inode);
    uint32_t local_inode_index = inode_to_local(inode);
    if (bgd_index >= GROUPS_COUNT) {
        return empty_inode;
    }
    struct BlockBuffer inode_bitmap;
    read_blocks(&inode_bitmap, cached_bgdt.table[bgd_index].bg_inode_bitmap, 1);
    
    uint32_t byte_index = local_inode_index / 8;
    uint8_t bit_offset = local_inode_index % 8;
    bool is_allocated = (inode_bitmap.buf[byte_index] >> bit_offset) & 1;
    
    if (!is_allocated) return empty_inode; 
    uint32_t inode_table_block = cached_bgdt.table[bgd_index].bg_inode_table;
    

    if (inode_table_block == 0 || inode_table_block >= cached_sb.s_blocks_count) return empty_inode;
    
    uint32_t block_offset = local_inode_index / INODES_PER_TABLE;
    uint32_t index_in_block = local_inode_index % INODES_PER_TABLE;

    struct BlockBuffer inode_block_buffer;
    read_blocks(&inode_block_buffer, inode_table_block + block_offset, 1);
    struct EXT2Inode* inode_in_block = (struct EXT2Inode*)&inode_block_buffer;
    return inode_in_block[index_in_block];
}

uint32_t find_free_bit(struct BlockBuffer *bitmap) {
    for (uint32_t i = 0; i < BLOCK_SIZE; i++) {
        if (bitmap->buf[i] != 0xFF) {
            for (uint8_t j = 0; j < 8; j++) {
                if (!((bitmap->buf[i] >> j) & 1)) {
                    return i * 8 + j;
                }
            }
        }
    }
    return UINT32_MAX;  
}

void set_bit(struct BlockBuffer *bitmap, uint32_t bit_index, bool value) {
    uint32_t byte_index = bit_index / 8;
    uint8_t bit_offset = bit_index % 8;
    if (value) {
        bitmap->buf[byte_index] |= (1 << bit_offset);
    }
    else {
        bitmap->buf[byte_index] &= ~(1 << bit_offset);
    }
}

int get_block_level(uint32_t blocks_needed) {
    if (blocks_needed < DIRECT_BLOCK_COUNT) {
        return 0; // direct 
    }
    else if (blocks_needed < DIRECT_BLOCK_COUNT + BLOCK_POINTERS_PER_BLOCK) {
        return 1; // single indirect
    }
    else if (blocks_needed < DIRECT_BLOCK_COUNT + BLOCK_POINTERS_PER_BLOCK + (BLOCK_POINTERS_PER_BLOCK * BLOCK_POINTERS_PER_BLOCK)) {
        return 2; // double indirect
    }
    else {
        return 3; // triple indirect
    }
}