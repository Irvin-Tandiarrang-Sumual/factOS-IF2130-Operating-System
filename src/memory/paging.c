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
bool paging_allocate_check(uint32_t amount) {
    uint32_t needed = (amount + PAGE_FRAME_SIZE - 1) / PAGE_FRAME_SIZE;
    return page_manager_state.free_page_frame_count >= needed;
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
    int32_t pf_idx = -1;
    for (uint32_t i = 1; i < PAGE_FRAME_MAX_COUNT; i++) {
        if (!page_manager_state.page_frame_map[i]) {
            pf_idx = (int32_t)i;
            page_manager_state.page_frame_map[i] = true;
            if (page_manager_state.free_page_frame_count)
                page_manager_state.free_page_frame_count--;
            break;
        }
    }
    if (pf_idx < 0) return false;

    struct PageDirectoryEntryFlag flags = {0};
    flags.present_bit       = 1;
    flags.write_bit         = 1;
    flags.user_bit          = 1;
    flags.use_pagesize_4_mb = 1;

    uint32_t va_aligned = ((uint32_t)(virtual_addr) & ~(PAGE_FRAME_SIZE - 1));
    void *pa = (void*)((uint32_t)pf_idx * PAGE_FRAME_SIZE);

    update_page_directory_entry(page_dir, pa, (void*)va_aligned, flags);
    return true;
}

bool paging_free_user_page_frame(struct PageDirectory *page_dir, void *virtual_addr) {
    /* 
     * TODO: Deallocate a physical frame from respective virtual address
     * - Use the page_dir.table values to check mapped physical frame
     * - Remove the entry by setting it into 0
     */
    uint32_t va_aligned = ((uint32_t)(virtual_addr) & ~(PAGE_FRAME_SIZE - 1));
    uint32_t pd_idx = ((((uint32_t)(va_aligned)) >> 22) & 0x3FF);
    volatile struct PageDirectoryEntry *pde = &page_dir->table[pd_idx];

    if (!pde->flag.present_bit || !pde->flag.use_pagesize_4_mb) {
        return false; 
    }

    uint32_t pf_idx = ((uint32_t)pde->higher_address << 10) | (uint32_t)pde->lower_address;
    if (pf_idx < PAGE_FRAME_MAX_COUNT && pf_idx > 0 && page_manager_state.page_frame_map[pf_idx]) {
        page_manager_state.page_frame_map[pf_idx] = false;
        page_manager_state.free_page_frame_count++;
    }

    *(volatile uint32_t*)pde = 0;

    flush_single_tlb((void*)va_aligned);
    return true;
}

