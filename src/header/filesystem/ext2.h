#ifndef _EXT2_H
#define _EXT2_H

#include "header/driver/disk.h"
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "header/stdlib/string.h"

/* -- IF2130 File System Constants -- */
#define BOOT_SECTOR 0
#define DISK_SPACE 4194304u // 4MB disk space
#define EXT2_SUPER_MAGIC 0xEF53
#define INODE_SIZE sizeof(struct EXT2Inode)
#define INODES_PER_TABLE (BLOCK_SIZE / INODE_SIZE)
#define GROUPS_COUNT (BLOCK_SIZE / sizeof(struct EXT2BlockGroupDescriptor)) / 2u
#define BLOCKS_PER_GROUP (DISK_SPACE / BLOCK_SIZE / GROUPS_COUNT)
#define INODES_TABLE_BLOCK_COUNT 16u 
#define INODES_PER_GROUP (INODES_PER_TABLE * INODES_TABLE_BLOCK_COUNT)

/* -- Inode Constants -- */
#define EXT2_S_IFREG 0x8000 // Regular file 
#define EXT2_S_IFDIR 0x4000 // Directory

/* -- File Type Constants -- */
/**
 * reference: 
 * - https://www.nongnu.org/ext2-doc/ext2.html#linked-directories
 * - Table 4.2. Defined Inode File Type Values
 */
#define EXT2_FT_UNKNOWN  0 
#define EXT2_FT_REG_FILE 1 
#define EXT2_FT_DIR      2 
#define EXT2_FT_NEXT     3 

/**
 * EXT2DriverRequest
 * Derived dand modified from FAT32DriverRequest legacy IF2130 OS 
 */
struct EXT2DriverRequest {
    void *buf;              // Buffer for read/write operations
    char *name;             // Name of the file/directory
    uint8_t name_len;       // Length of the name
    uint32_t parent_inode;  // Inode number of the parent directory
    uint32_t buffer_size;   // Size of the buffer
    bool is_directory;      // Flag indicating if the operation is for a directory
} __attribute__((packed));

/**
 * EXT2Superblock: 
 * - https://www.nongnu.org/ext2-doc/ext2.html#superblock
 */
struct EXT2Superblock {
    uint32_t s_inodes_count;        // Total number of inodes
    uint32_t s_blocks_count;        // Total number of blocks
    uint32_t s_r_blocks_count;      // Reserved blocks count
    uint32_t s_free_blocks_count;   // Free blocks count
    uint32_t s_free_inodes_count;   // Free inodes count
    uint32_t s_first_data_block;    // First data block ID
    uint32_t s_first_ino;           // First usable inode ID
    uint32_t s_blocks_per_group;    // Blocks per group
    uint32_t s_frags_per_group;     // Fragments per group
    uint32_t s_inodes_per_group;    // Inodes per group
    uint16_t s_magic;               // Magic signature (0xEF53)
    uint8_t s_prealloc_blocks;      // Preallocated blocks for files
    uint8_t s_prealloc_dir_blocks;  // Preallocated blocks for directories
} __attribute__((packed));

/**
 * EXT2 Block Group Descriptor structure.
 * Contains information about a block group.
 */
/**
 * reference: 
 * - https://www.nongnu.org/ext2-doc/ext2.html#block-group-descriptor-table
 */
struct EXT2BlockGroupDescriptor {
    uint32_t bg_block_bitmap;       // Block ID of block bitmap
    uint32_t bg_inode_bitmap;       // Block ID of inode bitmap
    uint32_t bg_inode_table;        // Block ID of inode table
    uint16_t bg_free_blocks_count;  // Free blocks in group
    uint16_t bg_free_inodes_count;  // Free inodes in group
    uint16_t bg_used_dirs_count;    // Directories count in group
    uint16_t bg_pad;                // Padding
    uint32_t bg_reserved[3];        // Reserved
} __attribute__((packed));

/**
 * Table of Block Group Descriptors.
 */
/**
 * reference: 
 * - https://www.nongnu.org/ext2-doc/ext2.html#block-group-descriptor-table
 */
struct EXT2BlockGroupDescriptorTable {
    struct EXT2BlockGroupDescriptor table[GROUPS_COUNT];
};

/**
 * EXT2Inode
 * Inode stands for index node, it is a data structure in a Unix-style file system that describes a file-system object such as a file or a directory.
 */
struct EXT2Inode {
    uint16_t i_mode;    // File type and access rights
    uint32_t i_size;    // File size in bytes
    uint32_t i_blocks;  // Number of blocks used
    uint32_t i_block[15]; // Pointers to data blocks (12 direct, 3 indirect)
} __attribute__((packed));

/**
 * Table of Inodes for a group.
 */
struct EXT2InodeTable {
    struct EXT2Inode table[INODES_PER_GROUP];
};

/**
 * EXT2 Directory Entry structure.
 * Represents an entry in a directory.
 */
struct EXT2DirectoryEntry {
    uint32_t inode;     // Inode number
    uint16_t rec_len;   // Record length
    uint16_t name_len;  // Name length
    uint8_t file_type;  // File type
} __attribute__((packed));

/**
 *  REGULAR function
 */


/**
 * Get the name of a directory entry.
 * @param entry Pointer to the directory entry.
 * @return Pointer to the name string (not null-terminated).
 */
char *get_entry_name(void *entry);

/**
 * Get a directory entry from a buffer at a specific offset.
 * @param ptr Pointer to the buffer containing directory entries.
 * @param offset Offset in bytes.
 * @return Pointer to the directory entry.
 */
struct EXT2DirectoryEntry *get_directory_entry(void *ptr, uint32_t offset);

