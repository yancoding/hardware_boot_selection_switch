#include "esp8285.h"

#include <stdbool.h>
#include <string.h>

#include "hardware/gpio.h"
#include "hardware/uart.h"
#include "wifi_config.h"

#define ESP_UART uart0
#define ESP_TX_PIN 0
#define ESP_RX_PIN 1
#define ESP_BAUDRATE 115200
#define SETUP_GAP_MS 500
#define PUBLISH_GAP_MS 20
#define RESPONSE_TIMEOUT_MS 5000
#define MAX_RETRY_MS 30000
#define AVAILABILITY_INTERVAL_MS 30000

#define STRINGIFY_PORT_(port) #port
#define STRINGIFY_PORT(port) STRINGIFY_PORT_(port)
#define MQTT_TOPIC "boot-switch/" MQTT_CLIENT_ID
#define COMMAND_PREFIX "+MQTTSUBRECV:0,\"" MQTT_TOPIC "/cmd\","
#define PUBLISH_STATE(name) "AT+MQTTPUB=0,\"" MQTT_TOPIC "/state\",\"" name "\",0,1\r\n"

typedef enum {
  PROBE,
  ECHO_OFF,
  STATION_MODE,
  JOIN_AP,
  QUERY_IP,
  MQTT_CLEAN,
  MQTT_USER,
  MQTT_CONFIG,
  MQTT_CONNECT,
  MQTT_SUBSCRIBE,
  PUBLISH_ONLINE,
  PUBLISH_SELECTION,
  READY,
} esp_step_t;

// Each command completes on its final response. The Pico owns reconnects.
static const char *const commands[] = {
  [PROBE] = "AT\r\n",
  [ECHO_OFF] = "ATE0\r\n",
  [STATION_MODE] = "AT+CWMODE=1\r\n",
  [JOIN_AP] = "AT+CWJAP=\"" WIFI_SSID "\",\"" WIFI_PASSWORD "\"\r\n",
  [QUERY_IP] = "AT+CIFSR\r\n",
  [MQTT_CLEAN] = "AT+MQTTCLEAN=0\r\n",
  [MQTT_USER] = "AT+MQTTUSERCFG=0,1,\"" MQTT_CLIENT_ID "\",\"\",\"\",0,0,\"\"\r\n",
  [MQTT_CONFIG] = "AT+MQTTCONNCFG=0,120,0,\"" MQTT_TOPIC "/availability\",\"offline\",0,1\r\n",
  [MQTT_CONNECT] = "AT+MQTTCONN=0,\"" MQTT_HOST "\"," STRINGIFY_PORT(MQTT_PORT) ",0\r\n",
  [MQTT_SUBSCRIBE] = "AT+MQTTSUB=0,\"" MQTT_TOPIC "/cmd\",0\r\n",
  [PUBLISH_ONLINE] = "AT+MQTTPUB=0,\"" MQTT_TOPIC "/availability\",\"online\",0,1\r\n",
};

static esp_step_t step;
static network_status_t status;
static bool awaiting_reply;
static bool publish_requested;
static uint32_t retry_ms;
static uint32_t last_online_ms;
static uint32_t timer_start_ms;
static uint32_t wait_ms = SETUP_GAP_MS;
static const char *tx;

void esp8285_init(void)
{
  if (WIFI_SSID[0] == '\0') {
    status = NETWORK_OFF;
    return;
  }
  uart_init(ESP_UART, ESP_BAUDRATE);
  gpio_set_function(ESP_TX_PIN, GPIO_FUNC_UART);
  gpio_set_function(ESP_RX_PIN, GPIO_FUNC_UART);
  uart_set_format(ESP_UART, 8, 1, UART_PARITY_NONE);
  uart_set_fifo_enabled(ESP_UART, true);
}

void esp8285_request_state(void)
{
  publish_requested = true;
}

