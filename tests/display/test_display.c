#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "st7735.h"
#include "tft_art.h"
#include "hardware/spi.h"
#include "pico/stdlib.h"

uint64_t now_ms;
static bool backlight, command_mode;
static enum { ASLEEP, AWAKE, INVERSION_OFF, DISPLAY_ON } panel;
static uint8_t command, row;
enum { WIDTH = 128, HEIGHT = 160, NETWORK_COUNT = 4 };
typedef uint8_t frame_t[HEIGHT][WIDTH * 2];
static frame_t frame, reference[2][NETWORK_COUNT];
static bool written[HEIGHT];
static unsigned bytes, rows;

void gpio_put(unsigned pin, bool value)
{
  if (pin == 16) command_mode = !value;
  if (pin == 21) backlight = value;
  if (pin == 20 && value) assert(now_ms >= 20);
}

int spi_write_blocking(int port, const uint8_t *data, size_t len)
{
  assert(port == spi0);
  bytes += len;
  if (command_mode) {
    assert(len == 1);
    command = data[0];
    if (command == 0x01) assert(now_ms >= 140);
    assert(command != 0x21);  // INVON reverses colors on this panel.
    if (command == 0x11) {
      assert(now_ms >= 290);
      panel = AWAKE;
    }
    if (command == 0x20) {
      assert(panel == AWAKE);
      panel = INVERSION_OFF;
    }
    if (command == 0x3a) assert(now_ms >= 410);
    if (command == 0x29) {
      assert(now_ms >= 420 && panel == INVERSION_OFF);
      panel = DISPLAY_ON;
    }
  } else if (command == 0x2a) {
    assert(len == 4 && data[0] == 0 && data[1] == 0 && data[2] == 0 && data[3] == WIDTH - 1);
  } else if (command == 0x2b) {
    assert(len == 4 && data[0] == 0 && data[2] == 0 && data[1] == data[3] && data[1] < HEIGHT);
    row = data[1];
  } else if (command == 0x2c) {
    assert(now_ms >= 520 && len == sizeof(frame[row]) && !written[row]);
    written[row] = true;
    memcpy(frame[row], data, len);
    rows++;
  }
  return (int)len;
}

static unsigned render(unsigned os, network_status_t status)
{
  rows = 0;
  memset(written, 0, sizeof(written));
  for (unsigned i = 0; i < HEIGHT + 2; i++) {
    unsigned previous = rows;
    bytes = 0;
    tft_show_boot_selection('0' + os, status);
    assert(rows <= previous + 1 && bytes <= 267);
    if (rows == previous) assert(bytes == 0);
  }
  return rows;
}

static void save_frame(const char *directory, unsigned os, network_status_t status)
{
  static const char *const names[] = {
    [NETWORK_INIT] = "init", [NETWORK_WIFI] = "wifi",
    [NETWORK_MQTT] = "mqtt", [NETWORK_OFF] = "off",
  };
  char path[1024];
  int length = snprintf(path, sizeof(path), "%s/%s-%s.rgb565", directory,
                        os ? "windows" : "ubuntu", names[status]);
  assert(length > 0 && (size_t)length < sizeof(path));
  FILE *file = fopen(path, "wb");
  assert(file);
  size_t size = fwrite(frame, 1, sizeof(frame), file);
  int result = fclose(file);
  assert(size == sizeof(frame) && result == 0);
}

// Compare partial updates against independent full renders, regardless of layout.
static void cold_start(unsigned os, network_status_t status)
{
  now_ms = 0;
  rows = 0;
  panel = ASLEEP;
  tft_init();
  for (; now_ms < 520; now_ms++) {
    if (now_ms == 70) tft_set_backlight(false);
    if (now_ms == 90) tft_set_backlight(true);
    tft_show_boot_selection('0' + os, status);
    assert(!backlight && !rows);
  }

  assert(panel == DISPLAY_ON);
  assert(render(os, status) == HEIGHT);
  assert(backlight);
  assert(render(os, status) == 0);
  memcpy(reference[os][status], frame, sizeof(frame));
}

static void update(unsigned os, network_status_t status, unsigned max_rows)
{
  assert(memcmp(frame, reference[os][status], sizeof(frame)) != 0);
  unsigned count = render(os, status);
  assert(count > 0 && count <= max_rows);
  assert(memcmp(frame, reference[os][status], sizeof(frame)) == 0);
  assert(render(os, status) == 0);
}

int main(int argc, char **argv)
{
  assert(argc <= 2);
  for (unsigned os = 0; os < 2; os++) {
    for (unsigned net = 0; net < NETWORK_COUNT; net++) {
      cold_start(os, net);
      if (argc == 2) save_frame(argv[1], os, net);
      for (unsigned prev = 0; prev < net; prev++) {
        assert(memcmp(frame, reference[os][prev], sizeof(frame)) != 0);
      }
      if (os) assert(memcmp(frame, reference[0][net], sizeof(frame)) != 0);
    }
  }

  // Each pass starts with the other OS offline, then cycles all network states.
  for (unsigned os = 0; os < 2; os++) {
    update(os, NETWORK_OFF, TFT_BODY_ROWS);
    for (unsigned net = 0; net < NETWORK_COUNT; net++) {
      update(os, net, TFT_HEADER_ROWS);
    }
  }

  tft_set_backlight(false);
  assert(render(0, NETWORK_INIT) == 0);
  assert(!backlight);
  tft_set_backlight(true);
  update(0, NETWORK_INIT, HEIGHT);
  assert(backlight);

  // Suspend in the middle of the status bar and change both inputs while off.
  for (int i = 0; i < 10; i++) tft_show_boot_selection('0', NETWORK_WIFI);
  assert(rows == 10);
  tft_set_backlight(false);
  assert(render(1, NETWORK_MQTT) == 0);
  tft_set_backlight(true);
  for (int i = 10; i < TFT_HEADER_ROWS; i++) tft_show_boot_selection('1', NETWORK_MQTT);
  assert(memcmp(frame, reference[0][NETWORK_WIFI], sizeof(frame)) == 0);
  update(1, NETWORK_MQTT, HEIGHT);

  // Unrecognised network status falls back to offline. An invalid selection
  // must not display either valid operating system or index beyond the artwork.
  update(1, NETWORK_OFF, TFT_HEADER_ROWS);
  assert(render(1, (network_status_t)255) == 0);
  assert(render(2, NETWORK_OFF) > 0);
  for (unsigned os = 0; os < 2; os++) {
    assert(memcmp(frame, reference[os][NETWORK_OFF], sizeof(frame)) != 0);
  }
  update(0, NETWORK_OFF, TFT_BODY_ROWS);
  return 0;
}
