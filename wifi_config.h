#ifndef WIFI_CONFIG_H_
#define WIFI_CONFIG_H_

#if !defined(WIFI_SSID) && __has_include("wifi_config.local.h")
#include "wifi_config.local.h"
#endif

#ifndef WIFI_SSID
#define WIFI_SSID ""
#endif
#ifndef WIFI_PASSWORD
#define WIFI_PASSWORD ""
#endif
#ifndef MQTT_HOST
#define MQTT_HOST "192.168.5.102"
#endif
#ifndef MQTT_PORT
#define MQTT_PORT 1883
#endif
#ifndef MQTT_CLIENT_ID
#define MQTT_CLIENT_ID "pico-001"
#endif

#endif
