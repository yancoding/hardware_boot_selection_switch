#pragma once

#include <stddef.h>
#include <stdint.h>

#define FLASH_PAGE_SIZE 256u
#define FLASH_SECTOR_SIZE 4096u
#define PICO_FLASH_SIZE_BYTES (2u * 1024 * 1024)
#define XIP_BASE ((uintptr_t)mock_sector - BOOT_SELECTION_STORAGE_OFFSET)

extern uint8_t mock_sector[FLASH_SECTOR_SIZE];
void flash_range_erase(uint32_t offset, size_t count);
void flash_range_program(uint32_t offset, const uint8_t *data, size_t count);
