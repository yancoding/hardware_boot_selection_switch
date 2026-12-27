#ifndef TFT_ART_H_
#define TFT_ART_H_

// Shared by the host renderer, assembler and ST7735 driver.
#define TFT_WIDTH 128
#define TFT_HEIGHT 160
#define TFT_HEADER_ROWS 24
#define TFT_BODY_ROWS (TFT_HEIGHT - TFT_HEADER_ROWS)
#define TFT_ROW_BYTES (2 * TFT_WIDTH)
#define TFT_NETWORK_STATES 4
#define TFT_ART_BYTES ((TFT_NETWORK_STATES * TFT_HEADER_ROWS + 2 * TFT_BODY_ROWS + TFT_HEADER_ROWS) * TFT_ROW_BYTES)

#ifndef __ASSEMBLER__
#include <stdint.h>

typedef uint8_t tft_row_t[TFT_ROW_BYTES];
typedef struct {
  tft_row_t header[TFT_NETWORK_STATES][TFT_HEADER_ROWS];
  tft_row_t system[2][TFT_BODY_ROWS];
  tft_row_t unknown[TFT_HEADER_ROWS];
} tft_art_t;

_Static_assert(sizeof(tft_art_t) == TFT_ART_BYTES, "TFT artwork layout mismatch");
extern const tft_art_t tft_art;
#endif
#endif
