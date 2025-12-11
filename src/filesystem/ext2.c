#include <stdint.h>
#include <stdbool.h>
#include "header/stdlib/string.h"
#include "header/filesystem/ext2.h"

const uint8_t fs_signature[BLOCK_SIZE] = {
    'C', 'o', 'u', 'r', 's', 'e', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ',  ' ',
    'D', 'e', 's', 'i', 'g', 'n', 'e', 'd', ' ', 'b', 'y', ' ', ' ', ' ', ' ',  ' ',
    'L', 'a', 'b', ' ', 'S', 'i', 's', 't', 'e', 'r', ' ', 'I', 'T', 'B', ' ',  ' ',
    'M', 'a', 'd', 'e', ' ', 'w', 'i', 't', 'h', ' ', '<', '3', ' ', ' ', ' ',  ' ',
    '-', '-', '-', '-', '-', '-', '-', '-', '-', '-', '-', '2', '0', '2', '5', '\n',
    [BLOCK_SIZE-2] = 'O',
    [BLOCK_SIZE-1] = 'k',
};

// Global filesystem state
static struct EXT2Superblock super;
static struct EXT2BlockGroupDescriptorTable g_bgdt;

#define EXT2_DIRECT_COUNT 12u

// =================== REGULAR FUNCTIONS ============================*/

/**
 * Get the name of a directory entry.
 * The name is located immediately after the struct in memory.
 */
char *get_entry_name(void *entry) {
    if (!entry) return NULL;

    struct EXT2DirectoryEntry *de = (struct EXT2DirectoryEntry *)entry;
    
    // Validate record length
    if (de->rec_len < sizeof(struct EXT2DirectoryEntry))
        return NULL;

    // Validate name length fits in record
    uint16_t min_len = (uint16_t)(sizeof(struct EXT2DirectoryEntry) + de->name_len);
    if (de->rec_len < min_len)
        return NULL;

    return (char *)((uint8_t *)entry + sizeof(struct EXT2DirectoryEntry));
}

/**
 * Get a directory entry from a buffer at a specific offset.
 */
struct EXT2DirectoryEntry *get_directory_entry(void *ptr, uint32_t offset) {
    if (!ptr || offset >= BLOCK_SIZE) return NULL;
    return (struct EXT2DirectoryEntry *)((uint8_t *)ptr + offset);
}

/**
 * Get the next directory entry in the chain.
 */
struct EXT2DirectoryEntry *get_next_directory_entry(struct EXT2DirectoryEntry *entry) {
    if (entry == NULL) return NULL;
    if (entry->rec_len < sizeof(struct EXT2DirectoryEntry)) return NULL;
    return (struct EXT2DirectoryEntry *)((uint8_t *)entry + entry->rec_len);
}

/**
 * Calculate the aligned record length for a given name length.
 * Entries are aligned to 4 bytes.
 */
uint16_t get_entry_record_len(uint8_t name_len) {
    uint16_t min_size = (uint16_t)(sizeof(struct EXT2DirectoryEntry) + name_len);
    return (uint16_t)((min_size + 3u) & ~3u);
}

/**
 * Get the offset of the first real file/directory (skipping . and ..).
 */
uint32_t get_dir_first_child_offset(void *ptr) {
    if (!ptr) return 0;

    const uint8_t *base = (const uint8_t *)ptr;

    // Skip "."
    const struct EXT2DirectoryEntry *dot = (const struct EXT2DirectoryEntry *)base;
    uint16_t rl0 = dot->rec_len;
    if (rl0 < sizeof(struct EXT2DirectoryEntry) || (rl0 & 3) || rl0 > BLOCK_SIZE) return 0;

    // Skip ".."
    const struct EXT2DirectoryEntry *dotdot = (const struct EXT2DirectoryEntry *)(base + rl0);
    uint16_t rl1 = dotdot->rec_len;
    if (rl1 < sizeof(struct EXT2DirectoryEntry) || (rl1 & 3) || (rl0 + rl1) > BLOCK_SIZE) return 0;

    return (uint32_t)(rl0 + rl1);
}

/* --- Main Filesystem Functions --- */

uint32_t inode_to_bgd(uint32_t inode) {
    if (inode == 0 || super.s_inodes_per_group == 0) return 0; // Should handle error better
    return (inode - 1U) / super.s_inodes_per_group;
}

uint32_t inode_to_local(uint32_t inode) {
    if (inode == 0 || super.s_inodes_per_group == 0) return 0;
    return (inode - 1U) % super.s_inodes_per_group;
}

/**
 * Initialize a new directory block with "." and ".." entries.
 */
