/* 
 * The MIT License (MIT)
 *
 * Copyright (c) 2019 Ha Thach (tinyusb.org)
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 *
 */

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "bsp/board.h"
#include "tusb.h"
#include "hardware/flash.h"
#include "hardware/sync.h"
#include "hardware/uart.h"
#include "pico/stdlib.h"
#include "st7735.h"
#include "wifi_config.h"

//--------------------------------------------------------------------+
// MACRO CONSTANT TYPEDEF PROTYPES
//--------------------------------------------------------------------+

#define SWITCH_PIN 28
#define BUTTON_DEBOUNCE_MS 30
#define BOOT_SELECTION_MAGIC 0x4C455342u
#define BOOT_SELECTION_VERSION 1u
#define BOOT_SELECTION_STORAGE_OFFSET 0x1FF000u
#define ESP8285_UART_ID uart0
#define ESP8285_UART_TX_PIN 0
#define ESP8285_UART_RX_PIN 1
#define ESP8285_UART_BAUDRATE 115200
#define MQTT_CLIENT_ID "pico-001"
#define MQTT_HOST "192.168.5.102"
#define MQTT_PORT 1883
#define MQTT_PORT_TEXT "1883"
#define MQTT_CMD_TOPIC "boot-switch/pico-001/cmd"
#define MQTT_STATE_TOPIC "boot-switch/pico-001/state"
#define MQTT_AVAILABILITY_TOPIC "boot-switch/pico-001/availability"
#define ESP8285_COMMAND_DELAY_MS 500
#define ESP8285_RESPONSE_TIMEOUT_MS 5000
#define ESP8285_JOIN_TIMEOUT_MS 30000
#define MQTT_CONNECT_TIMEOUT_MS 15000
#define MQTT_AVAILABILITY_INTERVAL_MS 30000

_Static_assert(BOOT_SELECTION_STORAGE_OFFSET % FLASH_SECTOR_SIZE == 0,
              "boot selection storage must be sector-aligned");

/* Blink pattern
 * - 250 ms  : device not mounted
 * - 1000 ms : device mounted
 * - 2500 ms : device is suspended
 */
enum  {
  BLINK_NOT_MOUNTED = 250,
  BLINK_MOUNTED = 1000,
  BLINK_SUSPENDED = 2500,
};


static uint32_t blink_interval_ms = BLINK_NOT_MOUNTED;
static bool tft_refresh_requested = true;
static uint8_t current_switch_value = '0';
static tft_network_status_t current_network_status = TFT_NETWORK_INIT;
static bool mqtt_ready = false;
static bool mqtt_state_publish_requested = false;

typedef struct {
  uint32_t magic;
  uint32_t version;
  uint8_t switch_value;
  uint8_t inverted_switch_value;
  uint8_t reserved[6];
} boot_selection_config_t;

void led_blinking_task(void);
void cdc_task(void);
void button_task(void);
void tft_display_task(void);
void esp8285_init(void);
void esp8285_wifi_task(void);
static bool set_boot_selection(uint8_t switch_value, const char *source);
static void set_network_status(tft_network_status_t network_status);

static bool is_valid_switch_value(uint8_t switch_value)
{
  return switch_value == '0' || switch_value == '1';
}

static const boot_selection_config_t *get_stored_boot_selection_config(void)
{
  return (const boot_selection_config_t *)(XIP_BASE + BOOT_SELECTION_STORAGE_OFFSET);
}

static bool boot_selection_config_is_valid(const boot_selection_config_t *config)
{
  return config->magic == BOOT_SELECTION_MAGIC &&
         config->version == BOOT_SELECTION_VERSION &&
         is_valid_switch_value(config->switch_value) &&
         config->inverted_switch_value == (uint8_t)~config->switch_value;
}

static void load_boot_selection(void)
{
  const boot_selection_config_t *config = get_stored_boot_selection_config();

  if (boot_selection_config_is_valid(config)) {
    current_switch_value = config->switch_value;
  } else {
    current_switch_value = '0';
  }
}

