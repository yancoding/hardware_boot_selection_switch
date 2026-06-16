#ifndef WIFI_CONFIG_H_
#define WIFI_CONFIG_H_

#define WIFI_SSID ""
#define WIFI_PASSWORD ""

#if __has_include("wifi_config.local.h")
#include "wifi_config.local.h"
#endif

#endif