void init_directory_table(struct EXT2Inode *node, uint32_t inode, uint32_t parent_inode) {
    if (node == NULL || node->i_block[0] == 0) return;

    uint8_t buf[BLOCK_SIZE];
    memset(buf, 0, sizeof(buf));

    // Entry 1: "." (Current Directory)
    struct EXT2DirectoryEntry *dot = (struct EXT2DirectoryEntry *)buf;
    dot->inode     = inode;
    dot->rec_len   = get_entry_record_len(1);
    dot->name_len  = 1;
    dot->file_type = EXT2_FT_DIR;
    ((char *)(dot + 1))[0] = '.';

    // Entry 2: ".." (Parent Directory)
    struct EXT2DirectoryEntry *dotdot = (struct EXT2DirectoryEntry *)((uint8_t *)buf + dot->rec_len);
    dotdot->inode     = parent_inode;
    dotdot->name_len  = 2;
    dotdot->file_type = EXT2_FT_DIR;
    dotdot->rec_len   = (uint16_t)(BLOCK_SIZE - dot->rec_len); // Take remaining space
    ((char *)(dotdot + 1))[0] = '.';
    ((char *)(dotdot + 1))[1] = '.';

    // Update Inode
    node->i_mode   = EXT2_S_IFDIR;
    node->i_size   = BLOCK_SIZE;
    node->i_blocks = 1;
    for (int i = 1; i < 15; ++i) node->i_block[i] = 0;

    write_blocks(buf, node->i_block[0], 1);
}

bool is_empty_storage(void) {
    struct BlockBuffer boot;
    read_blocks(&boot, BOOT_SECTOR, 1);

    // Check if boot sector matches our signature
    return memcmp(boot.buf, fs_signature, sizeof(fs_signature) - 1) != 0;
}

void create_ext2(void) {
    // 1. Write Signature
    struct BlockBuffer boot = {0};
    memcpy(boot.buf, fs_signature, sizeof(fs_signature) - 1);
    write_blocks(&boot, BOOT_SECTOR, 1);

    // 2. Initialize Superblock
    memset(&super, 0, sizeof(super));
    super.s_inodes_count        = INODES_PER_GROUP * GROUPS_COUNT;
    super.s_blocks_count        = (uint32_t)(DISK_SPACE / BLOCK_SIZE);
    super.s_free_blocks_count   = super.s_blocks_count;
    super.s_free_inodes_count   = super.s_inodes_count;
    super.s_first_data_block    = 1;
    super.s_first_ino           = 1;
    super.s_blocks_per_group    = BLOCKS_PER_GROUP;
    super.s_frags_per_group     = BLOCKS_PER_GROUP;
    super.s_inodes_per_group    = INODES_PER_GROUP;
    super.s_magic               = EXT2_SUPER_MAGIC;

    // 3. Initialize Block Group Descriptors
    memset(&g_bgdt, 0, sizeof(g_bgdt));
    uint8_t zero_buf[BLOCK_SIZE] = {0};
    uint32_t total_reserved = 0;

    for (uint32_t g = 0; g < GROUPS_COUNT; g++) {
        uint32_t base = g * BLOCKS_PER_GROUP;
        uint32_t bias = (g == 0) ? 3 : 0; // Boot + SB + BGDT reserved in group 0

        struct EXT2BlockGroupDescriptor *d = &g_bgdt.table[g];
        d->bg_block_bitmap = base + bias + 0;
        d->bg_inode_bitmap = base + bias + 1;
        d->bg_inode_table  = base + bias + 2;
        d->bg_free_blocks_count = (uint16_t)BLOCKS_PER_GROUP;
        d->bg_free_inodes_count = (uint16_t)INODES_PER_GROUP;
        d->bg_used_dirs_count   = 0;

        // Clear bitmaps and inode table on disk
        write_blocks(zero_buf, d->bg_block_bitmap, 1);
        write_blocks(zero_buf, d->bg_inode_bitmap, 1);
        for (uint32_t k = 0; k < INODES_TABLE_BLOCK_COUNT; k++)
            write_blocks(zero_buf, d->bg_inode_table + k, 1);

        // Mark metadata blocks as used in block bitmap
        uint8_t bm[BLOCK_SIZE];
        read_blocks(bm, d->bg_block_bitmap, 1);
        uint32_t used_here = 0;

        // Mark block bitmap, inode bitmap, inode table
        uint32_t meta_blocks[] = {d->bg_block_bitmap, d->bg_inode_bitmap};
        for(int i=0; i<2; i++) {
            uint32_t bit = meta_blocks[i] - base;
            bm[bit >> 3] |= (1 << (bit & 7));
            used_here++;
        }
        for (uint32_t k = 0; k < INODES_TABLE_BLOCK_COUNT; k++) {
            uint32_t bit = (d->bg_inode_table + k) - base;
            bm[bit >> 3] |= (1 << (bit & 7));
            used_here++;
        }

        // Mark Boot, SB, BGDT in group 0
        if (g == 0) {
            for (uint32_t b = 0; b < 3; b++) {
                bm[b >> 3] |= (1 << (b & 7));
            }
            used_here += 3;
        }

        write_blocks(bm, d->bg_block_bitmap, 1);
        d->bg_free_blocks_count -= (uint16_t)used_here;
        total_reserved += used_here;
    }

    super.s_free_blocks_count -= total_reserved;

    // 4. Create Root Directory (Inode 2)
    const uint32_t root_inode = 2;
    uint32_t root_bgd = inode_to_bgd(root_inode);
    uint32_t root_local = inode_to_local(root_inode);
    struct EXT2BlockGroupDescriptor *g0 = &g_bgdt.table[root_bgd];

    // Mark inode 2 as used
    {
        uint8_t ibm[BLOCK_SIZE];
        read_blocks(ibm, g0->bg_inode_bitmap, 1);
        ibm[root_local >> 3] |= (1 << (root_local & 7));
        write_blocks(ibm, g0->bg_inode_bitmap, 1);
        g0->bg_free_inodes_count--;
        super.s_free_inodes_count--;
    }

    // Allocate data block for root
    struct EXT2Inode root = {0};
    root.i_mode = EXT2_S_IFDIR;
    root.i_size = BLOCK_SIZE;
    root.i_blocks = 1;

    {
        uint8_t bm[BLOCK_SIZE];
        read_blocks(bm, g0->bg_block_bitmap, 1);
        
        // Find free block
        uint32_t chosen_bit = 0xFFFFFFFF;
        for (uint32_t bit = 0; bit < BLOCKS_PER_GROUP; bit++) {
             if (!((bm[bit >> 3] >> (bit & 7)) & 1)) {
                 chosen_bit = bit;
                 break;
             }
        }

        bm[chosen_bit >> 3] |= (1 << (chosen_bit & 7));
        write_blocks(bm, g0->bg_block_bitmap, 1);
        g0->bg_free_blocks_count--;
        super.s_free_blocks_count--;

        root.i_block[0] = (root_bgd * BLOCKS_PER_GROUP) + chosen_bit;
        write_blocks(zero_buf, root.i_block[0], 1);
    }

    init_directory_table(&root, root_inode, root_inode);

    // Write Root Inode to Table
    {
        uint32_t table_blk = g0->bg_inode_table + (root_local / INODES_PER_TABLE);
        uint32_t off = (root_local % INODES_PER_TABLE) * sizeof(struct EXT2Inode);
        
        uint8_t blkbuf[BLOCK_SIZE];
        read_blocks(blkbuf, table_blk, 1);
        memcpy(blkbuf + off, &root, sizeof(root));
        write_blocks(blkbuf, table_blk, 1);
        
        g0->bg_used_dirs_count++;
    }

    // 5. Write Superblock and BGDT to disk
    struct BlockBuffer sbblk = {0};
    memcpy(sbblk.buf, &super, sizeof(super));
    write_blocks(&sbblk, 1, 1);

    struct BlockBuffer bgblk = {0};
    memcpy(bgblk.buf, &g_bgdt, sizeof(g_bgdt));
    write_blocks(&bgblk, 2, 1);
}

