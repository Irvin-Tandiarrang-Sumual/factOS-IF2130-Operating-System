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
    if (required_pages == 0)
        return true;
    if (required_pages > page_manager_state.free_page_frame_count)
        return false;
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
    uint32_t free_physical_frame_index = (uint32_t)-1; 
    for (int i=1; i<PAGE_FRAME_MAX_COUNT; i++) { 
        if (!page_manager_state.page_frame_map[i]) {
            page_manager_state.page_frame_map[i] = true;
            page_manager_state.free_page_frame_count--;
            free_physical_frame_index = i;
            break;
        }
    }

    if (free_physical_frame_index == (uint32_t)-1)
        return false;

    struct PageDirectoryEntryFlag user_flags = {
        .present_bit = 1, 
        .write_bit = 1, 
        .user_supervisor_bit = 1, 
        .pwt_bit = 0,
        .pcd_bit = 0,
        .accessed_bit = 0,      
        .dirty_bit = 0,         
        .use_pagesize_4_mb = 1, 
    };

    update_page_directory_entry (
        page_dir,
        (void *) (free_physical_frame_index * PAGE_FRAME_SIZE),
        virtual_addr,
        user_flags
    );

    return true;
}

bool paging_free_user_page_frame(struct PageDirectory *page_dir, void *virtual_addr) {
    /* 
     * TODO: Deallocate a physical frame from respective virtual address
     * - Use the page_dir.table values to check mapped physical frame
     * - Remove the entry by setting it into 0
     */
    uint32_t page_index = ((uint32_t) virtual_addr >> 22) & 0x3FF;

    if (!page_dir->table[page_index].flag.present_bit) {
        return false; 
    }

    uint32_t physical_frame_address = (page_dir->table[page_index].lower_address << 22); 
    uint32_t physical_frame_index = physical_frame_address / PAGE_FRAME_SIZE;

    if (physical_frame_index < PAGE_FRAME_MAX_COUNT && page_manager_state.page_frame_map[physical_frame_index]) {
        page_manager_state.page_frame_map[physical_frame_index] = false;
        page_manager_state.free_page_frame_count++;

        struct PageDirectoryEntryFlag flags_not_present = {0}; 
        flags_not_present.use_pagesize_4_mb = 1; 

        update_page_directory_entry(
            page_dir,
            0,
            virtual_addr,
            flags_not_present
        );
        return true;
    }
    return false;
}

