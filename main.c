/* 
 * The MIT License (MIT)
 *
 * Copyright (c) 2019 Ha Thach (tinyusb.org)
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 *
 */

#include <string.h>

#include "bsp/board.h"
#include "tusb.h"
#include "pico/stdlib.h"

#include "boot_storage.h"
#include "boot_switch.h"
#include "esp8285.h"
#include "st7735.h"

#define SWITCH_PIN 28
#define BUTTON_DEBOUNCE_MS 30

enum {
  BLINK_NOT_MOUNTED = 250,
  BLINK_MOUNTED = 1000,
  BLINK_SUSPENDED = 2500,
};

static uint32_t blink_interval_ms = BLINK_NOT_MOUNTED;
static uint8_t current_switch_value;
static bool report_status;

uint8_t read_switch_value(void)
{
  return current_switch_value;
}

void set_boot_selection(uint8_t value)
{
  if (value != current_switch_value) {
    if (boot_storage_save(value)) {
      current_switch_value = value;
    } else {
      cdc_log("[boot] flash write failed\r\n");
    }
  }
  // Also acknowledge a repeated MQTT command with the actual selection.
  esp8285_request_state();
}

static void button_task(uint32_t now)
{
  static bool initialized;
  static bool debounced_pressed;
  static bool last_raw_pressed;
  static uint32_t last_change_ms;
  bool pressed = gpio_get(SWITCH_PIN);

  // A button held during power-up must be released before the first toggle.
  if (!initialized) {
    initialized = true;
    debounced_pressed = pressed;
    last_raw_pressed = pressed;
    return;
  }
  if (pressed != last_raw_pressed) {
    last_raw_pressed = pressed;
    last_change_ms = now;
    return;
  }
  if (pressed == debounced_pressed || now - last_change_ms < BUTTON_DEBOUNCE_MS) {
    return;
  }

  debounced_pressed = pressed;
  if (pressed) {
    set_boot_selection(current_switch_value == '0' ? '1' : '0');
  }
}

void tud_mount_cb(void)
{
  blink_interval_ms = BLINK_MOUNTED;
  // A newly enumerated host must see the disk even after a previous eject.
  (void) tud_msc_start_stop_cb(0, 0, true, true);
  tft_set_backlight(true);
}

void tud_umount_cb(void)
{
  blink_interval_ms = BLINK_NOT_MOUNTED;
}

void tud_suspend_cb(bool remote_wakeup_en)
{
  (void) remote_wakeup_en;
  blink_interval_ms = BLINK_SUSPENDED;
  tft_set_backlight(false);
}

void tud_resume_cb(void)
{
  blink_interval_ms = tud_mounted() ? BLINK_MOUNTED : BLINK_NOT_MOUNTED;
  tft_set_backlight(true);
}

void cdc_log(const char *message)
{
  if (tud_cdc_connected()) {
    size_t len = strlen(message);
    if (len <= tud_cdc_write_available()) {
      tud_cdc_write(message, len);
      tud_cdc_write_flush();
    }
  }
}

void tud_cdc_line_state_cb(uint8_t itf, bool dtr, bool rts)
{
  (void) itf;
  (void) rts;
  report_status = dtr;
}

static void cdc_task(network_status_t network)
{
  if (report_status) {
    static const char *const labels[] = {
      [NETWORK_INIT] = "[net] init\r\n",
      [NETWORK_WIFI] = "[net] wifi\r\n",
      [NETWORK_MQTT] = "[net] mqtt\r\n",
      [NETWORK_OFF] = "[net] off\r\n",
    };
    cdc_log(current_switch_value == '0' ? "[boot] ubuntu\r\n" : "[boot] windows\r\n");
    cdc_log(labels[network]);
    report_status = false;
  }
  if (!tud_cdc_available()) {
    return;
  }
  // Leave unread bytes in the RX FIFO until there is room to echo them.
  char buf[64];
  uint32_t space = tud_cdc_write_available();
  if (space) {
    uint32_t count = tud_cdc_read(buf, space < sizeof(buf) ? space : sizeof(buf));
    tud_cdc_write(buf, count);
    tud_cdc_write_flush();
  }
}

static void led_blinking_task(uint32_t now)
{
  static uint32_t last_blink_ms;
  static bool led_state;

  if (now - last_blink_ms >= blink_interval_ms) {
    last_blink_ms = now;
    led_state = !led_state;
    board_led_write(led_state);
  }
}

int main(void)
{
  board_init();
  gpio_init(SWITCH_PIN);
  gpio_set_dir(SWITCH_PIN, GPIO_IN);
  gpio_pull_down(SWITCH_PIN);

  current_switch_value = boot_storage_load();
  tft_init();
  tusb_init();
  esp8285_init();

  while (true) {
    tud_task();
    uint32_t now = board_millis();
    led_blinking_task(now);
    button_task(now);
    network_status_t network = esp8285_task(now);
    cdc_task(network);
    tft_show_boot_selection(current_switch_value, network);
  }
}