void initialize_filesystem_ext2(void) {
    if (is_empty_storage()) {
        create_ext2();
    }

    // Load Superblock
    struct BlockBuffer blk;
    read_blocks(&blk, 1, 1);
    memcpy(&super, blk.buf, sizeof(struct EXT2Superblock));

    // Load BGDT
    uint32_t bgdt_bytes = sizeof(struct EXT2BlockGroupDescriptorTable);
    uint32_t bgdt_blocks = (bgdt_bytes + BLOCK_SIZE - 1) / BLOCK_SIZE;
    uint8_t *dst = (uint8_t *)&g_bgdt;

    for (uint32_t i = 0; i < bgdt_blocks; i++) {
        read_blocks(&blk, 2 + i, 1);
        uint32_t offset = i * BLOCK_SIZE;
        uint32_t remaining = bgdt_bytes - offset;
        uint32_t copy_len = (remaining < BLOCK_SIZE) ? remaining : BLOCK_SIZE;
        memcpy(dst + offset, blk.buf, copy_len);
    }
}

bool is_directory_empty(uint32_t inode) {
    if (inode == 0) return true;

    // Load Inode
    uint32_t g = inode_to_bgd(inode);
    uint32_t local = inode_to_local(inode);
    if (g >= GROUPS_COUNT) return true;

    struct BlockBuffer itbl_blk;
    read_blocks(&itbl_blk, g_bgdt.table[g].bg_inode_table + (local / INODES_PER_TABLE), 1);
    struct EXT2Inode *itbl = (struct EXT2Inode *)itbl_blk.buf;
    struct EXT2Inode node = itbl[local % INODES_PER_TABLE];

    if (!(node.i_mode & EXT2_S_IFDIR)) return true;
    if (node.i_size == 0 || node.i_block[0] == 0) return true;

    // Check first block
    struct BlockBuffer dir_blk;
    read_blocks(&dir_blk, node.i_block[0], 1);

    uint32_t first_child_off = get_dir_first_child_offset(dir_blk.buf);
    if (first_child_off >= BLOCK_SIZE) return true;

    struct EXT2DirectoryEntry *child = get_directory_entry(dir_blk.buf, first_child_off);
    return (child == NULL || child->inode == 0);
}

