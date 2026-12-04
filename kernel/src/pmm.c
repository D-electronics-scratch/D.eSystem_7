// Designed for D.eSystem

// #include "video.h"
#include "main.h"
#include <limine.h>
#include "keyboard.h"
#include <stdint.h>
#include <stdbool.h>
#include "pmm.h"
#include <stddef.h>

//#define PAGE_SIZE 4096
#define PAGE_SIZE 4096ULL
#define PAGE_SHIFT 12
#define BITS_PER_BYTE 8ULL

struct pmm_region {
    uint64_t physical_start;
    uint64_t page_count;
    uint64_t bitmap_size_bytes;
    uint64_t free_pages;
    uint64_t *bitmap;
    uint64_t physicial_bitmap;
    
};


// variables
static struct pmm_region *regions;
static uint64_t count_region;
static uint64_t *bitmap;
static uint64_t max_pages;
static uint64_t used_pages;
static uint64_t free_pages;
static uint64_t bitmap_physical;
static uint64_t bitmap_size_bytes;
static uint64_t regions_size_bytes;
static uint64_t regions_physical;
static bool storage_regions_reserved;


//bool pmm_init(void);
//uint64_t pmm_aloc_page(void);
//void pmm_free_page(uint64_t physical_address);

static bool memory_ranges_overlap(
    uint64_t start_a,
    uint64_t size_a,
    uint64_t start_b,
    uint64_t size_b
);


static bool add_overflow_u64(uint64_t a, uint64_t b, uint64_t *result)
{
    if (result == NULL)
        return true;

    if (a > UINT64_MAX - b)
        return true;

    *result = a + b;
    return false;
}

static bool align_up_u64(uint64_t value, uint64_t alignment,
                         uint64_t *result)
{
    if (result == NULL || alignment == 0)
        return false;

    uint64_t remainder = value % alignment;

    if (remainder == 0) {
        *result = value;
        return true;
    }

    return !add_overflow_u64(
        value,
        alignment - remainder,
        result
    );
}

static bool calculate_bitmap_size(uint64_t pages,
                                  uint64_t *size)
{
    if (size == NULL)
        return false;

    uint64_t bytes = pages / BITS_PER_BYTE;

    if (pages % BITS_PER_BYTE != 0) {
        if (bytes == UINT64_MAX)
            return false;

        bytes++;
    }

    return align_up_u64(bytes, PAGE_SIZE, size);
}

static bool find_max_usable_address(uint64_t *max_address)
{
    if (max_address == NULL)
        return false;

    struct limine_memmap_response *map = get_memmap_response();

    if (map == NULL || map->entries == NULL || map->entry_count == 0)
        return false;

    uint64_t highest = 0;
    bool found = false;

    for (uint64_t i = 0; i < map->entry_count; i++) {

        struct limine_memmap_entry *entry = map->entries[i];

        if (entry == NULL)
            return false;

        if (entry->type != LIMINE_MEMMAP_USABLE)
            continue;

        if (entry->length == 0)
            continue;

        uint64_t end;

        if (add_overflow_u64(entry->base, entry->length, &end))
            return false;

        if (end > highest) {
            highest = end;
            found = true;
        }
    }

    if (!found)
        return false;

    *max_address = highest;
    return true;
}


static bool calculate_max_pages(uint64_t max_address,
                                uint64_t *pages)
{
    if (pages == NULL)
        return false;

    *pages = max_address / PAGE_SIZE;

    if (max_address % PAGE_SIZE != 0)
        (*pages)++;

    return *pages != 0;
}




static bool calculate_pmm_layout(void)
{
    uint64_t max_address;
    uint64_t pages;
    uint64_t bitmap_size;

    if (!find_max_usable_address(&max_address)) {
        return false;
    }
    if (!calculate_max_pages(max_address, &pages)) {
        return false;
    }
    if (!calculate_bitmap_size(pages, &bitmap_size)) {
        return false;
    }
    bitmap_size_bytes = bitmap_size;

    max_pages = pages;

    return true;
}