static void schedule_retry(uint32_t now, bool wifi_connected)
{
  // A broker outage should not repeatedly disconnect a working Wi-Fi link.
  step = wifi_connected ? MQTT_CLEAN : PROBE;
  status = wifi_connected ? NETWORK_WIFI : NETWORK_OFF;
  if (tx) {
    // Terminate the partial line. Its reply must not advance the retry.
    tx = "\r\n";
  }
  awaiting_reply = false;
  retry_ms = retry_ms ? retry_ms * 2 : 1000;
  if (retry_ms > MAX_RETRY_MS) {
    retry_ms = MAX_RETRY_MS;
  }
  timer_start_ms = now;
  wait_ms = retry_ms;
  cdc_log(wifi_connected ? "[MQTT] retry pending\r\n" : "[ESP8285] retry pending\r\n");
}

static void command_complete(uint32_t now)
{
  awaiting_reply = false;
  timer_start_ms = now;
  // Keep the module's setup pacing without delaying USB or interactive publishes.
  wait_ms = step < PUBLISH_ONLINE ? SETUP_GAP_MS : PUBLISH_GAP_MS;

  if (step == QUERY_IP) {
    status = NETWORK_WIFI;
    cdc_log("[ESP8285] Wi-Fi connected\r\n");
    step = MQTT_USER;
    return;
  } else if (step == PUBLISH_ONLINE) {
    last_online_ms = now;
    // The periodic heartbeat does not need to republish the selection.
    if (status == NETWORK_MQTT) {
      step = READY;
      return;
    }
  } else if (step == PUBLISH_SELECTION && status != NETWORK_MQTT) {
    status = NETWORK_MQTT;
    retry_ms = 0;
    cdc_log("[MQTT] ready\r\n");
  }
  step++;
}

static void handle_payload(const char *data)
{
  // Match the length as well as the entire unquoted text payload.
  if (strcmp(data, "6,ubuntu") == 0) {
    set_boot_selection('0');
    cdc_log("[MQTT] ubuntu\r\n");
  } else if (strcmp(data, "7,windows") == 0) {
    set_boot_selection('1');
    cdc_log("[MQTT] windows\r\n");
  } else if (strcmp(data, "6,toggle") == 0) {
    set_boot_selection(read_switch_value() == '0' ? '1' : '0');
    cdc_log("[MQTT] toggle\r\n");
  } else if (strcmp(data, "6,status") == 0) {
    esp8285_request_state();
  }
}

static void handle_line(const char *line, uint32_t now)
{
  // Notifications may arrive while waiting for any response, including PUB.
  if (strncmp(line, COMMAND_PREFIX, sizeof(COMMAND_PREFIX) - 1) == 0) {
    if (step >= MQTT_SUBSCRIBE) {
      handle_payload(line + sizeof(COMMAND_PREFIX) - 1);
    }
  } else if (step == PROBE && awaiting_reply && strcmp(line, "ready") == 0) {
    // On cold boot the module may have missed our first AT.
    tx = NULL;
    awaiting_reply = false;
    timer_start_ms = now;
    wait_ms = SETUP_GAP_MS;
  } else if ((strcmp(line, "WIFI DISCONNECT") == 0 && step > JOIN_AP) ||
             (strcmp(line, "ready") == 0 && step != PROBE)) {
    cdc_log("[ESP8285] Wi-Fi lost or module reset\r\n");
    schedule_retry(now, false);
  } else if (step >= MQTT_CONNECT && (strcmp(line, "+MQTTDISCONNECTED:0") == 0 ||
                                     strcmp(line, "+MQTTDISCONNECTED") == 0)) {
    cdc_log("[MQTT] disconnected\r\n");
    schedule_retry(now, true);
  } else if (awaiting_reply && !tx) {
    if (strcmp(line, "OK") == 0 ||
        (step == MQTT_SUBSCRIBE && strcmp(line, "ALREADY SUBSCRIBE") == 0) ||
        (step == MQTT_CONNECT && strcmp(line, "ALREADY CONNECTED") == 0)) {
      command_complete(now);
    } else if (step == JOIN_AP && strncmp(line, "+CWJAP:", 7) == 0 &&
               line[7] >= '0' && line[7] <= '9' && line[8] == '\0') {
      cdc_log(line);
      cdc_log("\r\n");
    } else if (strcmp(line, "ERROR") == 0 || strcmp(line, "FAIL") == 0) {
      if (step == MQTT_CLEAN) {
        // There may be no prior session to close on a cold start.
        command_complete(now);
      } else {
        cdc_log("[ESP8285] command failed\r\n");
        schedule_retry(now, step > QUERY_IP);
      }
    }
  }
}

