#ifndef ESP8285_H_
#define ESP8285_H_

#include "boot_switch.h"

void esp8285_init(void);
network_status_t esp8285_task(uint32_t now_ms);
void esp8285_request_state(void);

#endif
