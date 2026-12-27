// The panel takes RGB565 most significant byte first. Keep the data in flash.
#include "tft_art.h"

.section .rodata.tft_art,"a",%progbits
.balign 4
.global tft_art
.type tft_art, %object
tft_art:
.incbin "tft_art.rgb565"
.size tft_art, . - tft_art
.if (. - tft_art) != TFT_ART_BYTES
.error "Unexpected TFT strip size. Regenerate tft_art.rgb565."
.endif

#ifdef __linux__
.section .note.GNU-stack,"",%progbits
#endif