static bool find_bitmap_region(uint64_t *physical_address)
{
    if (physical_address == NULL || bitmap_size_bytes == 0)
        return false;

    struct limine_memmap_response *map = get_memmap_response();

    if (map == NULL || map->entries == NULL)
        return false;

    for (uint64_t i = 0; i < map->entry_count; i++) {

        struct limine_memmap_entry *entry = map->entries[i];

        if (entry == NULL)
            return false;

        if (entry->type != LIMINE_MEMMAP_USABLE)
            continue;

        if (entry->length < bitmap_size_bytes)
            continue;

        uint64_t aligned_base;

        if (!align_up_u64(entry->base, PAGE_SIZE, &aligned_base))
            continue;

        uint64_t entry_end;
        uint64_t bitmap_end;

        if (add_overflow_u64(entry->base, entry->length, &entry_end))
            continue;

        if (add_overflow_u64(aligned_base, bitmap_size_bytes, &bitmap_end))
            continue;

        if (bitmap_end > entry_end)
            continue;

        *physical_address = aligned_base;
        return true;
    }

    return false;
}

static void bitmap_set_all_used(void)
{
    for (uint64_t i = 0; i < bitmap_size_bytes / sizeof(uint64_t); i++) {
        bitmap[i] = UINT64_MAX;
    }
}

static void bitmap_set_page_free(uint64_t page)
{
    if (page >= max_pages)
        return;

    uint64_t index = page / 64;
    uint64_t bit = page % 64;

    bitmap[index] &= ~(1ULL << bit);
}

static bool count_usable_regions(uint64_t *count)
{
    if (count == NULL)
        return false;

    struct limine_memmap_response *map = get_memmap_response();

    if (map == NULL || map->entries == NULL ||
        map->entry_count == 0)
        return false;

    uint64_t regions = 0;

    for (uint64_t i = 0; i < map->entry_count; i++)
    {
        struct limine_memmap_entry *entry = map->entries[i];

        if (entry == NULL)
            return false;

        if (entry->type != LIMINE_MEMMAP_USABLE)
            continue;

        if (entry->length == 0)
            continue;

        uint64_t end;

        if (add_overflow_u64(entry->base, entry->length, &end))
            return false;

        uint64_t start_aligned;

        if (!align_up_u64(entry->base, PAGE_SIZE,
                          &start_aligned))
            return false;

        uint64_t end_aligned = end & ~(PAGE_SIZE - 1);

        if (end_aligned <= start_aligned)
            continue;

        regions++;
    }

    if (regions == 0)
        return false;

    *count = regions;
    return true;
}

static bool calculate_regions_size(uint64_t region_count,
                                   uint64_t *size)
{
    if (size == NULL || region_count == 0)
        return false;

    if (region_count > UINT64_MAX / sizeof(struct pmm_region))
        return false;

    uint64_t raw_size =
        region_count * sizeof(struct pmm_region);

    return align_up_u64(raw_size, PAGE_SIZE, size);
}


static bool calculate_region_pages(
    uint64_t base,
    uint64_t length,
    uint64_t *page_count)
{
    if (page_count == NULL || length == 0)
        return false;

    uint64_t end;

    if (add_overflow_u64(base, length, &end))
        return false;

    uint64_t aligned_start;

    if (!align_up_u64(base, PAGE_SIZE, &aligned_start))
        return false;

    uint64_t aligned_end = end & ~(PAGE_SIZE - 1);

    if (aligned_end <= aligned_start)
        return false;

    *page_count =
        (aligned_end - aligned_start) / PAGE_SIZE;

    return *page_count != 0;
}

static bool calculate_region_bitmap_size(
    uint64_t page_count,
    uint64_t *size)
{
    if (size == NULL || page_count == 0)
        return false;

    uint64_t bytes = page_count / BITS_PER_BYTE;

    if (page_count % BITS_PER_BYTE != 0)
        bytes++;

    return align_up_u64(bytes, PAGE_SIZE, size);
}


static bool calculate_total_metadata_size(
    uint64_t region_count,
    uint64_t *total_size)
{
    if (total_size == NULL || region_count == 0)
        return false;

    uint64_t regions_size;

    if (!calculate_regions_size(region_count, &regions_size))
        return false;

    uint64_t total = regions_size;

    struct limine_memmap_response *map = get_memmap_response();

    if (map == NULL || map->entries == NULL)
        return false;

    uint64_t found_regions = 0;

    for (uint64_t i = 0; i < map->entry_count; i++)
    {
        struct limine_memmap_entry *entry = map->entries[i];

        if (entry == NULL)
            return false;

        if (entry->type != LIMINE_MEMMAP_USABLE)
            continue;

        uint64_t pages;

        if (!calculate_region_pages(
                entry->base,
                entry->length,
                &pages))
            continue;

        uint64_t bitmap_size;

        if (!calculate_region_bitmap_size(pages, &bitmap_size))
            return false;

        if (bitmap_size > UINT64_MAX - total)
            return false;

        total += bitmap_size;
        found_regions++;
    }

    if (found_regions != region_count)
        return false;

    return align_up_u64(total, PAGE_SIZE, total_size);
}







