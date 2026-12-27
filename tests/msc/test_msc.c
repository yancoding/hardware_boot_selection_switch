#include <assert.h>

#include "../../msc_disk.c"

static uint8_t selection = '0';
static uint8_t sense_key;
static uint8_t sense_code;

uint8_t read_switch_value(void)
{
  return selection;
}

bool tud_msc_set_sense(uint8_t lun, uint8_t key, uint8_t code, uint8_t qualifier)
{
  (void) lun;
  assert(qualifier == 0);
  sense_key = key;
  sense_code = code;
  return true;
}

int main(void)
{
  uint32_t count;
  uint16_t size;
  tud_msc_capacity_cb(0, &count, &size);
  assert(count == 16 && size == 512);

  uint8_t disk[16 * 512];
  memset(disk, 0xCC, sizeof(disk));
  assert(tud_msc_read10_cb(0, 0, 0, disk, sizeof(disk)) == sizeof(disk));
  assert(memcmp(disk + 39, "\x34\x12\0\0", 4) == 0);
  assert(disk[510] == 0x55 && disk[511] == 0xAA);
  assert(memcmp(disk + 512, "\xF8\xFF\xFF\xFF\x0F", 5) == 0);
  const uint8_t *entry = disk + 2 * 512 + 32;
  assert(memcmp(entry, "switch  cfg", 11) == 0);
  assert(entry[26] == 2 && entry[27] == 0);
  const char config[] = "set os_hw_switch=0\n";
  assert(entry[28] == sizeof(config) - 1);
  assert(memcmp(disk + 3 * 512, config, sizeof(config) - 1) == 0);
  for (size_t i = 3 * 512 + sizeof(config) - 1; i < sizeof(disk); i++) {
    assert(disk[i] == 0);
  }

  selection = '1';
  disk[3 * 512 + 17] = '1';
  // Compare short, unaligned and cross-sector reads with guard bytes on both sides.
  uint8_t buf[514];
  for (size_t i = 0; i < sizeof(disk); i++) {
    size_t len = sizeof(disk) - i;
    if (len > 512) len = i % 512 + 1;
    memset(buf, 0xCC, sizeof(buf));
    assert(tud_msc_read10_cb(0, i / 512, i % 512, buf + 1, len) == (int32_t) len);
    assert(memcmp(buf + 1, disk + i, len) == 0);
    assert(buf[0] == 0xCC && buf[len + 1] == 0xCC);
  }

  assert(tud_msc_read10_cb(0, 16, 0, buf, 1) < 0);
  assert(tud_msc_read10_cb(0, 15, 511, buf, 2) < 0);
  assert(tud_msc_read10_cb(0, UINT32_MAX, 0, buf, 1) < 0);
  assert(tud_msc_read10_cb(0, 3, 512, buf, 1) < 0);
  assert(tud_msc_read10_cb(0, 0, 1, buf, UINT32_MAX) < 0);
  assert(sense_key == SCSI_SENSE_ILLEGAL_REQUEST && sense_code == 0x21);
  assert(tud_msc_read10_cb(1, 0, 0, buf, 1) < 0);
  assert(!tud_msc_is_writable_cb(0));
  assert(tud_msc_write10_cb(0, 0, 0, buf, 512) < 0);
  assert(sense_key == SCSI_SENSE_DATA_PROTECT && sense_code == 0x27);
  const uint8_t unknown_cmd[16] = {0xFF};
  assert(tud_msc_scsi_cb(0, unknown_cmd, buf, sizeof(buf)) < 0);
  assert(sense_key == SCSI_SENSE_ILLEGAL_REQUEST && sense_code == 0x20);

  assert(tud_msc_start_stop_cb(0, 0, false, true));
  assert(!tud_msc_test_unit_ready_cb(0));
  tud_msc_capacity_cb(0, &count, &size);
  assert(count == 0);
  assert(tud_msc_read10_cb(0, 0, 0, buf, 1) < 0);
  assert(sense_key == SCSI_SENSE_NOT_READY && sense_code == 0x3A);
  assert(tud_msc_start_stop_cb(0, 0, true, true));
  assert(tud_msc_test_unit_ready_cb(0));
  assert(tud_msc_read10_cb(0, 3, 17, buf, 1) == 1 && buf[0] == '1');
  return 0;
}
