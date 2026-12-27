#ifndef BOOT_STORAGE_H_
#define BOOT_STORAGE_H_

#include <stdbool.h>
#include <stdint.h>

// Values are the ASCII digits used by switch.cfg. Empty storage defaults to '0'.
uint8_t boot_storage_load(void);
bool boot_storage_save(uint8_t value);

#endif