/* --- CRUD Operations --- */

int8_t read_directory(struct EXT2DriverRequest *prequest) {
    if (!prequest) return -1;
    if (prequest->parent_inode == 0) return 3;

    // Load Parent Inode
    uint32_t p_bgd = inode_to_bgd(prequest->parent_inode);
    uint32_t p_loc = inode_to_local(prequest->parent_inode);
    if (p_bgd >= GROUPS_COUNT) return 3;

    struct BlockBuffer ibuf;
    read_blocks(&ibuf, g_bgdt.table[p_bgd].bg_inode_table + (p_loc / INODES_PER_TABLE), 1);
    struct EXT2Inode parent = ((struct EXT2Inode *)ibuf.buf)[p_loc % INODES_PER_TABLE];

    if (!(parent.i_mode & EXT2_S_IFDIR)) return 3;

    // Search for target in parent directory
    uint32_t target_inode = prequest->parent_inode; 

    if (prequest->name_len > 0) {
        if (!prequest->name) return -1;
        bool found = false;

        for (int i = 0; i < 12; i++) {
            if (parent.i_block[i] == 0) break;
            
            struct BlockBuffer dir_blk;
            read_blocks(&dir_blk, parent.i_block[i], 1);
            
            uint32_t off = 0;
            struct EXT2DirectoryEntry *ent = (struct EXT2DirectoryEntry *)dir_blk.buf;
            
            while (off < BLOCK_SIZE && ent->rec_len > 0) {
                if (ent->inode != 0) {
                    char *name = get_entry_name(ent);
                    if (ent->name_len == prequest->name_len && 
                        memcmp(name, prequest->name, prequest->name_len) == 0) {
                        target_inode = ent->inode;
                        found = true;
                        break;
                    }
                }
                off += ent->rec_len;
                if (off >= BLOCK_SIZE) break;
                ent = (struct EXT2DirectoryEntry *)((uint8_t *)dir_blk.buf + off);
            }
            if (found) break;
        }
        if (!found) return 2;
    }

    // Load Target Inode
    uint32_t t_bgd = inode_to_bgd(target_inode);
    uint32_t t_loc = inode_to_local(target_inode);
    if (t_bgd >= GROUPS_COUNT) return -1;

    read_blocks(&ibuf, g_bgdt.table[t_bgd].bg_inode_table + (t_loc / INODES_PER_TABLE), 1);
    struct EXT2Inode target = ((struct EXT2Inode *)ibuf.buf)[t_loc % INODES_PER_TABLE];

    if (!(target.i_mode & EXT2_S_IFDIR)) return 1; // Not a directory

    // Read directory content (files)
    if (!prequest->buf || prequest->buffer_size == 0) return 0;

    uint32_t to_copy = (target.i_size == 0) ? BLOCK_SIZE : target.i_size;
    if (to_copy > prequest->buffer_size) to_copy = prequest->buffer_size;

    uint8_t *dst = (uint8_t *)prequest->buf;
    uint32_t left = to_copy;

    for (int i = 0; i < 12 && left > 0; i++) {
        if (target.i_block[i] == 0) break;
        
        struct BlockBuffer data;
        read_blocks(&data, target.i_block[i], 1);
        
        uint32_t chunk = (left < BLOCK_SIZE) ? left : BLOCK_SIZE;
        memcpy(dst, data.buf, chunk);
        dst += chunk;
        left -= chunk;
    }

    return 0;
}