static void save_boot_selection(void)
{
  uint8_t page[FLASH_PAGE_SIZE];
  boot_selection_config_t config = {
    .magic = BOOT_SELECTION_MAGIC,
    .version = BOOT_SELECTION_VERSION,
    .switch_value = current_switch_value,
    .inverted_switch_value = (uint8_t)~current_switch_value,
  };

  const boot_selection_config_t *stored_config = get_stored_boot_selection_config();
  if (boot_selection_config_is_valid(stored_config) &&
      stored_config->switch_value == current_switch_value) {
    return;
  }

  memset(page, 0xFF, sizeof(page));
  memcpy(page, &config, sizeof(config));

  uint32_t interrupts = save_and_disable_interrupts();
  flash_range_erase(BOOT_SELECTION_STORAGE_OFFSET, FLASH_SECTOR_SIZE);
  flash_range_program(BOOT_SELECTION_STORAGE_OFFSET, page, sizeof(page));
  restore_interrupts(interrupts);
}

uint8_t read_switch_value(void)
{
  return current_switch_value;
}

static bool set_boot_selection(uint8_t switch_value, const char *source)
{
  (void) source;

  if (!is_valid_switch_value(switch_value)) {
    return false;
  }

  if (current_switch_value == switch_value) {
    if (mqtt_ready) {
      mqtt_state_publish_requested = true;
    }
    return false;
  }

  current_switch_value = switch_value;
  save_boot_selection();
  tft_refresh_requested = true;

  if (mqtt_ready) {
    mqtt_state_publish_requested = true;
  }

  return true;
}

static void set_network_status(tft_network_status_t network_status)
{
  if (current_network_status == network_status) {
    return;
  }

  current_network_status = network_status;
  tft_refresh_requested = true;
}

/*------------- MAIN -------------*/
int main(void)
{

  gpio_init(SWITCH_PIN);
  gpio_set_dir(SWITCH_PIN, false);
  gpio_set_pulls(SWITCH_PIN, false, true);

  board_init();
  esp8285_init();
  load_boot_selection();
  tft_init();
  tusb_init();

  while (1)
  {
    tud_task(); // tinyusb device task
    led_blinking_task();
    button_task();
    tft_display_task();
    esp8285_wifi_task();

    cdc_task();
  }

  return 0;
}

//--------------------------------------------------------------------+
// ESP8285 WIFI + MQTT
//--------------------------------------------------------------------+
static void cdc_write_text(const char *text)
{
  if (!tud_cdc_connected()) {
    return;
  }

  tud_cdc_write(text, strlen(text));
  tud_cdc_write_flush();
}

static void cdc_write_line_for_command(const char *prefix, const char *command)
{
  cdc_write_text(prefix);
  cdc_write_text(command);
  cdc_write_text("\r\n");
}

void esp8285_init(void)
{
  uart_init(ESP8285_UART_ID, ESP8285_UART_BAUDRATE);
  gpio_set_function(ESP8285_UART_TX_PIN, GPIO_FUNC_UART);
  gpio_set_function(ESP8285_UART_RX_PIN, GPIO_FUNC_UART);
  uart_set_format(ESP8285_UART_ID, 8, 1, UART_PARITY_NONE);
  uart_set_fifo_enabled(ESP8285_UART_ID, true);
}

static const char *boot_selection_name(void)
{
  return current_switch_value == '0' ? "ubuntu" : "windows";
}

static void esp8285_write_command(const char *command)
{
  uart_write_blocking(ESP8285_UART_ID, (const uint8_t *)command, strlen(command));
  uart_write_blocking(ESP8285_UART_ID, (const uint8_t *)"\r\n", 2);
}

static bool esp8285_response_has_success(const char *response, const char *success_token)
{
  return strstr(response, success_token) != NULL ||
         strstr(response, "OK") != NULL ||
         strstr(response, "ALREADY CONNECTED") != NULL ||
         strstr(response, "ALREADY SUBSCRIBE") != NULL;
}

static void mqtt_request_state_publish(void)
{
  if (mqtt_ready) {
    mqtt_state_publish_requested = true;
  }
}

static void mqtt_publish_state(void)
{
  char command[192];
  char log_command[192];
  const char *state = boot_selection_name();

  snprintf(command, sizeof(command),
           "AT+MQTTPUB=0,\"" MQTT_STATE_TOPIC "\",\"%s\",0,1", state);
  snprintf(log_command, sizeof(log_command),
           "AT+MQTTPUB=0,\"" MQTT_STATE_TOPIC "\",\"%s\",0,1", state);

  esp8285_write_command(command);
  cdc_write_line_for_command("[ESP8285] TX: ", log_command);
}

