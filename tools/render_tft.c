// Host-only artwork generator. The firmware reads the resulting RGB565 strips
// directly from flash. See Readme.md for the build and rendering commands.
#include <cairo.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "boot_switch.h"
#include "tft_art.h"

enum { SCALE = 4 };
enum { BACKGROUND = 0x080d18, WHITE = 0xffffff };
_Static_assert(NETWORK_INIT == 0 && NETWORK_OFF + 1 == TFT_NETWORK_STATES,
               "Render one header strip per network state");
static const double pi = 3.141592653589793;
static cairo_t *cr;

#define RGB(c) (((c) >> 16) & 255) / 255., (((c) >> 8) & 255) / 255., ((c) & 255) / 255.

static void color(unsigned rgb)
{
  cairo_set_source_rgb(cr, RGB(rgb));
}

static void disc(double x, double y, double r)
{
  cairo_arc(cr, x, y, r, 0, 2 * pi);
  cairo_fill(cr);
}

static void capsule(double x, double y, double w, double h)
{
  double r = h / 2;
  cairo_arc(cr, x + w - r, y + r, r, -pi / 2, pi / 2);
  cairo_arc(cr, x + r, y + r, r, pi / 2, 3 * pi / 2);
  cairo_fill(cr);
}

static void text(const char *label, double x, double y, double size, bool chinese)
{
  cairo_select_font_face(cr, chinese ? "Noto Sans CJK SC" : "Ubuntu Sans",
                         CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
  cairo_set_font_size(cr, size);
  cairo_text_extents_t e;
  cairo_text_extents(cr, label, &e);
  cairo_move_to(cr, x - e.x_bearing - e.width / 2, y - e.y_bearing - e.height / 2);
  cairo_show_text(cr, label);
  cairo_new_path(cr);
}

static void header(network_status_t network)
{
  color(BACKGROUND);
  cairo_paint(cr);
  color(0xcedbed);
  text("下次启动", 32, 13, 12, true);

  if (network == NETWORK_INIT) {
    color(0xffcc79);
    text("连接中", 102, 13, 12, true);
    cairo_set_line_width(cr, 1.7);
    cairo_arc(cr, 73, 13, 4.8, -pi / 3, 7 * pi / 6);
    cairo_stroke(cr);
    return;
  }

  bool off = network == NETWORK_OFF;
  color(off ? 0xa1aec2 : network == NETWORK_WIFI ? 0x6ccfff : 0x56e5b1);
  text(off ? "离线" : network == NETWORK_WIFI ? "Wi-Fi" : "MQTT",
       off ? 108 : 104, 13, 12, off);
  double x = off ? 85 : 76;
  cairo_set_line_width(cr, 1.5);
  for (int r = 5; r <= 9; r += 4) {
    cairo_arc(cr, x, 17, r, -3 * pi / 4, -pi / 4);
    cairo_stroke(cr);
  }
  disc(x, 17, 1.5);
  if (off) {
    for (int pass = 0; pass < 2; pass++) {
      color(pass ? 0xa1aec2 : BACKGROUND);
      cairo_set_line_width(cr, pass ? 1.5 : 3.5);
      cairo_move_to(cr, x - 5, 7);
      cairo_line_to(cr, x + 5, 18);
      cairo_stroke(cr);
    }
  }
}

static void gradient(double top, double bottom, unsigned start, unsigned end)
{
  cairo_pattern_t *p = cairo_pattern_create_linear(0, top, 0, bottom);
  cairo_pattern_add_color_stop_rgb(p, 0, RGB(start));
  cairo_pattern_add_color_stop_rgb(p, 1, RGB(end));
  cairo_set_source(cr, p);
  cairo_pattern_destroy(p);
}

static void sky(bool windows)
{
  gradient(26, 96, BACKGROUND, windows ? 0x11277f : 0x5b1852);
  cairo_paint(cr);
  cairo_save(cr);
  cairo_translate(cr, 64, 94);
  cairo_scale(cr, 1, 0.59);
  cairo_pattern_t *p = cairo_pattern_create_radial(0, 0, 0, 0, 0, 98);
  cairo_pattern_add_color_stop_rgb(p, 0, RGB(windows ? 0xe1ffff : 0xfff4ab));
  cairo_pattern_add_color_stop_rgb(p, .22, RGB(windows ? 0x46cfff : 0xff9847));
  cairo_pattern_add_color_stop_rgba(p, .46, RGB(windows ? 0x185af9 : 0xe12e59), .68);
  cairo_pattern_add_color_stop_rgba(p, 1, RGB(windows ? 0x382389 : 0xa63283), 0);
  cairo_set_source(cr, p);
  cairo_paint(cr);
  cairo_pattern_destroy(p);
  cairo_restore(cr);

  // Fixed star positions keep switching between the two skies visually stable.
  const uint8_t stars[][2] = {
    {9, 53}, {15, 36}, {26, 58}, {28, 32}, {35, 44}, {6, 70}, {24, 77}, {38, 68},
    {96, 34}, {101, 63}, {111, 37}, {116, 67}, {123, 48}, {94, 74}, {117, 82},
  };
  for (unsigned i = 0; i < sizeof(stars) / sizeof(stars[0]); i++) {
    cairo_set_source_rgba(cr, 1, 1, 1, .45 + .16 * (i % 4));
    disc(stars[i][0] + .5, stars[i][1] + .5, .48 + .13 * (i % 3));
  }

  // A thin rim separates the illuminated sky from the dark title area.
  gradient(86, 101, 0xfffffb, windows ? 0x3a77e7 : 0xff8448);
  disc(64, 252, 166);
  gradient(87, 116, windows ? 0x0c2350 : 0x341632, BACKGROUND);
  disc(64, 252, 164.8);
}

static void ubuntu_logo(void)
{
  gradient(31, 79, 0xff762d, 0xe53a07);
  disc(64, 55, 24);
  color(WHITE);
  cairo_save(cr);
  cairo_translate(cr, 64, 55);
  for (int i = 0; i < 3; i++) {
    cairo_set_line_width(cr, 4.3);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_BUTT);
    cairo_arc(cr, 0, 0, 12.2, -0.61, 0.61);
    cairo_stroke(cr);
    disc(-14, 0, 3.6);
    cairo_rotate(cr, 2 * pi / 3);
  }
  cairo_restore(cr);
}

