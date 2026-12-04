#ifndef PMM_H
#define PMM_H

#include <stdint.h>
#include <stdbool.h>
#include <limine.h>

bool pmm_init(void);
uint64_t pmm_alloc_page(void);
void pmm_free_page(uint64_t physical_address);

#endif