#pragma once

#include <stddef.h>
#include <stdint.h>

#define spi0 0
#define spi_init(port, baud) ((void)0)
int spi_write_blocking(int port, const uint8_t *data, size_t len);