static void windows_logo(void)
{
  for (int i = 0; i < 4; i++) {
    int x = i % 2 ? 65 : 43, y = i < 2 ? 34 : 56;
    gradient(y, y + 20, i % 2 ? 0x7beaff : 0xb4f9ff, i % 2 ? 0x1b96ff : 0x48c4ff);
    cairo_rectangle(cr, x, y, 20, 20);
    cairo_fill(cr);
  }
}

static void selection(bool windows)
{
  sky(windows);
  if (windows) windows_logo();
  else ubuntu_logo();
  color(WHITE);
  text(windows ? "Windows" : "Ubuntu", 64, 107, 24, false);

  color(0x242e40);
  capsule(11, 129, 48, 22);
  color(windows ? 0x60ccff : 0xff884c);
  capsule(windows ? 35 : 13, 131, 22, 18);
  color(windows ? 0xb0bdd0 : BACKGROUND);
  text("0", 24, 140, 14, false);
  color(windows ? BACKGROUND : 0xb0bdd0);
  text("1", 46, 140, 14, false);
  color(0xe0e9f6);
  text("按键切换", 93, 140, 12, true);
}

static void write_strip(FILE *file, int top, int bottom)
{
  cairo_surface_t *surface = cairo_get_target(cr);
  cairo_surface_flush(surface);
  const uint8_t *data = cairo_image_surface_get_data(surface);
  int stride = cairo_image_surface_get_stride(surface);
  for (int y = top; y < bottom; y++) {
    for (int x = 0; x < TFT_WIDTH; x++) {
      unsigned r = 0, g = 0, b = 0;
      for (int dy = 0; dy < SCALE; dy++) {
        const uint32_t *line = (const uint32_t *)(data + (y * SCALE + dy) * stride);
        for (int dx = 0; dx < SCALE; dx++) {
          uint32_t pixel = line[x * SCALE + dx];
          r += (pixel >> 16) & 255;
          g += (pixel >> 8) & 255;
          b += pixel & 255;
        }
      }
      const unsigned max = SCALE * SCALE * 255;
      unsigned value = ((r * 31 + max / 2) / max << 11)
                     | ((g * 63 + max / 2) / max << 5)
                     | ((b * 31 + max / 2) / max);
      fputc(value >> 8, file);
      fputc(value & 255, file);
    }
  }
}

int main(int argc, char **argv)
{
  if (argc != 2) return EXIT_FAILURE;
  FILE *file = fopen(argv[1], "wb");
  if (!file) return EXIT_FAILURE;
  cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24,
                                                       TFT_WIDTH * SCALE, TFT_HEIGHT * SCALE);
  cr = cairo_create(surface);
  cairo_surface_destroy(surface);
  cairo_scale(cr, SCALE, SCALE);
  cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
  for (int i = NETWORK_INIT; i <= NETWORK_OFF; i++) {
    header(i);
    write_strip(file, 0, TFT_HEADER_ROWS);
  }
  for (int i = 0; i < 2; i++) {
    selection(i);
    write_strip(file, TFT_HEADER_ROWS, TFT_HEIGHT);
  }
  color(BACKGROUND);
  cairo_paint(cr);
  color(0xffcc79);
  text("未选择系统", 64, 12, 15, true);
  write_strip(file, 0, TFT_HEADER_ROWS);
  bool ok = !ferror(file) && cairo_status(cr) == CAIRO_STATUS_SUCCESS;
  cairo_destroy(cr);
  return fclose(file) == 0 && ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