static void mqtt_handle_payload(const char *payload)
{
  if (strcmp(payload, "ubuntu") == 0) {
    (void) set_boot_selection('0', "mqtt");
    mqtt_request_state_publish();
    cdc_write_text("[MQTT] command: ubuntu\r\n");
  } else if (strcmp(payload, "windows") == 0) {
    (void) set_boot_selection('1', "mqtt");
    mqtt_request_state_publish();
    cdc_write_text("[MQTT] command: windows\r\n");
  } else if (strcmp(payload, "toggle") == 0) {
    uint8_t next_value = current_switch_value == '0' ? '1' : '0';
    (void) set_boot_selection(next_value, "mqtt");
    mqtt_request_state_publish();
    cdc_write_text("[MQTT] command: toggle\r\n");
  } else if (strcmp(payload, "status") == 0) {
    mqtt_request_state_publish();
    cdc_write_text("[MQTT] command: status\r\n");
  } else {
    cdc_write_text("[MQTT] ignored command: ");
    cdc_write_text(payload);
    cdc_write_text("\r\n");
  }
}

static bool mqtt_extract_payload(const char *message, char *payload, size_t payload_size)
{
  const char *prefix = "+MQTTSUBRECV:0,\"" MQTT_CMD_TOPIC "\",";
  const char *start = strstr(message, prefix);
  if (start == NULL) {
    return false;
  }

  start += strlen(prefix);
  const char *payload_start = strchr(start, ',');
  if (payload_start == NULL) {
    return false;
  }
  payload_start++;

  while (*payload_start == ' ' || *payload_start == '\"') {
    payload_start++;
  }

  size_t len = 0;
  while (payload_start[len] != '\0' &&
         payload_start[len] != '\r' &&
         payload_start[len] != '\n' &&
         payload_start[len] != '\"' &&
         len < payload_size - 1) {
    len++;
  }

  payload[len] = '\0';
  memcpy(payload, payload_start, len);
  payload[len] = '\0';
  return len > 0;
}

static void mqtt_process_incoming_text(const char *message)
{
  char payload[32];

  if (mqtt_extract_payload(message, payload, sizeof(payload))) {
    cdc_write_text("[MQTT] RX payload: ");
    cdc_write_text(payload);
    cdc_write_text("\r\n");
    mqtt_handle_payload(payload);
  }
}

