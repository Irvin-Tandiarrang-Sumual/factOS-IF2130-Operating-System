#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "header/memory/paging.h"

__attribute__((aligned(0x1000))) struct PageDirectory _paging_kernel_page_directory = {
    .table = {
        [0] = {
            .flag.present_bit       = 1,
            .flag.write_bit         = 1,
            .flag.use_pagesize_4_mb = 1,
            .lower_address          = 0,
        },
        [0x300] = {
            .flag.present_bit       = 1,
            .flag.write_bit         = 1,
            .flag.use_pagesize_4_mb = 1,
            .lower_address          = 0,
        },
    }
};

static struct PageManagerState page_manager_state = {
    .page_frame_map = {
        [0]                            = true,
        [1 ... PAGE_FRAME_MAX_COUNT-1] = false
    },
    .free_page_frame_count = PAGE_FRAME_MAX_COUNT - 1,
    .last_allocated_frame_index = 0,
};

void update_page_directory_entry(
    struct PageDirectory *page_dir,
    void *physical_addr, 
    void *virtual_addr, 
    struct PageDirectoryEntryFlag flag
) {
    uint32_t page_index = ((uint32_t) virtual_addr >> 22) & 0x3FF;
    page_dir->table[page_index].flag          = flag;
    page_dir->table[page_index].lower_address = ((uint32_t) physical_addr >> 22) & 0x3FF;
    flush_single_tlb(virtual_addr);
}

void flush_single_tlb(void *virtual_addr) {
    asm volatile("invlpg (%0)" : /* <Empty> */ : "b"(virtual_addr): "memory");
}



/* --- Memory Management --- */
// TODO: Implement
bool paging_allocate_check(uint32_t amount_bytes) {
    uint32_t required_pages = (amount_bytes + PAGE_FRAME_SIZE - 1) / PAGE_FRAME_SIZE;
    if (required_pages == 0) {
        return true;
    }
    if (required_pages > page_manager_state.free_page_frame_count) {
        return false;
    }
    return true;
}


bool paging_allocate_user_page_frame(struct PageDirectory *page_dir, void *virtual_addr) {
    /**
     * TODO: Find free physical frame and map virtual frame into it
     * - Find free physical frame in page_manager_state.page_frame_map[] using any strategies
     * - Mark page_manager_state.page_frame_map[]
     * - Update page directory with user flags:
     *     > present bit    true
     *     > write bit      true
     *     > user bit       true
     *     > pagesize 4 mb  true
     */

    if (((uint32_t)virtual_addr >= 0XC0000000)) return false; 

    if (page_manager_state.free_page_frame_count == 0) return false; 

    if (((uint32_t)virtual_addr & 0x003FFFFF) != 0) return false; 

    uint32_t start_frame = (page_manager_state.last_allocated_frame_index + 1) % PAGE_FRAME_MAX_COUNT;
    uint32_t free_index = page_manager_state.last_allocated_frame_index; 
    do {
        if (!page_manager_state.page_frame_map[free_index] && free_index != 0) {
            page_manager_state.page_frame_map[free_index] = true;
            page_manager_state.free_page_frame_count--;
            page_manager_state.last_allocated_frame_index = (free_index + 1) % PAGE_FRAME_MAX_COUNT;

            void *physical_addr = (void *)(free_index * PAGE_FRAME_SIZE);

            struct PageDirectoryEntryFlag flag = {
                .present_bit = 1, 
                .write_bit = 1, 
                .user_supervisor_bit = 1, 
                .pwt_bit = 0,
                .pcd_bit = 0,
                .accessed_bit = 0,      
                .dirty_bit = 0,         
                .use_pagesize_4_mb = 1, 
            };

            update_page_directory_entry(page_dir, physical_addr, virtual_addr, flag);
            return true;
        }
        free_index = (free_index + 1) % PAGE_FRAME_MAX_COUNT;
    } while (free_index != start_frame);

    return false;
}

bool paging_free_user_page_frame(struct PageDirectory *page_dir, void *virtual_addr) {
    /* 
     * TODO: Deallocate a physical frame from respective virtual address
     * - Use the page_dir.table values to check mapped physical frame
     * - Remove the entry by setting it into 0
     */
    if (((uint32_t)virtual_addr >= 0xC0000000)) return false;
    uint32_t page_index = ((uint32_t) virtual_addr >> 22) & 0x3FF;

    if (page_dir->table[page_index].flag.present_bit == 0) {
        return false; 
    }

    if (page_dir->table[page_index].flag.user_supervisor_bit == 0) {
        return false; 
    }

    uint32_t frame_index = page_dir->table[page_index].lower_address;

    if (frame_index == 0 || frame_index >= PAGE_FRAME_MAX_COUNT) {
        return false; 
    }

    page_manager_state.page_frame_map[frame_index] = false;
    page_manager_state.free_page_frame_count++;

    struct PageDirectoryEntryFlag flag = {0};
    update_page_directory_entry(page_dir, NULL, virtual_addr, flag);

    return true;
}

