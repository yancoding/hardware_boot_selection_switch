#ifndef ST7735_H_
#define ST7735_H_

#include <stdbool.h>
#include <stdint.h>

#include "boot_switch.h"

void tft_init(void);
void tft_set_backlight(bool enabled);

// Call each main-loop iteration to advance initialization or write one row.
void tft_show_boot_selection(uint8_t switch_value, network_status_t network_status);

#endif
