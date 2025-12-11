#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <stdbool.h>

#include "header/filesystem/ext2.h"
#include "header/driver/disk.h"
#include "header/stdlib/string.h"

// Define disk size constants
#define DISK_SIZE_MB 4
#define DISK_SIZE_BYTES (DISK_SIZE_MB * 1024 * 1024)

// Global buffers for disk image manipulation
uint8_t *disk_image_data;
uint8_t *source_file_data;
uint8_t *verification_buffer;
bool replace_existing = false;

/**
 * Emulates reading blocks from the disk image in memory.
 * This function is called by the filesystem driver to read data.
 */
void read_blocks(void *ptr, uint32_t logical_block_address, uint8_t block_count) {
    for (int i = 0; i < block_count; i++) {
        memcpy(
            (uint8_t *)ptr + BLOCK_SIZE * i,
            disk_image_data + BLOCK_SIZE * (logical_block_address + i),
            BLOCK_SIZE
        );
    }
}

/**
 * Emulates writing blocks to the disk image in memory.
 * This function is called by the filesystem driver to write data.
 */
void write_blocks(const void *ptr, uint32_t logical_block_address, uint8_t block_count) {
    for (int i = 0; i < block_count; i++) {
        memcpy(
            disk_image_data + BLOCK_SIZE * (logical_block_address + i),
            (uint8_t *)ptr + BLOCK_SIZE * i,
            BLOCK_SIZE
        );
    }
}

int main(int argc, char *argv[]) {
    // Validate command line arguments
    if (argc < 4) {
        fprintf(stderr, "Usage: %s <source_file> <parent_inode_index> <disk_image> [--replace]\n", argv[0]);
        return 1;
    }

    // Check for optional replace flag
    if (argc > 4 && strcmp(argv[4], "--replace") == 0) {
        replace_existing = true;
    }

    // Allocate memory for buffers
    disk_image_data = malloc(DISK_SIZE_BYTES);
    source_file_data = malloc(DISK_SIZE_BYTES);
    verification_buffer = malloc(DISK_SIZE_BYTES);

    if (!disk_image_data || !source_file_data || !verification_buffer) {
        fprintf(stderr, "Memory allocation failed.\n");
        return 1;
    }

    // Load the disk image into memory
    FILE *disk_file = fopen(argv[3], "rb");
    if (!disk_file) {
        fprintf(stderr, "Failed to open disk image: %s\n", argv[3]);
        return 1;
    }
    fread(disk_image_data, DISK_SIZE_BYTES, 1, disk_file);
    fclose(disk_file);

    // Load the source file to be inserted
    FILE *src_file = fopen(argv[1], "rb");
    size_t src_filesize = 0;
    if (src_file != NULL) {
        fread(source_file_data, DISK_SIZE_BYTES, 1, src_file);
        fseek(src_file, 0, SEEK_END);
        src_filesize = ftell(src_file);
        fclose(src_file);
    }

    printf("Inserting File : %s\n", argv[1]);
    printf("Size           : %ld bytes\n", src_filesize);

    // Initialize filesystem driver
    initialize_filesystem_ext2();

    // Extract filename from path (e.g., "folder/file.txt" -> "file.txt")
    char *filename = strrchr(argv[1], '/');
    filename = (filename) ? filename + 1 : argv[1];
    uint8_t name_len = (uint8_t)strlen(filename);

    printf("Target Name    : %s\n", filename);

    // Prepare write request
    struct EXT2DriverRequest write_req;
    write_req.buf = source_file_data;
    write_req.buffer_size = src_filesize;
    write_req.name = filename;
    write_req.name_len = name_len;
    write_req.is_directory = false;
    sscanf(argv[2], "%u", &write_req.parent_inode);

    // Optional: Check if file already exists and compare content
    struct EXT2DriverRequest read_req = write_req;
    read_req.buf = verification_buffer;
    
    // Note: read() takes struct by value
    if (read(read_req) == 0) {
        bool content_match = true;
        for (uint32_t i = 0; i < src_filesize; i++) {
            if (verification_buffer[i] != source_file_data[i]) {
                content_match = false;
                break;
            }
        }
        if (content_match) {
            printf("File content matches existing file.\n");
        } else {
            printf("File exists but content differs.\n");
        }
    }

    // Perform write operation
    // Note: write() takes struct by pointer
    int result = write(&write_req);
    
    // Retry with replace if needed and enabled
    if (result == 1 && replace_existing) {
        printf("File exists, replacing...\n");
        // Note: delete() takes struct by value
        int del_res = delete(write_req);
        if (del_res == 0) {
             result = write(&write_req); 
        } else {
            printf("Failed to delete existing file (Error: %d)\n", del_res);
        }
    }

    // Handle result codes
    switch (result) {
        case 0: puts("Success: File written to disk image."); break;
        case 1: puts("Error: File already exists."); break;
        case 2: puts("Error: Invalid parent inode."); break;
        case 4: puts("Error: Storage full."); break;
        case 5: puts("Error: Filename too long."); break;
        default: printf("Error: Unknown error code %d\n", result); break;
    }

    // Save the modified disk image back to file
    disk_file = fopen(argv[3], "wb");
    fwrite(disk_image_data, DISK_SIZE_BYTES, 1, disk_file);
    fclose(disk_file);

    // Cleanup
    free(disk_image_data);
    free(source_file_data);
    free(verification_buffer);

    return 0;
}