int8_t read(struct EXT2DriverRequest request) {
    if (!request.name || request.name_len == 0) return -1;
    if (request.parent_inode == 0) return 4;

    // Load Parent
    uint32_t p_bgd = inode_to_bgd(request.parent_inode);
    uint32_t p_loc = inode_to_local(request.parent_inode);
    if (p_bgd >= GROUPS_COUNT) return 4;

    struct BlockBuffer ibuf;
    read_blocks(&ibuf, g_bgdt.table[p_bgd].bg_inode_table + (p_loc / INODES_PER_TABLE), 1);
    struct EXT2Inode parent = ((struct EXT2Inode *)ibuf.buf)[p_loc % INODES_PER_TABLE];

    if (!(parent.i_mode & EXT2_S_IFDIR)) return 4;

    // Find File
    uint32_t found_inode = 0;
    for (int i = 0; i < 12; i++) {
        if (parent.i_block[i] == 0) continue;

        struct BlockBuffer dir_blk;
        read_blocks(&dir_blk, parent.i_block[i], 1);

        uint32_t off = 0;
        struct EXT2DirectoryEntry *ent = (struct EXT2DirectoryEntry *)dir_blk.buf;

        while (off < BLOCK_SIZE && ent->rec_len >= 8) {
            if (ent->inode != 0) {
                char *name = get_entry_name(ent);
                if (ent->name_len == request.name_len && 
                    memcmp(name, request.name, request.name_len) == 0) {
                    found_inode = ent->inode;
                    break;
                }
            }
            off += ent->rec_len;
            if (off >= BLOCK_SIZE) break;
            ent = (struct EXT2DirectoryEntry *)((uint8_t *)dir_blk.buf + off);
        }
        if (found_inode) break;
    }

    if (found_inode == 0) return 3;

    // Load File Inode
    uint32_t f_bgd = inode_to_bgd(found_inode);
    uint32_t f_loc = inode_to_local(found_inode);
    read_blocks(&ibuf, g_bgdt.table[f_bgd].bg_inode_table + (f_loc / INODES_PER_TABLE), 1);
    struct EXT2Inode file = ((struct EXT2Inode *)ibuf.buf)[f_loc % INODES_PER_TABLE];

    if (!(file.i_mode & EXT2_S_IFREG)) return 1;
    if (file.i_size > request.buffer_size) return 2;

    // Read Data
    uint8_t *dst = (uint8_t *)request.buf;
    uint32_t left = file.i_size;

    // Direct Blocks
    for (int i = 0; i < 12 && left > 0; i++) {
        if (file.i_block[i] == 0) break;
        struct BlockBuffer data;
        read_blocks(&data, file.i_block[i], 1);
        uint32_t chunk = (left < BLOCK_SIZE) ? left : BLOCK_SIZE;
        memcpy(dst, data.buf, chunk);
        dst += chunk;
        left -= chunk;
    }

    // Single Indirect
    if (left > 0 && file.i_block[12] != 0) {
        struct BlockBuffer ind;
        read_blocks(&ind, file.i_block[12], 1);
        uint32_t *ptrs = (uint32_t *)ind.buf;
        
        for (int i = 0; i < BLOCK_SIZE/4 && left > 0; i++) {
            if (ptrs[i] == 0) break;
            struct BlockBuffer data;
            read_blocks(&data, ptrs[i], 1);
            uint32_t chunk = (left < BLOCK_SIZE) ? left : BLOCK_SIZE;
            memcpy(dst, data.buf, chunk);
            dst += chunk;
            left -= chunk;
        }
    }

    return 0;
}

/* --- Allocation Helpers --- */

static uint32_t alloc_one_block_first_fit(uint32_t preferred_g) {
    uint32_t g = preferred_g;
    for (uint32_t i = 0; i < GROUPS_COUNT; i++) {
        if (g_bgdt.table[g].bg_free_blocks_count > 0) {
            struct BlockBuffer bm;
            read_blocks(&bm, g_bgdt.table[g].bg_block_bitmap, 1);
            
            for (uint32_t bit = 0; bit < BLOCKS_PER_GROUP; bit++) {
                if (!((bm.buf[bit >> 3] >> (bit & 7)) & 1)) {
                    // Found free block
                    bm.buf[bit >> 3] |= (1 << (bit & 7));
                    write_blocks(&bm, g_bgdt.table[g].bg_block_bitmap, 1);
                    
                    g_bgdt.table[g].bg_free_blocks_count--;
                    super.s_free_blocks_count--;
                    
                    return (g * BLOCKS_PER_GROUP) + bit;
                }
            }
        }
        g = (g + 1) % GROUPS_COUNT;
    }
    return 0;
}

uint32_t allocate_node(void) {
    for (uint32_t g = 0; g < GROUPS_COUNT; g++) {
        if (g_bgdt.table[g].bg_free_inodes_count > 0) {
            struct BlockBuffer bm;
            read_blocks(&bm, g_bgdt.table[g].bg_inode_bitmap, 1);
            
            for (uint32_t bit = 0; bit < INODES_PER_GROUP; bit++) {
                if (!((bm.buf[bit >> 3] >> (bit & 7)) & 1)) {
                    bm.buf[bit >> 3] |= (1 << (bit & 7));
                    write_blocks(&bm, g_bgdt.table[g].bg_inode_bitmap, 1);
                    
                    g_bgdt.table[g].bg_free_inodes_count--;
                    super.s_free_inodes_count--;
                    
                    return (g * INODES_PER_GROUP) + bit + 1;
                }
            }
        }
    }
    return 0;
}

