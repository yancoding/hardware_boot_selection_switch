#ifndef BOOT_SWITCH_H_
#define BOOT_SWITCH_H_

#include <stdint.h>

typedef enum {
  NETWORK_INIT,
  NETWORK_WIFI,
  NETWORK_MQTT,
  NETWORK_OFF,
} network_status_t;

// The disk, display and MQTT all use the same persisted ASCII digit.
uint8_t read_switch_value(void);
void set_boot_selection(uint8_t value);
void cdc_log(const char *message);

#endif
