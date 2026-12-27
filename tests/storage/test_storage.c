#include <assert.h>
#include <string.h>

#include "boot_storage.h"
#include "hardware/flash.h"
#include "hardware/sync.h"

uint8_t mock_sector[FLASH_SECTOR_SIZE];
static unsigned erases, programs;
static bool masked, fail_erase, fail_program;

uint32_t save_and_disable_interrupts(void)
{
  assert(!masked);
  masked = true;
  return 42;
}

void restore_interrupts(uint32_t state)
{
  assert(masked && state == 42);
  masked = false;
}

void flash_range_erase(uint32_t offset, size_t count)
{
  assert(masked && offset == BOOT_SELECTION_STORAGE_OFFSET && count == FLASH_SECTOR_SIZE);
  erases++;
  if (!fail_erase) {
    memset(mock_sector, 0xff, count);
  }
}

void flash_range_program(uint32_t offset, const uint8_t *data, size_t count)
{
  offset -= BOOT_SELECTION_STORAGE_OFFSET;
  assert(masked && count == FLASH_PAGE_SIZE && offset % FLASH_PAGE_SIZE == 0);
  assert(offset <= FLASH_SECTOR_SIZE - FLASH_PAGE_SIZE);
  for (size_t i = 0; i < count; i++) {
    assert(mock_sector[offset + i] == 0xff);
  }
  programs++;
  memcpy(mock_sector + offset, data, fail_program ? 9 : count);
}

int main(void)
{
  memset(mock_sector, 0xff, sizeof(mock_sector));
  assert(boot_storage_load() == '0');
  assert(!boot_storage_save('2'));

  // Original firmware's single little-endian v1 record for Windows.
  const uint8_t legacy[16] = {0x42, 0x53, 0x45, 0x4c, 1, 0, 0, 0, '1', 0xce};
  memcpy(mock_sector, legacy, sizeof(legacy));
  assert(boot_storage_load() == '1');
  assert(boot_storage_save('1'));
  assert(programs == 0 && erases == 0);

  fail_program = true;
  assert(!boot_storage_save('0'));
  assert(!masked && boot_storage_load() == '1');
  fail_program = false;
  assert(boot_storage_save('0'));
  assert(boot_storage_load() == '0');
  assert(mock_sector[2 * FLASH_PAGE_SIZE + 8] == '0');

  // Any incomplete prefix of the next v1 record must be ignored.
  for (size_t i = 0; i < sizeof(legacy); i++) {
    mock_sector[3 * FLASH_PAGE_SIZE + i] = legacy[i];
    assert(boot_storage_load() == (i + 1 == sizeof(legacy) ? '1' : '0'));
  }
  memset(mock_sector + 3 * FLASH_PAGE_SIZE, 0xff, sizeof(legacy));

  for (unsigned i = 3; i < FLASH_SECTOR_SIZE / FLASH_PAGE_SIZE; i++) {
    uint8_t value = (i % 2) ? '1' : '0';
    assert(boot_storage_save(value));
    assert(boot_storage_load() == value);
  }
  assert(boot_storage_save('1'));
  assert(programs == 15 && erases == 0);

  fail_erase = true;
  assert(!boot_storage_save('0'));
  assert(!masked && programs == 15 && boot_storage_load() == '1');
  fail_erase = false;
  assert(boot_storage_save('0'));
  assert(!masked && programs == 16 && erases == 2 && boot_storage_load() == '0');
  return 0;
}