void esp8285_wifi_task(void)
{
  enum {
    WIFI_STEP_AT,
    WIFI_STEP_ECHO_OFF,
    WIFI_STEP_STATION_MODE,
    WIFI_STEP_JOIN_AP,
    WIFI_STEP_QUERY_IP,
    MQTT_STEP_USERCFG,
    MQTT_STEP_CONNCFG,
    MQTT_STEP_CONN,
    MQTT_STEP_SUBSCRIBE,
    MQTT_STEP_PUBLISH_ONLINE,
    MQTT_STEP_PUBLISH_STATE,
    ESP_STEP_READY,
    ESP_STEP_FAILED,
  };

  typedef struct {
    const char *command;
    const char *log_command;
    const char *success_token;
    uint32_t timeout_ms;
  } esp_command_t;

  static const esp_command_t commands[] = {
    [WIFI_STEP_AT] = {
      .command = "AT",
      .log_command = "AT",
      .success_token = "OK",
      .timeout_ms = ESP8285_RESPONSE_TIMEOUT_MS,
    },
    [WIFI_STEP_ECHO_OFF] = {
      .command = "ATE0",
      .log_command = "ATE0",
      .success_token = "OK",
      .timeout_ms = ESP8285_RESPONSE_TIMEOUT_MS,
    },
    [WIFI_STEP_STATION_MODE] = {
      .command = "AT+CWMODE=1",
      .log_command = "AT+CWMODE=1",
      .success_token = "OK",
      .timeout_ms = ESP8285_RESPONSE_TIMEOUT_MS,
    },
    [WIFI_STEP_JOIN_AP] = {
      .command = "AT+CWJAP=\"" WIFI_SSID "\",\"" WIFI_PASSWORD "\"",
      .log_command = "AT+CWJAP=\"" WIFI_SSID "\",\"********\"",
      .success_token = "WIFI GOT IP",
      .timeout_ms = ESP8285_JOIN_TIMEOUT_MS,
    },
    [WIFI_STEP_QUERY_IP] = {
      .command = "AT+CIFSR",
      .log_command = "AT+CIFSR",
      .success_token = "OK",
      .timeout_ms = ESP8285_RESPONSE_TIMEOUT_MS,
    },
    [MQTT_STEP_USERCFG] = {
      .command = "AT+MQTTUSERCFG=0,1,\"" MQTT_CLIENT_ID "\",\"\",\"\",0,0,\"\"",
      .log_command = "AT+MQTTUSERCFG=0,1,\"" MQTT_CLIENT_ID "\",\"\",\"\",0,0,\"\"",
      .success_token = "OK",
      .timeout_ms = ESP8285_RESPONSE_TIMEOUT_MS,
    },
    [MQTT_STEP_CONNCFG] = {
      .command = "AT+MQTTCONNCFG=0,120,0,\"" MQTT_AVAILABILITY_TOPIC "\",\"offline\",0,1",
      .log_command = "AT+MQTTCONNCFG=0,120,0,\"" MQTT_AVAILABILITY_TOPIC "\",\"offline\",0,1",
      .success_token = "OK",
      .timeout_ms = ESP8285_RESPONSE_TIMEOUT_MS,
    },
    [MQTT_STEP_CONN] = {
      .command = "AT+MQTTCONN=0,\"" MQTT_HOST "\"," MQTT_PORT_TEXT ",1",
      .log_command = "AT+MQTTCONN=0,\"" MQTT_HOST "\"," MQTT_PORT_TEXT ",1",
      .success_token = "OK",
      .timeout_ms = MQTT_CONNECT_TIMEOUT_MS,
    },
    [MQTT_STEP_SUBSCRIBE] = {
      .command = "AT+MQTTSUB=0,\"" MQTT_CMD_TOPIC "\",0",
      .log_command = "AT+MQTTSUB=0,\"" MQTT_CMD_TOPIC "\",0",
      .success_token = "OK",
      .timeout_ms = ESP8285_RESPONSE_TIMEOUT_MS,
    },
    [MQTT_STEP_PUBLISH_ONLINE] = {
      .command = "AT+MQTTPUB=0,\"" MQTT_AVAILABILITY_TOPIC "\",\"online\",0,1",
      .log_command = "AT+MQTTPUB=0,\"" MQTT_AVAILABILITY_TOPIC "\",\"online\",0,1",
      .success_token = "OK",
      .timeout_ms = ESP8285_RESPONSE_TIMEOUT_MS,
    },
  };

  static bool started = false;
  static bool command_sent = false;
  static uint8_t step = WIFI_STEP_AT;
  static uint32_t next_command_ms = 0;
  static uint32_t response_deadline_ms = 0;
  static char response[512];
  static size_t response_len = 0;
  static uint32_t last_availability_publish_ms = 0;
  static char incoming[512];
  static size_t incoming_len = 0;

  uint32_t now = board_millis();

  if (!started) {
    started = true;
    set_network_status(TFT_NETWORK_INIT);
    cdc_write_text("\r\n[ESP8285] Wi-Fi/MQTT sequence started\r\n");
  }

  if (step == ESP_STEP_FAILED) {
    return;
  }

  if (step == ESP_STEP_READY) {
    while (uart_is_readable(ESP8285_UART_ID) && incoming_len < sizeof(incoming) - 1) {
      incoming[incoming_len++] = (char) uart_getc(ESP8285_UART_ID);
    }
    incoming[incoming_len] = '\0';

    if (incoming_len > 0 && strstr(incoming, "\n") != NULL) {
      cdc_write_text("[ESP8285] RX:\r\n");
      cdc_write_text(incoming);

      if (strstr(incoming, "+MQTTDISCONNECTED") != NULL) {
        cdc_write_text("[ESP8285] MQTT disconnected, reconnecting\r\n");
        mqtt_ready = false;
        set_network_status(TFT_NETWORK_WIFI);
        step = MQTT_STEP_CONN;
        command_sent = false;
        next_command_ms = now + ESP8285_COMMAND_DELAY_MS;
        incoming_len = 0;
        incoming[0] = '\0';
        return;
      }

      mqtt_process_incoming_text(incoming);
      incoming_len = 0;
      incoming[0] = '\0';
    } else if (incoming_len >= sizeof(incoming) - 1) {
      incoming_len = 0;
      incoming[0] = '\0';
    }

    if (mqtt_state_publish_requested) {
      mqtt_state_publish_requested = false;
      step = MQTT_STEP_PUBLISH_STATE;
      command_sent = false;
      next_command_ms = now;
      return;
    }

    if (now - last_availability_publish_ms >= MQTT_AVAILABILITY_INTERVAL_MS) {
      last_availability_publish_ms = now;
      step = MQTT_STEP_PUBLISH_ONLINE;
      command_sent = false;
      next_command_ms = now;
      return;
    }
    return;
  }

  if (!command_sent) {
    const char *command = NULL;
    const char *log_command = NULL;

    if ((int32_t)(now - next_command_ms) < 0) {
      return;
    }

    while (uart_is_readable(ESP8285_UART_ID)) {
      (void) uart_getc(ESP8285_UART_ID);
    }

    if (step == MQTT_STEP_PUBLISH_STATE) {
      mqtt_publish_state();
      command_sent = true;
      response_len = 0;
      memset(response, 0, sizeof(response));
      response_deadline_ms = now + ESP8285_RESPONSE_TIMEOUT_MS;
      return;
    }

    command = commands[step].command;
    log_command = commands[step].log_command;
    response_len = 0;
    memset(response, 0, sizeof(response));
    esp8285_write_command(command);
    cdc_write_line_for_command("[ESP8285] TX: ", log_command);

    response_deadline_ms = now + commands[step].timeout_ms;
    command_sent = true;
    return;
  }

  while (uart_is_readable(ESP8285_UART_ID) && response_len < sizeof(response) - 1) {
    response[response_len++] = (char) uart_getc(ESP8285_UART_ID);
  }
  response[response_len] = '\0';

  const char *success_token = step == MQTT_STEP_PUBLISH_STATE ? "OK" : commands[step].success_token;
  if (response_len > 0 && esp8285_response_has_success(response, success_token)) {
    cdc_write_text("[ESP8285] RX:\r\n");
    cdc_write_text(response);
    cdc_write_text("[ESP8285] RESULT: OK\r\n");

    step++;
    command_sent = false;
    next_command_ms = now + ESP8285_COMMAND_DELAY_MS;

    if (step == MQTT_STEP_USERCFG) {
      set_network_status(TFT_NETWORK_WIFI);
    }

    if (step == ESP_STEP_READY) {
      if (!mqtt_ready) {
        mqtt_ready = true;
        set_network_status(TFT_NETWORK_MQTT);
        mqtt_state_publish_requested = false;
        last_availability_publish_ms = now - MQTT_AVAILABILITY_INTERVAL_MS;
        cdc_write_text("[ESP8285] MQTT ready\r\n");
      }
    }
    return;
  }

  if (response_len > 0 && strstr(response, "ERROR") != NULL) {
    cdc_write_text("[ESP8285] RX:\r\n");
    cdc_write_text(response);
    cdc_write_text("[ESP8285] RESULT: ERROR\r\n");
    mqtt_ready = false;
    if (step >= MQTT_STEP_USERCFG) {
      set_network_status(TFT_NETWORK_WIFI);
    } else {
      set_network_status(TFT_NETWORK_OFF);
    }
    step = ESP_STEP_FAILED;
    return;
  }

  if ((int32_t)(now - response_deadline_ms) < 0) {
    return;
  }

  if (response_len > 0) {
    cdc_write_text("[ESP8285] RX:\r\n");
    cdc_write_text(response);
    cdc_write_text("[ESP8285] RESULT: EXPECTED TOKEN NOT FOUND\r\n");
  } else {
    cdc_write_text("[ESP8285] RESULT: TIMEOUT\r\n");
  }

  mqtt_ready = false;
  if (step >= MQTT_STEP_USERCFG) {
    set_network_status(TFT_NETWORK_WIFI);
  } else {
    set_network_status(TFT_NETWORK_OFF);
  }
  step = ESP_STEP_FAILED;
}