static void allocate_directory_block(struct EXT2Inode *node, uint32_t prefered_bgd) {
    uint32_t blk = alloc_one_block_first_fit(prefered_bgd);
    if (blk == 0) return;
    node->i_block[0] = blk;
    struct BlockBuffer zero = {0};
    write_blocks(&zero, blk, 1);
}

void allocate_node_blocks(void *ptr, struct EXT2Inode *node, uint32_t prefered_bgd) {
    uint32_t blocks_needed = (node->i_blocks); // Assuming i_blocks is already set to block count
    uint8_t *data = (uint8_t *)ptr;
    uint32_t allocated = 0;

    // Direct Blocks
    for (int i = 0; i < 12 && allocated < blocks_needed; i++) {
        uint32_t blk = alloc_one_block_first_fit(prefered_bgd);
        if (blk == 0) return;
        node->i_block[i] = blk;
        
        struct BlockBuffer buf = {0};
        if (data) {
            uint32_t offset = allocated * BLOCK_SIZE;
            uint32_t size = (node->i_size > offset) ? (node->i_size - offset) : 0;
            if (size > BLOCK_SIZE) size = BLOCK_SIZE;
            memcpy(buf.buf, data + offset, size);
        }
        write_blocks(&buf, blk, 1);
        allocated++;
    }
    
    // Single Indirect
    if (allocated < blocks_needed) {
        uint32_t ind_blk = alloc_one_block_first_fit(prefered_bgd);
        if (ind_blk == 0) return;
        node->i_block[12] = ind_blk;
        
        struct BlockBuffer ind_buf = {0};
        uint32_t *ptrs = (uint32_t *)ind_buf.buf;
        
        for (int i = 0; i < BLOCK_SIZE/4 && allocated < blocks_needed; i++) {
            uint32_t blk = alloc_one_block_first_fit(prefered_bgd);
            if (blk == 0) break;
            ptrs[i] = blk;
            
            struct BlockBuffer buf = {0};
            if (data) {
                uint32_t offset = allocated * BLOCK_SIZE;
                uint32_t size = (node->i_size > offset) ? (node->i_size - offset) : 0;
                if (size > BLOCK_SIZE) size = BLOCK_SIZE;
                memcpy(buf.buf, data + offset, size);
            }
            write_blocks(&buf, blk, 1);
            allocated++;
        }
        write_blocks(&ind_buf, ind_blk, 1);
    }
}

void sync_node(struct EXT2Inode *node, uint32_t inode) {
    if (inode == 0) return;
    uint32_t g = inode_to_bgd(inode);
    uint32_t loc = inode_to_local(inode);
    
    struct BlockBuffer ibuf;
    uint32_t blk = g_bgdt.table[g].bg_inode_table + (loc / INODES_PER_TABLE);
    read_blocks(&ibuf, blk, 1);
    
    struct EXT2Inode *arr = (struct EXT2Inode *)ibuf.buf;
    memcpy(&arr[loc % INODES_PER_TABLE], node, sizeof(struct EXT2Inode));
    write_blocks(&ibuf, blk, 1);
}

uint32_t deallocate_block(uint32_t *locations, uint32_t blocks, struct BlockBuffer *bitmap, uint32_t depth, uint32_t *last_bgd, bool bgd_loaded) {
    (void)bitmap; (void)depth; (void)bgd_loaded;

    uint8_t bm[BLOCK_SIZE];
    uint32_t cur_group = (uint32_t)-1;

    for (uint32_t k = 0; k < blocks; ++k) {
        uint32_t blk = locations[k];
        if (blk == 0) continue;

        uint32_t g = blk / BLOCKS_PER_GROUP;
        uint32_t local = blk % BLOCKS_PER_GROUP;

        if (g != cur_group) {
            if (cur_group != (uint32_t)-1) {
                write_blocks(bm, g_bgdt.table[cur_group].bg_block_bitmap, 1);
            }
            read_blocks(bm, g_bgdt.table[g].bg_block_bitmap, 1);
            cur_group = g;
        }

        if ((bm[local >> 3] >> (local & 7)) & 1) {
            bm[local >> 3] &= ~(1 << (local & 7));
            g_bgdt.table[g].bg_free_blocks_count++;
            super.s_free_blocks_count++;
        }
    }

    if (cur_group != (uint32_t)-1) {
        write_blocks(bm, g_bgdt.table[cur_group].bg_block_bitmap, 1);
    }

    if (last_bgd) *last_bgd = cur_group;
    return (cur_group != (uint32_t)-1) ? cur_group : 0;
}