/**
 * Get the next directory entry.
 * @param entry Pointer to the current directory entry.
 * @return Pointer to the next directory entry.
 */
struct EXT2DirectoryEntry *get_next_directory_entry(struct EXT2DirectoryEntry *entry);

/**
 * Calculate the record length for a directory entry with a given name length.
 * @param name_len Length of the name.
 * @return Aligned record length.
 */
uint16_t get_entry_record_len(uint8_t name_len);

/**
 * Get the offset of the first child entry in a directory (skipping . and ..).
 * @param ptr Pointer to the directory buffer.
 * @return Offset of the first child.
 */
uint32_t get_dir_first_child_offset(void *ptr);

/* =================== MAIN FUNCTION OF EXT32 FILESYSTEM ============================*/

/**
 * @brief get bgd index from inode, inode will starts at index 1
 * @param inode 1 to INODES_PER_GROUP * GROUP_COUNT
 * @return bgd index (0 to GROUP_COUNT - 1)
 */
uint32_t inode_to_bgd(uint32_t inode);

/**
 * @brief get inode local index in the corrresponding bgd
 * @param inode 1 to INODES_PER_GROUP * GROUP_COUNT
 * @return local index
 */
uint32_t inode_to_local(uint32_t inode);

/**
 * @brief create a new directory using given node
 * first item of directory table is its node location (name will be .)
 * second item of directory is its parent location (name will be ..)
 * @param node pointer of inode
 * @param inode inode that already allocated
 * @param parent_inode inode of parent directory (if root directory, the parent is itself)
 */
void init_directory_table(struct EXT2Inode *node, uint32_t inode, uint32_t parent_inode);

/**
 * @brief check whether filesystem signature is missing or not in boot sector
 *
 * @return true if memcmp(boot_sector, fs_signature) returning inequality
 */
bool is_empty_storage(void);

/**
 * @brief create a new EXT2 filesystem. Will write fs_signature into boot sector,
 * initialize super block, bgd table, block and inode bitmap, and create root directory
 */
void create_ext2(void);

/**
 * @brief Initialize file system driver state, if is_empty_storage() then create_ext2()
 * Else, read and cache super block (located at block 1) and bgd table (located at block 2) into state
 */
void initialize_filesystem_ext2(void);

/**
 * @brief check whether a directory table has children or not
 * @param inode of a directory table
 * @return true if first_child_entry->inode = 0
 */
bool is_directory_empty(uint32_t inode);

/* =============================== CRUD FUNC ======================================== */

/**
 * @brief EXT2 Folder / Directory read
 * @param request buf point to struct EXT2 Directory
 * @return Error code: 0 success - 1 not a folder - 2 not found - 3 parent folder invalid - -1 unknown
 */
int8_t read_directory(struct EXT2DriverRequest *prequest);

/**
 * @brief EXT2 read, read a file from file system
 * @param request All attribute will be used except is_dir for read, buffer_size will limit reading count
 * @return Error code: 0 success - 1 not a file - 2 not enough buffer - 3 not found - 4 parent folder invalid - -1 unknown
 */
int8_t read(struct EXT2DriverRequest request);

/**
 * @brief EXT2 write, write a file or a folder to file system
 *
 * @param All attribute will be used for write except is_dir, buffer_size == 0 then create a folder / directory. It is possible that exist file with name same as a folder
 * @return Error code: 0 success - 1 file/folder already exist - 2 invalid parent folder - -1 unknown
 */
int8_t write(struct EXT2DriverRequest *request);

/**
 * @brief EXT2 delete, delete a file or empty directory in file system
 *  @param request buf and buffer_size is unused, is_dir == true means delete folder (possible file with name same as folder)
 * @return Error code: 0 success - 1 not found - 2 folder is not empty - 3 parent folder invalid -1 unknown
 */
int8_t delete(struct EXT2DriverRequest request);

/* =============================== MEMORY ==========================================*/

/**
 * @brief get a free inode from the disk, assuming it is always
 * available
 * @return new inode
 */
uint32_t allocate_node(void); 

/**
 * @brief deallocate node from the disk, will also deallocate its used blocks
 * also all of the blocks of indirect blocks if necessary
 * @param inode that needs to be deallocated
 */
void deallocate_node(uint32_t inode);

/**
 * @brief deallocate node blocks
 * @param locations node->block
 * @param blocks number of blocks
 */
void deallocate_blocks(void *loc, uint32_t blocks);

/**
 * @brief deallocate block from the disk
 * @param locations block locations
 * @param blocks number of blocks
 * @param bitmap block bitmap
 * @param depth depth of the block
 * @param last_bgd last bgd that is used
 * @param bgd_loaded whether bgd is loaded or not
 * @return new last bgd
 */
uint32_t deallocate_block(uint32_t *locations, uint32_t blocks, struct BlockBuffer *bitmap, uint32_t depth, uint32_t *last_bgd, bool bgd_loaded);

/**
 * @brief write node->block in the given node, will allocate
 * at least node->blocks number of blocks, if first 12 item of node-> block
 * is not enough, will use indirect blocks
 * @param ptr the buffer that needs to be written
 * @param node pointer of the node
 * @param preffered_bgd it is located at the node inode bgd
 * 
 * @attention only implement until doubly indirect block, if you want to implement triply indirect block please increase the storage size to at least 256MB
 */
void allocate_node_blocks(void *ptr, struct EXT2Inode *node, uint32_t prefered_bgd);

/**
 * @brief update the node to the disk
 * @param node pointer of node
 * @param inode location of the node
 */
void sync_node(struct EXT2Inode *node, uint32_t inode);

#endif