//--------------------------------------------------------------------+
// BUTTON TASK
//--------------------------------------------------------------------+
void button_task(void)
{
  static bool initialized = false;
  static bool debounced_pressed = false;
  static bool last_raw_pressed = false;
  static uint32_t last_change_ms = 0;

  bool raw_pressed = gpio_get(SWITCH_PIN);
  uint32_t now = board_millis();

  if (!initialized) {
    initialized = true;
    debounced_pressed = raw_pressed;
    last_raw_pressed = raw_pressed;
    last_change_ms = now;
    return;
  }

  if (raw_pressed != last_raw_pressed) {
    last_raw_pressed = raw_pressed;
    last_change_ms = now;
    return;
  }

  if (raw_pressed == debounced_pressed || now - last_change_ms < BUTTON_DEBOUNCE_MS) {
    return;
  }

  debounced_pressed = raw_pressed;
  if (debounced_pressed) {
    uint8_t next_value = current_switch_value == '0' ? '1' : '0';
    (void) set_boot_selection(next_value, "button");
  }
}

//--------------------------------------------------------------------+
// Device callbacks
//--------------------------------------------------------------------+

// Invoked when device is mounted
void tud_mount_cb(void)
{
  blink_interval_ms = BLINK_MOUNTED;
  tft_set_backlight(true);
  tft_refresh_requested = true;
}

