#include "st7735.h"

#include <stddef.h>

#include "hardware/spi.h"
#include "tft_art.h"
#include "pico/stdlib.h"

#define TFT_SPI_PORT spi0

#define TFT_PIN_SCK 18
#define TFT_PIN_MOSI 19
#define TFT_PIN_RST 20
#define TFT_PIN_DC 16
#define TFT_PIN_CS 17
#define TFT_PIN_BLK 21

#define ST7735_SWRESET 0x01
#define ST7735_SLPOUT 0x11
#define ST7735_CASET 0x2A
#define ST7735_RASET 0x2B
#define ST7735_RAMWR 0x2C
#define ST7735_MADCTL 0x36
#define ST7735_COLMOD 0x3A
#define ST7735_INVOFF 0x20
#define ST7735_NORON 0x13
#define ST7735_DISPON 0x29

static void tft_select(void)
{
  gpio_put(TFT_PIN_CS, 0);
}

static void tft_deselect(void)
{
  gpio_put(TFT_PIN_CS, 1);
}

static void tft_write_bytes(const uint8_t *data, size_t len)
{
  spi_write_blocking(TFT_SPI_PORT, data, len);
}

static void tft_write_command(uint8_t command)
{
  gpio_put(TFT_PIN_DC, 0);
  tft_select();
  tft_write_bytes(&command, 1);
  tft_deselect();
}

static void tft_write_data(const uint8_t *data, size_t len)
{
  gpio_put(TFT_PIN_DC, 1);
  tft_select();
  tft_write_bytes(data, len);
  tft_deselect();
}

static void tft_write_data_byte(uint8_t data)
{
  tft_write_data(&data, 1);
}

// Send one row per main-loop iteration, directly from the flash artwork.
static void tft_draw_row(uint8_t y, const tft_row_t pixels)
{
  const uint8_t columns[] = {0, 0, 0, TFT_WIDTH - 1};
  const uint8_t rows[] = {0, y, 0, y};
  tft_write_command(ST7735_CASET);
  tft_write_data(columns, sizeof(columns));
  tft_write_command(ST7735_RASET);
  tft_write_data(rows, sizeof(rows));
  tft_write_command(ST7735_RAMWR);
  tft_write_data(pixels, TFT_ROW_BYTES);
}

typedef struct {
  enum {
    TFT_RELEASE_RESET,
    TFT_SOFT_RESET,
    TFT_EXIT_SLEEP,
    TFT_CONFIGURE_PANEL,
    TFT_DISPLAY_ON,
    TFT_WAIT_DISPLAY,
    TFT_READY,
  } init_step;
  absolute_time_t deadline;
  bool enabled;
  bool frame_ready;
  uint8_t row;
  uint8_t end_row;
  uint8_t switch_value;
  network_status_t network_status;
} tft_state_t;

static tft_state_t display;

void tft_init(void)
{
  spi_init(TFT_SPI_PORT, 24000000);
  gpio_set_function(TFT_PIN_SCK, GPIO_FUNC_SPI);
  gpio_set_function(TFT_PIN_MOSI, GPIO_FUNC_SPI);

  gpio_init(TFT_PIN_RST);
  gpio_set_dir(TFT_PIN_RST, GPIO_OUT);
  gpio_init(TFT_PIN_DC);
  gpio_set_dir(TFT_PIN_DC, GPIO_OUT);
  gpio_init(TFT_PIN_CS);
  gpio_set_dir(TFT_PIN_CS, GPIO_OUT);
  gpio_init(TFT_PIN_BLK);
  gpio_set_dir(TFT_PIN_BLK, GPIO_OUT);

  tft_deselect();
  gpio_put(TFT_PIN_BLK, 0);
  gpio_put(TFT_PIN_RST, 0);
  display = (tft_state_t){
    .init_step = TFT_RELEASE_RESET,
    .deadline = make_timeout_time_ms(20),
    .enabled = true,
  };
}

static bool tft_init_complete(void)
{
  if (display.init_step != TFT_READY && !time_reached(display.deadline)) {
    return false;
  }

  switch (display.init_step) {
    case TFT_RELEASE_RESET:
      gpio_put(TFT_PIN_RST, 1);
      display.deadline = make_timeout_time_ms(120);
      break;
    case TFT_SOFT_RESET:
      tft_write_command(ST7735_SWRESET);
      display.deadline = make_timeout_time_ms(150);
      break;
    case TFT_EXIT_SLEEP:
      tft_write_command(ST7735_SLPOUT);
      display.deadline = make_timeout_time_ms(120);
      break;
    case TFT_CONFIGURE_PANEL:
      tft_write_command(ST7735_COLMOD);
      tft_write_data_byte(0x05);
      tft_write_command(ST7735_MADCTL);
      tft_write_data_byte(0x00);
      tft_write_command(ST7735_INVOFF);
      tft_write_command(ST7735_NORON);
      display.deadline = make_timeout_time_ms(10);
      break;
    case TFT_DISPLAY_ON:
      tft_write_command(ST7735_DISPON);
      display.deadline = make_timeout_time_ms(100);
      break;
    case TFT_WAIT_DISPLAY:
    case TFT_READY:
      display.init_step = TFT_READY;
      return true;
  }
  display.init_step++;
  return false;
}

void tft_set_backlight(bool enabled)
{
  display.enabled = enabled;
  gpio_put(TFT_PIN_BLK, enabled && display.frame_ready);
}

static const uint8_t *tft_row_pixels(uint8_t y)
{
  if (y < TFT_HEADER_ROWS) {
    return tft_art.header[display.network_status][y];
  }
  if (display.switch_value == '0' || display.switch_value == '1') {
    return tft_art.system[display.switch_value - '0'][y - TFT_HEADER_ROWS];
  }

  // The fallback strip has a solid first row for the surrounding background.
  const int start = (TFT_HEIGHT - TFT_HEADER_ROWS) / 2;
  return tft_art.unknown[y >= start && y < start + TFT_HEADER_ROWS ? y - start : 0];
}

void tft_show_boot_selection(uint8_t switch_value, network_status_t network_status)
{
  if (!display.enabled || !tft_init_complete()) {
    return;
  }

  // Snapshot the two contiguous regions. A change arriving during a pass is
  // picked up on the next pass, even if the panel was suspended in between.
  if (display.row == display.end_row) {
    if ((unsigned)network_status >= TFT_NETWORK_STATES) {
      network_status = NETWORK_OFF;
    }
    bool header = !display.frame_ready || display.network_status != network_status;
    bool body = !display.frame_ready || display.switch_value != switch_value;
    if (!header && !body) return;

    display.network_status = network_status;
    display.switch_value = switch_value;
    display.row = header ? 0 : TFT_HEADER_ROWS;
    display.end_row = body ? TFT_HEIGHT : TFT_HEADER_ROWS;
  }

  tft_draw_row(display.row, tft_row_pixels(display.row));
  display.row++;
  if (display.row == TFT_HEIGHT && !display.frame_ready) {
    display.frame_ready = true;
    gpio_put(TFT_PIN_BLK, 1);
  }
}