void deallocate_blocks(void *loc, uint32_t blocks) {
    uint32_t *i_block = (uint32_t *)loc;
    uint32_t remain   = blocks;
    uint32_t PPB      = BLOCK_SIZE / 4;

    // Direct Blocks
    {
        uint32_t take = (remain < EXT2_DIRECT_COUNT) ? remain : EXT2_DIRECT_COUNT;
        if (take > 0) {
            deallocate_block(i_block, take, NULL, 0, NULL, false);
            for (uint32_t i = 0; i < take; ++i) i_block[i] = 0;
            remain -= take;
        }
    }
    if (remain == 0) return;

    // Single Indirect
    if (i_block[EXT2_DIRECT_COUNT] != 0) {
        uint32_t ind_blk = i_block[EXT2_DIRECT_COUNT];
        uint32_t lvl[BLOCK_SIZE/4];
        read_blocks(lvl, ind_blk, 1);

        uint32_t take = (remain < PPB) ? remain : PPB;
        deallocate_block(lvl, take, NULL, 1, NULL, false);
        
        uint32_t ind_blk_arr[1] = {ind_blk};
        deallocate_block(ind_blk_arr, 1, NULL, 0, NULL, false);
        i_block[EXT2_DIRECT_COUNT] = 0;
        remain -= take;
    }
    if (remain == 0) return;

    // Double Indirect
    if (i_block[EXT2_DIRECT_COUNT + 1] != 0) {
        uint32_t dind_blk = i_block[EXT2_DIRECT_COUNT + 1];
        uint32_t lvl1[BLOCK_SIZE/4];
        read_blocks(lvl1, dind_blk, 1);

        for (uint32_t i = 0; i < PPB && remain > 0; ++i) {
            if (lvl1[i] == 0) continue;

            uint32_t ind_blk = lvl1[i];
            uint32_t lvl2[BLOCK_SIZE/4];
            read_blocks(lvl2, ind_blk, 1);

            uint32_t take = (remain < PPB) ? remain : PPB;
            deallocate_block(lvl2, take, NULL, 2, NULL, false);
            
            uint32_t ind_blk_arr[1] = {ind_blk};
            deallocate_block(ind_blk_arr, 1, NULL, 0, NULL, false);
            lvl1[i] = 0;

            remain -= take;
        }
        uint32_t dind_blk_arr[1] = {dind_blk};
        deallocate_block(dind_blk_arr, 1, NULL, 0, NULL, false);
        i_block[EXT2_DIRECT_COUNT + 1] = 0;
    }
}

void deallocate_node(uint32_t inode) {
    if (inode == 0) return;
    uint32_t g = inode_to_bgd(inode);
    uint32_t loc = inode_to_local(inode);
    
    // Read Inode to get blocks
    struct BlockBuffer ibuf;
    uint32_t blk = g_bgdt.table[g].bg_inode_table + (loc / INODES_PER_TABLE);
    read_blocks(&ibuf, blk, 1);
    struct EXT2Inode *node = &((struct EXT2Inode *)ibuf.buf)[loc % INODES_PER_TABLE];
    
    if (node->i_blocks > 0) {
        deallocate_blocks(node->i_block, node->i_blocks);
    }

    // Clear Inode Bitmap
    struct BlockBuffer bm;
    read_blocks(&bm, g_bgdt.table[g].bg_inode_bitmap, 1);
    bm.buf[loc >> 3] &= ~(1 << (loc & 7));
    write_blocks(&bm, g_bgdt.table[g].bg_inode_bitmap, 1);
    
    g_bgdt.table[g].bg_free_inodes_count++;
    super.s_free_inodes_count++;
    
    // Clear Inode on disk
    memset(node, 0, sizeof(struct EXT2Inode));
    write_blocks(&ibuf, blk, 1);
}