// A payload can itself contain line breaks. Consume its declared bytes before
// interpreting a new line as an AT response, even for unsupported commands.
static size_t payload_length(const char *line, size_t length)
{
  size_t start = sizeof(COMMAND_PREFIX) - 1;
  if (length <= start || length > start + 4 || memcmp(line, COMMAND_PREFIX, start)) {
    return 0;
  }
  size_t count = 0;
  for (size_t i = start; i < length; i++) {
    if (line[i] < '0' || line[i] > '9') {
      return 0;
    }
    count = count * 10 + (line[i] - '0');
  }
  return count;
}

static void receive_byte(char byte, uint32_t now)
{
  static char line[192];
  static size_t length;
  static size_t payload_left;
  static bool discard;
  static uint32_t last_byte_ms;

  // Resynchronize after a truncated UART frame, e.g. during a module reset.
  if (now - last_byte_ms >= 1000) {
    length = 0;
    payload_left = 0;
    discard = false;
  }
  last_byte_ms = now;
  if (payload_left) {
    payload_left--;
    if (byte == '\n' || byte == '\r') {
      discard = true;
    }
  } else if (byte == ',' && !discard) {
    payload_left = payload_length(line, length);
  } else if (byte == '\n') {
    if (!discard) {
      if (length && line[length - 1] == '\r') {
        length--;
      }
      line[length] = '\0';
      handle_line(line, now);
    }
    length = 0;
    discard = false;
    return;
  }
  if (byte == '\0' || length == sizeof(line) - 1) {
    // Never treat a truncated notification or its tail as a new command.
    discard = true;
  } else if (!discard) {
    line[length++] = byte;
  }
}

static void start_command(uint32_t now)
{
  if (step == READY) {
    if (now - last_online_ms >= AVAILABILITY_INTERVAL_MS) {
      step = PUBLISH_ONLINE;
    } else if (publish_requested) {
      step = PUBLISH_SELECTION;
    } else {
      return;
    }
  }

  if (step == PROBE) {
    status = NETWORK_INIT;
  }
  // Log command names only. An echoed join command contains credentials.
  if (step < PUBLISH_ONLINE) {
    char name[24];
    size_t length = strcspn(commands[step], "=\r");
    if (length + 3 <= sizeof(name)) {
      memcpy(name, commands[step], length);
      memcpy(name + length, "\r\n", 3);
      cdc_log(name);
    }
  }
  if (step == PUBLISH_SELECTION) {
    tx = read_switch_value() == '0' ? PUBLISH_STATE("ubuntu") : PUBLISH_STATE("windows");
    // A change during this publish schedules a new one, even before OK.
    publish_requested = false;
  } else {
    tx = commands[step];
  }
  awaiting_reply = true;
  timer_start_ms = now;
  wait_ms = step == JOIN_AP ? 30000 : step == MQTT_CONNECT ? 15000 : RESPONSE_TIMEOUT_MS;
}

network_status_t esp8285_task(uint32_t now)
{
  if (WIFI_SSID[0] == '\0') {
    return NETWORK_OFF;
  }

  // Bound UART work so a busy module cannot starve USB or the button.
  for (unsigned i = 0; i < 64 && uart_is_readable(ESP_UART); i++) {
    receive_byte(uart_getc(ESP_UART), now);
  }
  if (!tx && now - timer_start_ms >= wait_ms) {
    if (awaiting_reply) {
      cdc_log("[ESP8285] response timeout\r\n");
      schedule_retry(now, false);
    } else {
      start_command(now);
    }
  }
  while (tx && uart_is_writable(ESP_UART)) {
    uart_putc_raw(ESP_UART, *tx++);
    if (*tx == '\0') {
      tx = NULL;
    }
  }
  return status;
}
