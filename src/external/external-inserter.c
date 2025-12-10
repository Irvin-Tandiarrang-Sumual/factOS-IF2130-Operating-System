#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#include "header/filesystem/ext2.h"
#include "header/driver/disk.h"
#include "header/stdlib/string.h"

#define DISK_SIZE 4
// Global variable
uint8_t *image_storage;
uint8_t *file_buffer;
uint8_t *read_buffer;
bool is_replace = false;

void read_blocks(void *ptr, uint32_t logical_block_address, uint8_t block_count) {
    for (int i = 0; i < block_count; i++) {
        memcpy(
            (uint8_t *)ptr + BLOCK_SIZE * i,
            image_storage + BLOCK_SIZE * (logical_block_address + i),
            BLOCK_SIZE);
    }
}

void write_blocks(const void *ptr, uint32_t logical_block_address, uint8_t block_count) {
    for (int i = 0; i < block_count; i++) {
        memcpy(
            image_storage + BLOCK_SIZE * (logical_block_address + i),
            (uint8_t *)ptr + BLOCK_SIZE * i,
            BLOCK_SIZE);
    }
}

int main(int argc, char *argv[]) {
    if (argc < 4) {
        fprintf(stderr, "inserter: ./inserter <file to insert> <parent cluster index> <storage>\n");
        exit(1);
    }

    if (argc > 4 && strcmp(argv[4], "--replace") == 0) {
        is_replace = true;
    }

    // Read storage into memory, requiring 4 MB memory
    image_storage = malloc(DISK_SIZE * 1024 * 1024);
    file_buffer = malloc(DISK_SIZE * 1024 * 1024);
    read_buffer = malloc(DISK_SIZE * 1024 * 1024);
    FILE *fptr = fopen(argv[3], "rb");
    fread(image_storage, DISK_SIZE * 1024 * 1024, 1, fptr);
    fclose(fptr);

    // Read target file, assuming file is less than 4 MiB
    FILE *fptr_target = fopen(argv[1], "rb");
    size_t filesize = 0;
    if (fptr_target == NULL) filesize = 0;
    else {
        fread(file_buffer, DISK_SIZE * 1024 * 1024, 1, fptr_target);
        fseek(fptr_target, 0, SEEK_END);
        filesize = ftell(fptr_target);
        fclose(fptr_target);
    }

    printf("Filename : %s\n", argv[1]);
    printf("Filesize : %ld bytes\n", filesize);

    // EXT2 operations
    initialize_filesystem_ext2();
    char *name = strrchr(argv[1], '/');
    if (name) name++;
    else name = argv[1];
    uint8_t filename_length = (uint8_t)strlen(name);
    struct EXT2DriverRequest request;
    struct EXT2DriverRequest reqread;
    printf("Filename       : %s\n", name);
    printf("Filename length: %d\n", filename_length);

    request.buf = file_buffer;
    request.buffer_size = filesize;
    request.name = name;
    request.name_len = filename_length;
    request.is_directory = false;
    sscanf(argv[2], "%u", &request.parent_inode);

    reqread = request;
    reqread.buf = read_buffer;
    int retcode = read(&reqread);
    if (retcode == 0)
    {
        bool same = true;
        for (uint32_t i = 0; i < filesize; i++)
        {
            if (read_buffer[i] != file_buffer[i])
            {
                printf("not same\n");
                same = false;
                break;
            }
        }
        if (same)
        {
            printf("same\n");
        }
    }

    retcode = write(&request);
    if (retcode == 1 && is_replace)
    {
        retcode = write(&request);
    }
    if (retcode == 0)
        puts("Write success");
    else if (retcode == 1)
        puts("Error: File/folder name already exist");
    else if (retcode == 2)
        puts("Error: Invalid parent node index");
    else if (retcode == 4)
        puts("Error: Directory block is full");
    else if (retcode == 5)
        puts("Error: File name exceeds allowed length");
    else
        puts("Error: Unknown error");

    // Write image in memory into original, overwrite them
    fptr = fopen(argv[3], "wb");
    fwrite(image_storage, DISK_SIZE * 1024 * 1024, 1, fptr);
    fclose(fptr);

    free(image_storage);
    free(read_buffer);
    free(file_buffer);

    return 0;
}