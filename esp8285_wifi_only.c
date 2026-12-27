// Wi-Fi stability test. Once the station has an IP, never force a rejoin:
// the module's own disconnect/reconnect events are what we want to observe.
#include "esp8285.h"

#include <stdbool.h>
#include <string.h>

#include "hardware/gpio.h"
#include "hardware/uart.h"
#include "wifi_config.h"

#define ESP_UART uart0
#define SETUP_GAP_MS 500
#define SAMPLE_INTERVAL_MS 10000
#define JOIN_TIMEOUT_MS 30000

enum {
  PROBE,
  ECHO_OFF,
  STATION_MODE,
  JOIN_AP,
  VERIFY_IP,
  MONITOR
};

static const char *const commands[] = {
  [PROBE] = "AT\r\n",
  [ECHO_OFF] = "ATE0\r\n",
  [STATION_MODE] = "AT+CWMODE=1\r\n",
  [JOIN_AP] = "AT+CWJAP=\"" WIFI_SSID "\",\"" WIFI_PASSWORD "\"\r\n",
  [VERIFY_IP] = "AT+CIFSR\r\n",
  [MONITOR] = "AT+CWJAP?\r\n",
};

static unsigned step;
static network_status_t status;
static const char *tx;
static uint32_t deadline_ms = SETUP_GAP_MS;
static bool awaiting_reply;
static bool join_started;
static bool sample_received;

void esp8285_init(void)
{
  if (!WIFI_SSID[0]) {
    status = NETWORK_OFF;
    return;
  }
  uart_init(ESP_UART, 115200);
  gpio_set_function(0, GPIO_FUNC_UART);
  gpio_set_function(1, GPIO_FUNC_UART);
  uart_set_format(ESP_UART, 8, 1, UART_PARITY_NONE);
  uart_set_fifo_enabled(ESP_UART, true);
}

void esp8285_request_state(void)
{
  // Deliberately no network traffic on button presses.
}

static void begin_monitoring(uint32_t now)
{
  status = NETWORK_WIFI;
  if (step != MONITOR) {
    step = MONITOR;
    awaiting_reply = false;
    deadline_ms = now + SETUP_GAP_MS;
  }
  cdc_log("[wifi] GOT IP\r\n");
}

static void report_signal(const char *line)
{
  // +CWJAP:"ssid","bssid",channel,rssi,...  Never log the SSID or BSSID.
  const char *end = strrchr(line, '"');
  if (!end || end[1] != ',') return;
  const char *rssi = strchr(end + 2, ',');
  if (!rssi) return;
  rssi++;
  size_t digits = strspn(rssi + (*rssi == '-'), "0123456789");
  size_t length = digits + (*rssi == '-');
  if (!digits || digits > 3 || (rssi[length] && rssi[length] != ',')) return;

  char report[32] = "[wifi] RSSI ";
  size_t prefix = strlen(report);
  memcpy(report + prefix, rssi, length);
  strcpy(report + prefix + length, " dBm\r\n");
  cdc_log(report);
  sample_received = true;
}

static void retry_setup(uint32_t now)
{
  status = NETWORK_OFF;
  step = PROBE;
  awaiting_reply = false;
  deadline_ms = now + SAMPLE_INTERVAL_MS;
  cdc_log("[wifi] setup retry\r\n");
}

static void handle_line(const char *line, uint32_t now)
{
  if (!strcmp(line, "WIFI DISCONNECT") || !strcmp(line, "ready")) {
    status = NETWORK_OFF;
    cdc_log(line[0] == 'W' ? "[wifi] DISCONNECT\r\n" : "[wifi] MODULE READY\r\n");
  } else if (!strcmp(line, "WIFI CONNECTED")) {
    status = NETWORK_INIT;
    cdc_log("[wifi] ASSOCIATED\r\n");
  } else if (join_started && !strcmp(line, "WIFI GOT IP")) {
    begin_monitoring(now);
  } else if (step == MONITOR) {
    if (!strncmp(line, "+CWJAP:", 7)) {
      report_signal(line);
    } else if (!strcmp(line, "No AP")) {
      status = NETWORK_OFF;
      cdc_log("[wifi] NO AP\r\n");
      sample_received = true;
    } else if (!strcmp(line, "ERROR") || !strcmp(line, "FAIL")) {
      if (!sample_received) cdc_log("[wifi] query error\r\n");
      sample_received = true;
    }
  } else if (awaiting_reply) {
    if (step == VERIFY_IP && !strncmp(line, "+CIFSR:STAIP,\"", 14) &&
        line[14] >= '1' && line[14] <= '9') {
      begin_monitoring(now);
    } else if (!strcmp(line, "OK") && step < VERIFY_IP) {
      awaiting_reply = false;
      step++;
      deadline_ms = now + SETUP_GAP_MS;
    } else if (!strcmp(line, "ERROR") || !strcmp(line, "FAIL") || !strcmp(line, "OK")) {
      retry_setup(now);
    }
  }
}

static void receive_byte(char byte, uint32_t now)
{
  static char line[256];
  static size_t used;
  if (byte == '\n') {
    if (used < sizeof(line)) {
      if (used && line[used - 1] == '\r') used--;
      line[used] = '\0';
      handle_line(line, now);
    }
    used = 0;
  } else if (byte == '\0') {
    used = sizeof(line);
  } else if (used < sizeof(line)) {
    line[used++] = byte;
  }
}

network_status_t esp8285_task(uint32_t now)
{
  if (!WIFI_SSID[0]) return NETWORK_OFF;

  for (unsigned i = 0; i < 64 && uart_is_readable(ESP_UART); i++) {
    receive_byte(uart_getc(ESP_UART), now);
  }
  if (!tx && (int32_t)(now - deadline_ms) >= 0) {
    if (step == MONITOR) {
      if (awaiting_reply && !sample_received) cdc_log("[wifi] no sample\r\n");
      sample_received = false;
      awaiting_reply = true;
      deadline_ms = now + SAMPLE_INTERVAL_MS;
      tx = commands[MONITOR];
    } else if (awaiting_reply) {
      retry_setup(now);
    } else {
      if (step == JOIN_AP) {
        join_started = true;
        cdc_log("[wifi] joining\r\n");
      }
      awaiting_reply = true;
      deadline_ms = now + (step == JOIN_AP ? JOIN_TIMEOUT_MS : 5000);
      tx = commands[step];
    }
  }
  while (tx && uart_is_writable(ESP_UART)) {
    uart_putc_raw(ESP_UART, *tx++);
    if (!*tx) tx = NULL;
  }
  return status;
}