static bool find_region_bitmap_storage(
    uint64_t bitmap_size,
    uint64_t region_index,
    uint64_t *physical_address)
{
    if (bitmap_size == 0 ||
        physical_address == NULL ||
        regions == NULL ||
        region_index >= count_region)
        return false;

    struct limine_memmap_response *map =
        get_memmap_response();

    if (map == NULL || map->entries == NULL)
        return false;

    for (uint64_t i = 0; i < map->entry_count; i++) {
        struct limine_memmap_entry *entry =
            map->entries[i];

        if (entry == NULL)
            return false;

        if (entry->type != LIMINE_MEMMAP_USABLE)
            continue;

        uint64_t entry_end;

        if (add_overflow_u64(
                entry->base,
                entry->length,
                &entry_end))
            continue;

        uint64_t candidate;

        if (!align_up_u64(
                entry->base,
                PAGE_SIZE,
                &candidate))
            continue;

        while (candidate <= entry_end &&
               bitmap_size <= entry_end - candidate) {

            uint64_t candidate_end;

            if (add_overflow_u64(
                    candidate,
                    bitmap_size,
                    &candidate_end))
                break;

            bool collision = false;
            uint64_t next_candidate = candidate;

            
            if (memory_ranges_overlap(
                    candidate,
                    bitmap_size,
                    regions_physical,
                    regions_size_bytes)) {

                if (!add_overflow_u64(
                        regions_physical,
                        regions_size_bytes,
                        &next_candidate)) {
                    collision = true;
                } else {
                    return false;
                }
            }

            for (uint64_t j = 0; j < region_index; j++) {
                uint64_t bitmap_end;

                if (regions[j].physicial_bitmap == 0)
                    return false;

                if (add_overflow_u64(
                        regions[j].physicial_bitmap,
                        regions[j].bitmap_size_bytes,
                        &bitmap_end))
                    return false;

                if (memory_ranges_overlap(
                        candidate,
                        bitmap_size,
                        regions[j].physicial_bitmap,
                        regions[j].bitmap_size_bytes)) {

                    collision = true;

                    if (bitmap_end > next_candidate)
                        next_candidate = bitmap_end;
                }
            }

            if (!collision) {
                *physical_address = candidate;
                return true;
            }

            if (next_candidate <= candidate)
                return false;

            if (!align_up_u64(
                    next_candidate,
                    PAGE_SIZE,
                    &candidate))
                break;
        }
    }

    return false;
}


static bool pmm_plan_region_bitmaps(void)
{
    if (regions == NULL || count_region == 0)
        return false;

    for (uint64_t i = 0; i < count_region; i++) {
        uint64_t physical_address;

        if (!find_region_bitmap_storage(
                regions[i].bitmap_size_bytes,
                i,
                &physical_address)) {

            for (uint64_t j = 0; j < count_region; j++)
                regions[j].physicial_bitmap = 0;

            return false;
        }

        regions[i].physicial_bitmap = physical_address;
    }

    return true;
}


static bool pmm_map_region_bitmaps(void)
{
    if (regions == NULL || count_region == 0)
        return false;

    for (uint64_t i = 0; i < count_region; i++) {
        struct pmm_region *region = &regions[i];

        if (region->physicial_bitmap == 0 ||
            region->bitmap_size_bytes == 0 ||
            region->physicial_bitmap % PAGE_SIZE != 0) {

            goto fail;
        }

        uint64_t virtual_address;

        if (!hhdm_to_virt(
                region->physicial_bitmap,
                &virtual_address)) {

            goto fail;
        }

        region->bitmap =
            (uint64_t *)(uintptr_t)virtual_address;
    }

    return true;

fail:
    for (uint64_t i = 0; i < count_region; i++)
        regions[i].bitmap = NULL;

    return false;
}

static bool pmm_initialize_region_bitmaps(void)
{
    if (regions == NULL || count_region == 0)
        return false;

    for (uint64_t i = 0; i < count_region; i++) {
        struct pmm_region *region = &regions[i];

        if (region->bitmap == NULL ||
            region->bitmap_size_bytes == 0 ||
            region->bitmap_size_bytes % sizeof(uint64_t) != 0) {

            return false;
        }

        uint64_t word_count =
            region->bitmap_size_bytes / sizeof(uint64_t);

        for (uint64_t j = 0; j < word_count; j++)
            region->bitmap[j] = UINT64_MAX;

        region->free_pages = 0;
    }

    return true;
}

