#include "boot_storage.h"

#include <stddef.h>
#include <string.h>

#include "hardware/flash.h"
#include "hardware/sync.h"

#define BOOT_SELECTION_MAGIC 0x4C455342u
#define BOOT_SELECTION_VERSION 1u

// Keep the original v1 record at the start of each programmed page.
typedef struct {
  uint32_t magic;
  uint32_t version;
  uint8_t switch_value;
  uint8_t inverted_switch_value;
  uint8_t reserved[6];
} boot_selection_config_t;

_Static_assert(sizeof(boot_selection_config_t) == 16, "unexpected v1 record layout");
_Static_assert(BOOT_SELECTION_STORAGE_OFFSET % FLASH_SECTOR_SIZE == 0,
               "boot selection storage must be sector-aligned");
#ifdef PICO_FLASH_SIZE_BYTES
_Static_assert(BOOT_SELECTION_STORAGE_OFFSET + FLASH_SECTOR_SIZE <= PICO_FLASH_SIZE_BYTES,
               "boot selection storage exceeds board flash");
#endif

static const uint8_t *const sector = (const uint8_t *)(XIP_BASE + BOOT_SELECTION_STORAGE_OFFSET);

static boot_selection_config_t make_record(uint8_t value)
{
  return (boot_selection_config_t) {
    .magic = BOOT_SELECTION_MAGIC,
    .version = BOOT_SELECTION_VERSION,
    .switch_value = value,
    .inverted_switch_value = (uint8_t)~value,
  };
}

static bool is_erased(const uint8_t *data, size_t length)
{
  for (size_t i = 0; i < length; i++) {
    if (data[i] != 0xff) {
      return false;
    }
  }
  return true;
}

// A torn write occupies its page but must not supersede an older valid record.
static uint8_t scan_sector(uint32_t *next_offset)
{
  uint8_t latest = 0;
  *next_offset = 0;
  for (uint32_t offset = 0; offset < FLASH_SECTOR_SIZE; offset += FLASH_PAGE_SIZE) {
    if (is_erased(sector + offset, FLASH_PAGE_SIZE)) {
      continue;
    }
    *next_offset = offset + FLASH_PAGE_SIZE;

    uint8_t value = sector[offset + offsetof(boot_selection_config_t, switch_value)];
    if (value == '0' || value == '1') {
      const boot_selection_config_t expected = make_record(value);
      if (memcmp(sector + offset, &expected, sizeof(expected)) == 0) {
        latest = value;
      }
    }
  }
  return latest;
}

uint8_t boot_storage_load(void)
{
  uint32_t next_offset;
  uint8_t value = scan_sector(&next_offset);
  return value ? value : '0';
}

bool boot_storage_save(uint8_t value)
{
  if (value != '0' && value != '1') {
    return false;
  }

  uint32_t offset;
  if (scan_sector(&offset) == value) {
    return true;
  }

  uint8_t page[FLASH_PAGE_SIZE];
  const boot_selection_config_t config = make_record(value);
  memset(page, 0xff, sizeof(page));
  memcpy(page, &config, sizeof(config));

  // This firmware is single-core. Mask interrupts only while XIP is unavailable.
  if (offset == FLASH_SECTOR_SIZE) {
    uint32_t interrupts = save_and_disable_interrupts();
    flash_range_erase(BOOT_SELECTION_STORAGE_OFFSET, FLASH_SECTOR_SIZE);
    restore_interrupts(interrupts);
    if (!is_erased(sector, FLASH_SECTOR_SIZE)) {
      return false;
    }
    offset = 0;
  }

  uint32_t interrupts = save_and_disable_interrupts();
  flash_range_program(BOOT_SELECTION_STORAGE_OFFSET + offset, page, sizeof(page));
  restore_interrupts(interrupts);
  return memcmp(sector + offset, &config, sizeof(config)) == 0;
}
