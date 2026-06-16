#ifndef ST7735_H_
#define ST7735_H_

#include <stdbool.h>
#include <stdint.h>

typedef enum {
  TFT_NETWORK_INIT,
  TFT_NETWORK_WIFI,
  TFT_NETWORK_MQTT,
  TFT_NETWORK_OFF,
} tft_network_status_t;

void tft_init(void);
void tft_set_backlight(bool enabled);
void tft_show_boot_selection(uint8_t switch_value, tft_network_status_t network_status);

#endif
