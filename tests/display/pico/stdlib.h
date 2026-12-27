#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef uint64_t absolute_time_t;
extern uint64_t now_ms;
#define make_timeout_time_ms(delay) (now_ms + (delay))
#define time_reached(deadline) (now_ms >= (deadline))
#define gpio_init(pin) ((void)0)
#define gpio_set_dir(pin, dir) ((void)0)
#define gpio_set_function(pin, fn) ((void)0)
void gpio_put(unsigned pin, bool value);