static bool pmm_set_region_page_free(
    struct pmm_region *region,
    uint64_t page_index)
{
    if (region == NULL || region->bitmap == NULL)
        return false;

    if (page_index >= region->page_count)
        return false;

    uint64_t word_index = page_index / 64;
    uint64_t bit_index = page_index % 64;

    uint64_t mask = 1ULL << bit_index;

    if ((region->bitmap[word_index] & mask) == 0)
        return false;

    region->bitmap[word_index] &= ~mask;
    region->free_pages++;

    return true;
}

static bool pmm_count_regions(void)
{
    uint64_t count;

    if (!count_usable_regions(&count))
        return false;

    count_region = count;
    return true;
}

//static bool pmm_calculate_regions_storage_size(uint64_t *size)
//{
//    if (count_region == 0)
//        return false;

//    return calculate_regions_size(count_region, size);
//}


static bool pmm_calculate_regions_storage_size(void)
{
    if (count_region == 0)
        return false;

    return calculate_regions_size(
        count_region,
        &regions_size_bytes
    );
}


static bool find_regions_storage(uint64_t *physical_address)
{
    if (physical_address == NULL ||
        regions_size_bytes == 0)
        return false;

    struct limine_memmap_response *map =
        get_memmap_response();

    if (map == NULL || map->entries == NULL)
        return false;

    for (uint64_t i = 0; i < map->entry_count; i++) {
        struct limine_memmap_entry *entry =
            map->entries[i];

        if (entry == NULL)
            return false;

        if (entry->type != LIMINE_MEMMAP_USABLE)
            continue;

        uint64_t aligned_start;
        if (!align_up_u64(
                entry->base,
                PAGE_SIZE,
                &aligned_start))
            continue;

        uint64_t entry_end;
        uint64_t storage_end;

        if (add_overflow_u64(
                entry->base,
                entry->length,
                &entry_end))
            continue;

        if (add_overflow_u64(
                aligned_start,
                regions_size_bytes,
                &storage_end))
            continue;

        if (storage_end > entry_end)
            continue;

        *physical_address = aligned_start;
        return true;
    }

    return false;
}

static bool memory_ranges_overlap(
    uint64_t start_a,
    uint64_t size_a,
    uint64_t start_b,
    uint64_t size_b)
{
    if (size_a == 0 || size_b == 0)
        return false;

    uint64_t end_a;
    uint64_t end_b;

    if (add_overflow_u64(start_a, size_a, &end_a) ||
        add_overflow_u64(start_b, size_b, &end_b))
        return true;

    return start_a < end_b && start_b < end_a;
}



static bool pmm_map_regions_storage(void)
{
    uint64_t virtual_address;

    regions = NULL;

    if (regions_physical == 0)
        return false;

    if (!hhdm_to_virt(
            regions_physical,
            &virtual_address))
        return false;

    regions = (struct pmm_region *)(uintptr_t)virtual_address;

    return true;
}


static bool pmm_prepare_regions(void)
{
    if (!pmm_count_regions())
        return false;

    if (!pmm_calculate_regions_storage_size())
        return false;

    if (!find_regions_storage(&regions_physical))
        return false;

   // if (!regions_storage_is_usable())
   //     return false;

    return true;
}




static bool regions_storage_is_usable(void)
{
    if (regions_physical == 0 ||
        regions_size_bytes == 0)
        return false;

    struct limine_memmap_response *map =
        get_memmap_response();

    if (map == NULL || map->entries == NULL)
        return false;

    uint64_t storage_end;

    if (add_overflow_u64(
            regions_physical,
            regions_size_bytes,
            &storage_end))
        return false;

    for (uint64_t i = 0; i < map->entry_count; i++) {
        struct limine_memmap_entry *entry =
            map->entries[i];

        if (entry == NULL)
            return false;

        if (entry->type != LIMINE_MEMMAP_USABLE)
            continue;

        uint64_t entry_end;

        if (add_overflow_u64(
                entry->base,
                entry->length,
                &entry_end))
            continue;

        if (regions_physical >= entry->base &&
            storage_end <= entry_end)
            return true;
    }

    return false;
}