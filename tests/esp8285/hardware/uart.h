#pragma once

#include <stdbool.h>

#define uart0 0
#define uart_set_format(port, bits, stop, parity) ((void)0)
#define uart_set_fifo_enabled(port, enabled) ((void)0)
void uart_init(int port, unsigned baud);
bool uart_is_readable(int port);
char uart_getc(int port);
bool uart_is_writable(int port);
void uart_putc_raw(int port, char c);