// Invoked when device is unmounted
void tud_umount_cb(void)
{
  blink_interval_ms = BLINK_NOT_MOUNTED;
}

// Invoked when usb bus is suspended
// remote_wakeup_en : if host allow us  to perform remote wakeup
// Within 7ms, device must draw an average of current less than 2.5 mA from bus
void tud_suspend_cb(bool remote_wakeup_en)
{
  (void) remote_wakeup_en;
  blink_interval_ms = BLINK_SUSPENDED;
  tft_set_backlight(false);
}

// Invoked when usb bus is resumed
void tud_resume_cb(void)
{
  blink_interval_ms = BLINK_MOUNTED;
  tft_set_backlight(true);
  tft_refresh_requested = true;
}


//--------------------------------------------------------------------+
// USB CDC
//--------------------------------------------------------------------+
void cdc_task(void)
{
  // connected() check for DTR bit
  // Most but not all terminal client set this when making connection
  // if ( tud_cdc_connected() )
  {
    // connected and there are data available
    if ( tud_cdc_available() )
    {
      // read datas
      char buf[64];
      uint32_t count = tud_cdc_read(buf, sizeof(buf));
      (void) count;

      // Echo back
      // Note: Skip echo by commenting out write() and write_flush()
      // for throughput test e.g
      //    $ dd if=/dev/zero of=/dev/ttyACM0 count=10000
      tud_cdc_write(buf, count);
      tud_cdc_write_flush();
    }
  }
}

// Invoked when cdc when line state changed e.g connected/disconnected
void tud_cdc_line_state_cb(uint8_t itf, bool dtr, bool rts)
{
  (void) itf;
  (void) rts;

  // TODO set some indicator
  if ( dtr )
  {
    // Terminal connected
  }else
  {
    // Terminal disconnected
  }
}

// Invoked when CDC interface received data from host
void tud_cdc_rx_cb(uint8_t itf)
{
  (void) itf;
}

//--------------------------------------------------------------------+
// BLINKING TASK
//--------------------------------------------------------------------+
void led_blinking_task(void)
{
  static uint32_t start_ms = 0;
  static bool led_state = false;

  // Blink every interval ms
  if ( board_millis() - start_ms < blink_interval_ms) return; // not enough time
  start_ms += blink_interval_ms;

  board_led_write(led_state);
  led_state = 1 - led_state; // toggle
}

//--------------------------------------------------------------------+
// TFT DISPLAY TASK
//--------------------------------------------------------------------+
void tft_display_task(void)
{
  static uint8_t previous_switch_value = 0;
  static tft_network_status_t previous_network_status = TFT_NETWORK_INIT;
  uint8_t switch_value = read_switch_value();

  if (!tft_refresh_requested &&
      switch_value == previous_switch_value &&
      current_network_status == previous_network_status) {
    return;
  }

  tft_show_boot_selection(switch_value, current_network_status);
  previous_switch_value = switch_value;
  previous_network_status = current_network_status;
  tft_refresh_requested = false;
}