int8_t write(struct EXT2DriverRequest *request) {
    if (!request || !request->name || request->name_len == 0) return -1;
    if (request->parent_inode == 0) return 2;

    // Load Parent
    uint32_t p_bgd = inode_to_bgd(request->parent_inode);
    uint32_t p_loc = inode_to_local(request->parent_inode);
    struct BlockBuffer ibuf;
    read_blocks(&ibuf, g_bgdt.table[p_bgd].bg_inode_table + (p_loc / INODES_PER_TABLE), 1);
    struct EXT2Inode parent = ((struct EXT2Inode *)ibuf.buf)[p_loc % INODES_PER_TABLE];

    if (!(parent.i_mode & EXT2_S_IFDIR)) return 2;

    // Check for existing name
    struct BlockBuffer dir_blk;
    read_blocks(&dir_blk, parent.i_block[0], 1);
    
    struct EXT2DirectoryEntry *entry = (struct EXT2DirectoryEntry *)dir_blk.buf;
    struct EXT2DirectoryEntry *last = entry;
    uint32_t off = 0;
    
    while (off < BLOCK_SIZE && entry->rec_len > 0) {
        if (entry->inode != 0) {
            char *name = get_entry_name(entry);
            if (entry->name_len == request->name_len && 
                memcmp(name, request->name, request->name_len) == 0) {
                return 1; // Exists
            }
        }
        last = entry;
        off += entry->rec_len;
        if (off >= BLOCK_SIZE) break;
        entry = (struct EXT2DirectoryEntry *)((uint8_t *)dir_blk.buf + off);
    }

    // Allocate New Inode
    uint32_t new_ino = allocate_node();
    if (new_ino == 0) return -1;

    // Setup New Inode
    struct EXT2Inode new_node = {0};
    uint32_t n_bgd = inode_to_bgd(new_ino);

    if (request->buffer_size == 0) {
        // Directory
        new_node.i_mode = EXT2_S_IFDIR;
        new_node.i_size = BLOCK_SIZE;
        new_node.i_blocks = 1;
        allocate_directory_block(&new_node, n_bgd);
        init_directory_table(&new_node, new_ino, request->parent_inode);
        g_bgdt.table[n_bgd].bg_used_dirs_count++;
    } else {
        // File
        new_node.i_mode = EXT2_S_IFREG;
        new_node.i_size = request->buffer_size;
        new_node.i_blocks = (request->buffer_size + BLOCK_SIZE - 1) / BLOCK_SIZE;
        allocate_node_blocks(request->buf, &new_node, n_bgd);
    }
    sync_node(&new_node, new_ino);

    // Add Entry to Parent Directory
    uint16_t used = get_entry_record_len(last->name_len);
    uint16_t free_space = last->rec_len - used;
    uint16_t needed = get_entry_record_len(request->name_len);

    if (free_space < needed) {
        deallocate_node(new_ino);
        return -1; // No space in directory block (simplified)
    }

    last->rec_len = used;
    struct EXT2DirectoryEntry *new_ent = (struct EXT2DirectoryEntry *)((uint8_t *)last + used);
    new_ent->inode = new_ino;
    new_ent->rec_len = free_space;
    new_ent->name_len = request->name_len;
    new_ent->file_type = (request->buffer_size == 0) ? EXT2_FT_DIR : EXT2_FT_REG_FILE;
    memcpy(get_entry_name(new_ent), request->name, request->name_len);

    write_blocks(&dir_blk, parent.i_block[0], 1);

    // Update Metadata
    struct BlockBuffer meta;
    memcpy(meta.buf, &g_bgdt, sizeof(g_bgdt));
    write_blocks(&meta, 2, 1);
    
    memcpy(meta.buf, &super, sizeof(super));
    write_blocks(&meta, 1, 1);

    return 0;
}

int8_t delete(struct EXT2DriverRequest request) {
    // Placeholder for delete implementation
    // Original code had basic delete logic, but it wasn't fully robust.
    // For now, returning -1 as it wasn't critical for the "inserter" task unless replace is used.
    // But wait, inserter uses delete for replace. I should implement basic delete.
    
    if (request.parent_inode == 0) return 3;
    
    // Load Parent
    uint32_t p_bgd = inode_to_bgd(request.parent_inode);
    uint32_t p_loc = inode_to_local(request.parent_inode);
    struct BlockBuffer ibuf;
    read_blocks(&ibuf, g_bgdt.table[p_bgd].bg_inode_table + (p_loc / INODES_PER_TABLE), 1);
    struct EXT2Inode parent = ((struct EXT2Inode *)ibuf.buf)[p_loc % INODES_PER_TABLE];
    
    struct BlockBuffer dir_blk;
    read_blocks(&dir_blk, parent.i_block[0], 1);
    
    struct EXT2DirectoryEntry *entry = (struct EXT2DirectoryEntry *)dir_blk.buf;
    struct EXT2DirectoryEntry *prev = NULL;
    uint32_t off = 0;
    bool found = false;
    
    while (off < BLOCK_SIZE && entry->rec_len > 0) {
        if (entry->inode != 0) {
            char *name = get_entry_name(entry);
            if (entry->name_len == request.name_len && 
                memcmp(name, request.name, request.name_len) == 0) {
                found = true;
                break;
            }
        }
        prev = entry;
        off += entry->rec_len;
        if (off >= BLOCK_SIZE) break;
        entry = (struct EXT2DirectoryEntry *)((uint8_t *)dir_blk.buf + off);
    }
    
    if (!found) return 1;
    
    // Deallocate Inode
    deallocate_node(entry->inode);
    
    // Remove Entry (Merge with previous or mark inode 0)
    if (prev) {
        prev->rec_len += entry->rec_len;
    } else {
        entry->inode = 0; // First entry? Should not happen for . and ..
    }
    
    write_blocks(&dir_blk, parent.i_block[0], 1);
    
    // Update Metadata
    struct BlockBuffer meta;
    memcpy(meta.buf, &g_bgdt, sizeof(g_bgdt));
    write_blocks(&meta, 2, 1);
    memcpy(meta.buf, &super, sizeof(super));
    write_blocks(&meta, 1, 1);
    
    return 0;
}
